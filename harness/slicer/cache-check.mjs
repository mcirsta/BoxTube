// Player cache with "last good version" fallback (harness scenarios player-cache / player-cache-demote), offline.
// Walks one cache directory through what a client sees over time. A = an older real player (28c28ac0, 2026-11-20),
// B = a newer real player (3661b2b3). "B broken" is B's file with its alr markers renamed, so that neither the strict
// rules nor the loose search and behaviour check can find an entry: a stand-in for a player the slicer cannot handle.
// Usage: node harness/slicer/cache-check.mjs [--exe build/harness/bt-quickjs-ng-x86.exe] [--out results/<date>/player-cache.jsonl]
import { readFileSync, writeFileSync, mkdirSync, rmSync, appendFileSync, existsSync } from "node:fs";
import { execFileSync } from "node:child_process";
import { join, dirname } from "node:path";
import { ROOT } from "../ref/net.mjs";

const args = process.argv.slice(2), arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args.splice(i, 2)[1] : d; };
const exe = arg("exe", "build/harness/bt-quickjs-ng-x86.exe"), out = arg("out", null);
const tag = exe.replace(/^.*[\\/]bt-/, "").replace(/\.exe$/, ""), dir = `build/work/player-cache-${tag}`, cache = `${dir}/cache`;
rmSync(join(ROOT, dir), { recursive: true, force: true }); mkdirSync(join(ROOT, cache), { recursive: true }); if (out) mkdirSync(dirname(join(ROOT, out)), { recursive: true });
const A = { id: "28c28ac0", file: "build/work/history/player-28c28ac0-main.js" }, B = { id: "3661b2b3", file: "fixtures/2026-12-06/player-3661b2b3-main.js" };
for (const p of [A, B]) if (!existsSync(join(ROOT, p.file))) throw new Error(`missing ${p.file} (run history-check.mjs once to download the older players)`);
const broken = `${dir}/player-${B.id}-broken.js`;
writeFileSync(join(ROOT, broken), readFileSync(join(ROOT, B.file), "utf8").replace(/([\w$]+)\.set\("alr","yes"\)/g, (_, x) => `${x}.set("alx","yes")`));

const run = (argv) => { const t = performance.now(); let txt, code = 0; try { txt = execFileSync(join(ROOT, exe), argv, { cwd: ROOT, encoding: "utf8", maxBuffer: 1 << 26, timeout: 180000 }); } catch (e) { txt = String(e.stdout || ""); code = e.status ?? 1; }
  const rows = txt.split("\n").filter((l) => l.startsWith("{")).map((l) => JSON.parse(l)); return { rows, code, ms: performance.now() - t, peak: Math.max(0, ...rows.map((r) => r.peak_private_kb || 0)) / 1024 }; };
const st = (r, n) => r.rows.find((x) => x.stage === n) || {};
// reference answers: each version solved on its own, outside the cache
const ref = {};
for (const p of [A, B]) { const r = run(["player-slim", p.file, "--pre", `${dir}/ref-${p.id}`]); ref[p.id] = { n: st(r, "n_first").value, sig: st(r, "sig").value }; if (!ref[p.id].n) throw new Error("reference run failed for " + p.id); }
if (ref[A.id].n === ref[B.id].n) throw new Error("the two versions give the same n: the test could not tell them apart");

console.log(`engine: ${exe}`);
console.log("| step | what the client does | expected | in use | source | answers are that version's | reason given | ms | peak MB | ok |");
console.log("|---|---|---|---|---|---|---|---|---|---|");
let bad = 0, stepNo = 0;
function step(what, argv, want) {   // want: { use, source } or { fail: true }
  const r = run(argv), iu = st(r, "in_use"); let u = null; try { u = JSON.parse(iu.value); } catch {}
  const n = r.rows.find((x) => x.scenario === "player-cache" && x.stage === "n"), sig = r.rows.find((x) => x.scenario === "player-cache" && x.stage === "sig");
  const answers = u && n && sig ? n.value === ref[u.id].n && sig.value === ref[u.id].sig : null;
  const ok = want.fail ? r.code !== 0 && !u && !n : !!u && r.code === 0 && u.id === want.use && u.source === want.source && answers === true && (!want.stage || r.rows.some((x) => x.stage === want.stage)) && (!want.noStage || !r.rows.some((x) => x.stage === want.noStage));
  if (!ok) bad++;
  const rec = { engine: tag, step: ++stepNo, what, expected: want, in_use: u, answers_match: answers, exit: r.code, wall_ms: +r.ms.toFixed(0), peak_private_mb: +r.peak.toFixed(1), stages: r.rows.map((x) => x.stage), failed: want.fail ? iu.value : null, ok };
  if (out) appendFileSync(join(ROOT, out), JSON.stringify(rec) + "\n");
  console.log(`| ${stepNo} | ${what} | ${want.fail ? "fails, nothing answered" : want.use + " (" + want.source + ")"} | ${u ? u.id + " / sts " + u.sts : "-"} | ${u ? u.source : "-"} | ${answers === null ? "-" : answers ? "yes" : "NO"} | ${(u ? u.reason : iu.value || "").slice(0, 150) || "-"} | ${r.ms.toFixed(0)} | ${r.peak.toFixed(1)} | ${ok ? "yes" : "NO"} |`);
  return r;
}
const pc = (id, file, ...more) => ["player-cache", cache, id, ...(file ? [file] : []), ...more];
step("empty cache, new version cannot be handled", pc(B.id, broken), { fail: true });
rmSync(join(ROOT, cache, "state.txt"), { force: true });
step("empty cache, version A arrives", pc(A.id, A.file), { use: A.id, source: "built" });
step("next start, still A (no player file needed)", pc(A.id, null), { use: A.id, source: "cached", noStage: "scan" });
step("version B arrives, slicer cannot handle it", pc(B.id, broken), { use: A.id, source: "fallback" });
step("next start, still B: not tried again", pc(B.id, broken), { use: A.id, source: "fallback", noStage: "scan" });
step("after an app update: B tried again (--retry) and works", pc(B.id, B.file, "--retry"), { use: B.id, source: "built" });
step("next start, B", pc(B.id, null), { use: B.id, source: "cached", noStage: "scan" });
{ const r = run(["player-cache-demote", cache, B.id, "media server answered 403"]); console.log(`| - | host reports: B's answers were refused | - | - | - | - | ${st(r, "demote").value} | ${r.ms.toFixed(0)} | - | ${r.code === 0 ? "yes" : "NO"} |`); if (r.code) bad++; }
step("next start, B demoted", pc(B.id, B.file), { use: A.id, source: "fallback", noStage: "scan" });
step("B allowed again (--retry)", pc(B.id, B.file, "--retry"), { use: B.id, source: "built" });
writeFileSync(join(ROOT, cache, `${B.id}.slim.js`), "this is not a player");
step("B's cached file is damaged, player file at hand", pc(B.id, B.file), { use: B.id, source: "cached", stage: "slim_rejected" });
writeFileSync(join(ROOT, cache, `${B.id}.slim.js`), "this is not a player");
step("B's cached file is damaged, no player file", pc(B.id, null), { use: A.id, source: "fallback" });
console.log("state file at the end:\n" + readFileSync(join(ROOT, cache, "state.txt"), "utf8").trim().split("\n").map((l) => "    " + l.slice(0, 140)).join("\n"));
console.log(`SUMMARY ${stepNo - bad}/${stepNo} steps as expected`);
process.exit(bad ? 1 : 0);
