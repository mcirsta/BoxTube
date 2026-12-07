// Runs every harness scenario for the given engine binaries, each scenario in a fresh process
// (Windows cannot reset peak-memory counters, so peaks are only meaningful per process).
// Usage: node scripts/run-matrix.mjs <tag> [<tag> ...]      tag = e.g. quickjs-ng-x86 (build/harness/bt-<tag>.exe)
// Output: results/<date>/<tag>.jsonl (raw stage records) — summarised by scripts/summarise.mjs
import { spawnSync } from "node:child_process";
import { mkdirSync, writeFileSync, existsSync, rmSync } from "node:fs";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";
import { fetchChallenge } from "../harness/ref/net.mjs";
const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..");
const day = new Date().toISOString().slice(0, 10);
const FX = "fixtures/2026-12-06";
const outDir = join(ROOT, "results", day);
mkdirSync(outDir, { recursive: true });

for (const tag of process.argv.slice(2)) {
  const exe = join(ROOT, "build", "harness", `bt-${tag}.exe`);
  if (!existsSync(exe)) { console.log(`skip ${tag}: no binary`); continue; }
  const out = join(outDir, `${tag}.jsonl`);
  rmSync(out, { force: true });
  // JavaScriptCore needs the ICU DLLs of its own architecture on PATH (bt-jsc-<variant>-<arch> -> build/jsc/<arch>-<variant>/bin).
  const jm = /^jsc-(\w+)-(x86|x64)$/.exec(tag);
  const env = jm ? { ...process.env, PATH: join(ROOT, "build", "jsc", `${jm[2]}-${jm[1]}`, "bin") + ";" + process.env.PATH } : process.env;
  const lines = [];
  const run = (label, args, timeoutMs = 600000) => {
    const t0 = Date.now();
    const r = spawnSync(exe, [...args, "--root", ROOT, "--label", label], { encoding: "utf8", maxBuffer: 1 << 27, timeout: timeoutMs, env });
    const recs = (r.stdout || "").split("\n").filter((l) => l.startsWith("{"));
    lines.push(...recs);
    lines.push(JSON.stringify({ engine: tag, label, scenario: args[0], stage: "process_exit", ok: r.status === 0, exit_code: r.status, signal: r.signal, wall_ms: Date.now() - t0, stderr: (r.stderr || "").slice(0, 400) }));
    const bad = recs.filter((l) => l.includes('"ok":false')).length;
    console.log(`${tag.padEnd(18)} ${label.padEnd(26)} exit=${r.status}${r.signal ? " " + r.signal : ""} records=${recs.length} failed=${bad} ${Date.now() - t0}ms`);
    return r.status === 0;
  };
  // JavaScriptCore has no engine heap limit in its API: heap-limit scenarios are recorded as unsupported instead of run
  // (an unbounded oom run on 2026-12-07 reached 26.5 GB private bytes before the harness watchdog killed it).
  const noLimit = tag.startsWith("jsc");
  const runLimited = (label, args, t) => {
    if (!noLimit) return run(label, args, t);
    lines.push(JSON.stringify({ engine: tag, label, scenario: args[0], stage: "heap_limit", ok: false, value: "unsupported: engine has no heap limit API; an unbounded run grew to 26.5 GB before being killed" }));
    lines.push(JSON.stringify({ engine: tag, label, scenario: args[0], stage: "process_exit", ok: false, exit_code: null, signal: null, wall_ms: 0, stderr: "" }));
    console.log(`${tag.padEnd(18)} ${label.padEnd(26)} skipped (no heap limit API)`);
    return false;
  };
  const pre = `build/work/${tag}-main.pre.js`, preTv = `build/work/${tag}-tv.pre.js`;
  run("info", ["info"]);
  run("player-cold-main-old", ["player", `${FX}/player-3661b2b3-main.js`, "--pre", pre]);          // known answers
  run("player-cold-tv-current", ["player", `${FX}/player-05692067-tv.js`, "--pre", preTv]);        // smaller TV variant, player version change
  runLimited("player-cold-main-48mb", ["player", `${FX}/player-3661b2b3-main.js`, "--pre", `build/work/${tag}-48.pre.js`, "--heap-mb", "48"]);
  if (existsSync(join(ROOT, pre))) {
    run("player-cached-main", ["player-cached", pre]);
    runLimited("player-cached-main-32mb", ["player-cached", pre, "--heap-mb", "32"]);
    if (run("player-bc-compile", ["player-bc", pre, `build/work/${tag}-main.bc`])) run("player-bc-load", ["player-bc", "-", `build/work/${tag}-main.bc`]);
  }
  if (existsSync(join(ROOT, preTv))) run("player-cached-tv", ["player-cached", preTv]);
  run("bg-fixture", ["bg", FX]);
  const live = `build/work/live-${tag}`;
  await fetchChallenge(live);
  run("bg-live", ["bg", live, "--live", "--tokens", `build/work/${tag}-tokens.txt`]);
  if (existsSync(join(ROOT, pre))) {
    run("cycle-x20", ["cycle", pre, live, "20"]);
    run("overlap-x5", ["overlap", pre, live, "5"]);
  }
  run("runaway", ["runaway"], 30000);
  runLimited("oom-32mb", ["oom", "--heap-mb", "32"], 120000);
  writeFileSync(out, lines.join("\n") + "\n");
}
