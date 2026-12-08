// Runs the native slicer on older player versions and checks the answers against an independent source: the
// expected n / signature values in the reference solver's own test list (engines/_refs/ejs, tests.ts).
// Nothing from our AST path is involved: download player -> harness `player-slim` -> compare.
// Players are fetched logged out from https://www.youtube.com/s/player/<id>/<path> (static files), one at a time
// with a pause, and cached under build/work/history/.
// Usage: node harness/slicer/history-check.mjs [--exe build/harness/bt-quickjs-ng-x86.exe] [--out results/<date>/player-slim-history.jsonl] [--wide <playerId>]
import { readFileSync, writeFileSync, existsSync, mkdirSync, appendFileSync } from "node:fs";
import { execFileSync } from "node:child_process";
import { join, dirname } from "node:path";
import { ROOT } from "../ref/net.mjs";

const args = process.argv.slice(2), arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const exe = arg("exe", "build/harness/bt-quickjs-ng-x86.exe"), out = arg("out", null), wide = arg("wide", null);
const extra = args.includes("--no-strict") ? ["--no-strict"] : [];   // entry detection by the loose rules + behaviour check only
const CORE = ["main", "tcl", "es6", "tv", "tv_es6"];
const WIDE = ["tcc", "tce", "es6_tcc", "es6_tcl", "tv_tcl", "tv_es6_tcl", "phone", "phone_tcl", "plasma_es6", "embed", "embed_tcl", "house"];
const ts = readFileSync(join(ROOT, "engines/_refs/ejs/src/yt/solver/test/tests.ts"), "utf8");
const paths = new Map([...ts.matchAll(/\["([\w]+)", "([^"]+)"\]/g)].map((m) => [m[1], m[2]]));
// test entries: { // <sts> ...  player: "id", variants: regular|tcl..., n: [{input, expected}], sig: [{input, expected}] }
const entries = [];
for (const m of ts.matchAll(/\/\/ (\d+)[^\n]*\n\s*player: "(\w+)",\s*variants: (\w+)(?:\.except\(([^)]*)\))?,\s*n: \[\{ input: "([^"]+)", expected: "([^"]+)" \}\],\s*sig: \[\s*\{\s*input:\s*"([^"]+)",\s*expected:\s*"([^"]+)"/g))
  entries.push({ sts: +m[1].slice(0, 5), player: m[2], group: m[3], except: (m[4] || "").replace(/["\s]/g, "").split(",").filter(Boolean), n: m[6], sig: m[8] });
if (!entries.length) throw new Error("could not parse the reference test list");
const date = (sts) => new Date(sts * 86400000).toISOString().slice(0, 10);
const dir = join(ROOT, "build/work/history"); mkdirSync(dir, { recursive: true }); if (out) mkdirSync(dirname(join(ROOT, out)), { recursive: true });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
async function fetchPlayer(id, variant) {
  const file = join(dir, `player-${id}-${variant}.js`);
  if (existsSync(file)) return file;
  const r = await fetch(`https://www.youtube.com/s/player/${id}/${paths.get(variant)}`);
  if (!r.ok) throw new Error("HTTP " + r.status);
  writeFileSync(file, Buffer.from(await r.arrayBuffer())); await sleep(1500);
  return file;
}
console.log(`engine: ${exe}`);
console.log("| player | date | variant | fetched | entry | first run ms | slim bytes | n = reference | sig = reference |");
console.log("|---|---|---|---|---|---|---|---|---|");
let total = 0, good = 0, unavailable = 0;
const players = [...new Set(entries.map((e) => e.player))];
for (const id of players) {
  for (const variant of [...CORE, ...(id === wide ? WIDE : [])]) {
    const e = entries.find((x) => x.player === id && (x.group === "tcl") === variant.endsWith("tcl"));
    if (!e || e.except.includes(variant)) continue;
    const rec = { player: id, date: date(e.sts), variant, exe };
    let file;
    try { file = await fetchPlayer(id, variant); } catch (err) { rec.fetched = false; rec.error = String(err.message); unavailable++; console.log(`| ${id} | ${rec.date} | ${variant} | no (${rec.error}) | - | - | - | - | - |`); if (out) appendFileSync(join(ROOT, out), JSON.stringify(rec) + "\n"); continue; }
    total++;
    let txt; try { txt = execFileSync(join(ROOT, exe), ["player-slim", file, "--pre", `build/work/history/out-${id}-${variant}`, ...extra], { cwd: ROOT, encoding: "utf8", maxBuffer: 1 << 26, timeout: 180000 }); } catch (err) { txt = String(err.stdout || ""); }
    const rows = txt.split("\n").filter((l) => l.startsWith("{")).map((l) => JSON.parse(l)), st = (n) => rows.find((r) => r.stage === n) || {};
    const fail = rows.find((r) => !r.ok);
    rec.fetched = true; rec.entry = (st("scan").value || "").split(",")[0].replace("entry ", ""); rec.entry_check = st("entry_check").value ?? null; rec.slim_bytes = parseInt(st("slim_emit").value) || null;
    rec.first_run_ms = ["read", "scan", "lazy_emit", "boot", "lazy_load", "entry_check", "record", "lazy_destroy", "slim_emit"].reduce((t, n) => t + (st(n).wall_ms || 0), 0);
    rec.n = st("n_first").value ?? null; rec.n_ok = rec.n === e.n;
    const sig = String(st("sig").value ?? ""); rec.sig_ok = sig.length > 100 && e.sig.startsWith(sig.replace(/\.\.\.$/, ""));   // harness prints the first 160 hex digits
    rec.error = fail ? `${fail.stage}: ${fail.value}` : null;
    if (rec.n_ok && rec.sig_ok && !fail) good++;
    if (out) appendFileSync(join(ROOT, out), JSON.stringify(rec) + "\n");
    console.log(`| ${id} | ${rec.date} | ${variant} | yes | ${rec.entry || "-"} | ${rec.first_run_ms.toFixed(0)} | ${rec.slim_bytes ?? "-"} | ${rec.n_ok ? "yes" : "NO"} | ${rec.sig_ok ? "yes" : "NO"} |${fail ? " " + rec.error.slice(0, 140) : ""}`);
  }
}
console.log(`SUMMARY ${good}/${total} players solved with the reference's answers; ${unavailable} could not be downloaded`);
