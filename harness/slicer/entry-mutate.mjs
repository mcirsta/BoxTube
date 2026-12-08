// Entry detection against players it was not written for: the entry function of a real player is rewritten into
// shapes the strict rules do not know, and the native flow (player-slim) must still find it through the loose
// candidates + behaviour check and give the same n / signature as for the untouched file.
//   member-call   x.set("alr","yes")       ->  x["set"]("alr","yes")
//   comma         x.set("alr","yes");      ->  0,x.set("alr","yes");           (no longer a statement of that form)
//   nested        x.set("alr","yes");      ->  if(x){x.set("alr","yes")}        (no longer at the top level of the body)
//   let-fn        NAME=function(..){..}    ->  entry moved into  let NAME2=function(..){..}  (strict rules skip let)
//   no-alr        "alr" renamed            ->  nothing sets alr any more: must fail (no candidate, or none passes), not guess
// Each change is applied to every x.set("alr","yes") statement in the file (several functions have one).
// Usage: node harness/slicer/entry-mutate.mjs [--exe build/harness/bt-quickjs-ng-x86.exe] [--out results/<date>/entry-mutate.jsonl] [player.js ...]
import { readFileSync, writeFileSync, mkdirSync, appendFileSync } from "node:fs";
import { execFileSync } from "node:child_process";
import { join, basename, dirname } from "node:path";
import { ROOT } from "../ref/net.mjs";

const args = process.argv.slice(2), arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args.splice(i, 2)[1] : d; };
const exe = arg("exe", "build/harness/bt-quickjs-ng-x86.exe"), out = arg("out", null), dir = "build/work/entry-mutate";
let files = args.filter((a) => !a.startsWith("--"));
if (!files.length) files = ["main", "es6", "tv", "tv_es6"].map((v) => `fixtures/2026-12-06/player-3661b2b3-${v}.js`);
mkdirSync(join(ROOT, dir), { recursive: true }); if (out) mkdirSync(dirname(join(ROOT, out)), { recursive: true });
const run = (argv) => { let txt; try { txt = execFileSync(join(ROOT, exe), argv, { cwd: ROOT, encoding: "utf8", maxBuffer: 1 << 26, timeout: 180000 }); } catch (e) { txt = String(e.stdout || ""); }
  return txt.split("\n").filter((l) => l.startsWith("{")).map((l) => JSON.parse(l)); };
const st = (rows, n) => rows.find((r) => r.stage === n) || {};
const STMT = /([\w$]+)\.set\("alr","yes"\);/g, HAS = /[\w$]+\.set\("alr","yes"\);/;   // every occurrence: other functions set alr too
const AT_STMT = new RegExp("([;{}])" + STMT.source, "g");   // only where it is a statement of its own
const MUT = {
  "member-call": (s) => s.replace(STMT, (_, x) => `${x}["set"]("alr","yes");`),
  comma: (s) => s.replace(AT_STMT, (_, p, x) => `${p}0,${x}.set("alr","yes");`),
  nested: (s) => s.replace(AT_STMT, (_, p, x) => `${p}if(${x}){${x}.set("alr","yes")}`),
  "let-fn": (s, name) => { const re = new RegExp("(^|[;}\\n])" + name.replace(/[$.]/g, "\\$&") + "=function\\("); return re.test(s) ? s.replace(re, (_, p) => `${p}let ${name.replace(/\W/g, "_")}__=function(`) : null; },
  "no-alr": (s) => s.replace(STMT, (_, x) => `${x}.set("alx","yes");`),
};
console.log("| player | change | strict rules alone | entry check | n and signature same as untouched | ok |");
console.log("|---|---|---|---|---|---|");
let bad = 0;
for (const f of files) {
  const src = readFileSync(join(ROOT, f), "utf8"), name = basename(f, ".js").replace("player-", "");
  if (!HAS.test(src)) { console.log(`| ${name} | - | this player has no literal x.set("alr","yes") statement; skipped | - | - | - |`); continue; }
  const base = run(["player-slim", f, "--pre", `${dir}/${name}.base`]);
  const entryName = (st(base, "scan").value || "").replace(/^entry /, "").split("(")[0];
  for (const [kind, fn] of Object.entries(MUT)) {
    const m = fn(src, entryName), rec = { player: name, change: kind, exe };
    if (!m || m === src) { console.log(`| ${name} | ${kind} | change does not apply to this file | - | - | - |`); continue; }
    const file = `${dir}/${name}.${kind}.js`; writeFileSync(join(ROOT, file), m);
    const rows = run(["player-slim", file, "--pre", `${dir}/${name}.${kind}.out`]);
    const scan = st(rows, "scan"), chk = st(rows, "entry_check");
    rec.scan = scan.ok ? scan.value.split(", ").slice(0, -4).join(", ").replace(/^entry /, "") || scan.value.split(",")[0] : scan.value; rec.scan_ok = !!scan.ok;
    rec.strict_found = scan.ok && !/\(loose/.test(scan.value.split(" tokens")[0]);
    rec.entry_check = chk.value ?? null; rec.entry_check_ms = chk.wall_ms ?? null;
    rec.same = rows.length > 0 && rows.every((r) => r.ok) && st(rows, "n_first").value === st(base, "n_first").value && st(rows, "sig").value === st(base, "sig").value && st(rows, "n_x100").value === st(base, "n_x100").value;
    rec.ok = kind === "no-alr" ? rows.some((r) => !r.ok) && !st(rows, "n_first").value : rec.same;
    if (!rec.ok) bad++;
    if (out) appendFileSync(join(ROOT, out), JSON.stringify(rec) + "\n");
    console.log(`| ${name} | ${kind} | ${scan.ok ? (rec.strict_found ? "found" : "not found") : "-"} | ${rec.entry_check ?? "scan: " + scan.value} | ${kind === "no-alr" ? "-" : rec.same ? "yes" : "NO"} | ${rec.ok ? "yes" : "NO"} |`);
  }
}
process.exit(bad ? 1 : 0);
