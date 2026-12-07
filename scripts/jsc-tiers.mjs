// JIT-tier / option trade-off for a JavaScriptCore harness binary: same scenarios under different JSC_* option sets.
// Usage: node scripts/jsc-tiers.mjs <tag>   (e.g. jsc-jit-x64)  -> results/<date>/jsc-tiers-<tag>.jsonl + table on stdout
import { spawnSync } from "node:child_process";
import { writeFileSync } from "node:fs";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";
const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..");
const tag = process.argv[2], m = /^jsc-([\w-]+)-(x86|x64)$/.exec(tag);
const exe = join(ROOT, "build", "harness", `bt-${tag}.exe`), FX = "fixtures/2026-12-06";
const ONLY = process.env.TIERS_ONLY;
const CONFIGS_ALL = {
  "all tiers (default)": {},
  "no FTL": { JSC_useFTLJIT: "false" },
  "Baseline only (no DFG/FTL)": { JSC_useDFGJIT: "false", JSC_useFTLJIT: "false" },
  "Baseline only, no concurrent JIT/GC": { JSC_useDFGJIT: "false", JSC_useFTLJIT: "false", JSC_useConcurrentJIT: "false", JSC_useConcurrentGC: "false", JSC_numberOfGCMarkers: "1" },
  "interpreter (useJIT=false)": { JSC_useJIT: "false" },
  "no FTL, small-heap GC tuning": { JSC_useFTLJIT: "false", JSC_forceRAMSize: String(64 << 20), JSC_useConcurrentGC: "false", JSC_numberOfGCMarkers: "1" },
  "no FTL, GC tuning, lazy JIT (thresholds x20)": { JSC_useFTLJIT: "false", JSC_forceRAMSize: String(64 << 20), JSC_useConcurrentGC: "false", JSC_numberOfGCMarkers: "1", JSC_thresholdForJITAfterWarmUp: "10000", JSC_thresholdForJITSoon: "2000", JSC_thresholdForOptimizeAfterWarmUp: "20000", JSC_thresholdForOptimizeAfterLongWarmUp: "20000", JSC_thresholdForOptimizeSoon: "20000" },
  "no FTL, GC tuning, lazy JIT, 8 MB JIT pool": { JSC_useFTLJIT: "false", JSC_forceRAMSize: String(64 << 20), JSC_useConcurrentGC: "false", JSC_numberOfGCMarkers: "1", JSC_thresholdForJITAfterWarmUp: "10000", JSC_thresholdForJITSoon: "2000", JSC_thresholdForOptimizeAfterWarmUp: "20000", JSC_thresholdForOptimizeAfterLongWarmUp: "20000", JSC_thresholdForOptimizeSoon: "20000", JSC_jitMemoryReservationSize: String(8 << 20) },
  "interpreter, small-heap GC tuning": { JSC_useJIT: "false", JSC_useConcurrentGC: "false", JSC_numberOfGCMarkers: "1", JSC_forceRAMSize: String(64 << 20) },
};
const CONFIGS = Object.fromEntries(Object.entries(CONFIGS_ALL).filter(([k]) => !ONLY || k.includes(ONLY)));
const pre = `build/work/${tag}-main.pre.js`, lines = [], rows = [];
for (const [name, opts] of Object.entries(CONFIGS)) {
  const env = { ...process.env, ...opts, PATH: join(ROOT, "build", "jsc", `${m[2]}-${m[1]}`, "bin") + ";" + process.env.PATH };
  const run = (label, args) => {
    const r = spawnSync(exe, [...args, "--root", ROOT, "--label", label], { encoding: "utf8", maxBuffer: 1 << 27, timeout: 300000, env });
    const recs = (r.stdout || "").split("\n").filter((l) => l.startsWith("{")).map((l) => JSON.parse(l));
    for (const x of recs) lines.push(JSON.stringify({ config: name, options: opts, ...x }));
    return { recs, st: (n) => recs.find((x) => x.stage === n), last: recs[recs.length - 1], ok: r.status === 0 };
  };
  const cold = run("cold", ["player", `${FX}/player-3661b2b3-main.js`, "--pre", `build/work/${tag}-tiers.pre.js`]);
  const cached = run("cached", ["player-cached", pre]);
  const bg = run("bg", ["bg", FX]);
  const mb = (k) => (k == null ? "n/a" : (k / 1024).toFixed(0));
  rows.push([name, cold.ok ? (cold.st("preprocess").wall_ms / 1000).toFixed(2) + " s" : "FAIL", mb(cold.last?.peak_ws_kb), mb(cold.st("after_destroy")?.ws_kb),
    cached.st("load")?.wall_ms.toFixed(0) + " ms", cached.st("n_x100")?.wall_ms.toFixed(0) + " ms", mb(cached.last?.peak_ws_kb), mb(cached.st("n_x100")?.ws_kb), mb(bg.last?.peak_ws_kb), mb(cached.st("n_x100")?.private_kb)]);
}
const day = new Date().toISOString().slice(0, 10);
writeFileSync(join(ROOT, "results", day, `jsc-tiers-${tag}${ONLY ? "-" + ONLY.replace(/\W+/g, "_") : ""}.jsonl`), lines.join("\n") + "\n");
const head = ["config", "cold preprocess", "cold peak WS MB", "WS after destroy MB", "cached load", "100×n", "cached peak WS MB", "cached loaded WS MB", "BotGuard peak WS MB", "cached private MB"];
console.log([head, head.map(() => "---"), ...rows].map((r) => "| " + r.join(" | ") + " |").join("\n"));
