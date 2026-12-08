// Checks the lazy player against the full solver, and writes a trimmed file from the recorded run.
// For each player: reference answers from the full (AST) solver; lazy file (all bodies available) must agree; then a
// trimmed file keeping only the bodies that ran for a small warm-up set must agree on a larger challenge set.
// Usage: node harness/slicer/lazy-check.mjs [player.js ...]   [--out build/work/slices] [--min 80]
import { readFileSync, writeFileSync, mkdirSync, readdirSync } from "node:fs";
import { join, basename, relative } from "node:path";
import { ROOT } from "../ref/net.mjs";
import { makeRuntime } from "../ref/node-ref.mjs";
import { lazifyPlayer } from "./lazy.mjs";
import { slicePlayer } from "./slice.mjs";
import { findEntry, solverText } from "./entry.mjs";

const args = process.argv.slice(2), arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const outDir = arg("out", "build/work/slices"), minBytes = +arg("min", "80");
let files = args.filter((a, i) => !a.startsWith("--") && !(args[i - 1] || "").startsWith("--"));
if (!files.length) files = readdirSync(join(ROOT, "fixtures/2026-12-06")).filter((f) => /^player-.*\.js$/.test(f)).map((f) => "fixtures/2026-12-06/" + f);
mkdirSync(join(ROOT, outDir), { recursive: true });

const rnd = (n, seed) => { let s = seed, o = ""; const A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"; for (let i = 0; i < n; i++) { s = (s * 1103515245 + 12345) & 0x7fffffff; o += A[s % 64]; } return o; };
const WARM_N = ["rYKKd90cGmViBQaX"], WARM_SIG = [Array.from({ length: 0x6b }, (_, i) => String.fromCharCode(i)).join("")];
const TEST_N = [...WARM_N, ...Array.from({ length: 24 }, (_, i) => rnd(15 + (i % 5), 7 + i))], TEST_SIG = [...WARM_SIG, ...Array.from({ length: 12 }, (_, i) => rnd(100 + (i % 8), 99 + i))];

const solveAll = async (rt) => { const o = []; for (const c of TEST_N) { try { o.push((await rt.run(`yt_solve("n", ${JSON.stringify(c)})`)).value); } catch (e) { o.push("ERR " + String(e.message || e).split("\n")[0].slice(0, 120)); } } for (const c of TEST_SIG) { try { o.push((await rt.run(`yt_solve("sig", ${JSON.stringify(c)})`)).value); } catch (e) { o.push("ERR " + String(e.message || e).split("\n")[0].slice(0, 120)); } } return o; };
const same = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);

console.log("| player | bytes | lazy bodies | compiled on load+warm-up | compiled bytes | lazy = full | trimmed file bytes | trimmed = full (37 challenges) | slim file bytes | slim = full |");
console.log("|---|---|---|---|---|---|---|---|---|---|");
const results = [];
for (const f of files) {
  const rel = relative(ROOT, join(ROOT, f)).replace(/\\/g, "/"), name = basename(f, ".js");
  const src = readFileSync(join(ROOT, rel), "utf8"), row = { player: name, bytes: src.length };
  try {
    const rt = makeRuntime([]), preRel = `${outDir}/${name}.full.pre.js`;
    await rt.run(`yt_preprocess(${JSON.stringify(rel)}, ${JSON.stringify(preRel)})`);
    const pre = readFileSync(join(ROOT, preRel), "utf8");
    await rt.run(`yt_load(${JSON.stringify(preRel)})`);
    const ref = await solveAll(rt);
    row.refErrors = ref.filter((v) => String(v).startsWith("ERR")).length;
    const i0 = pre.search(/var _yt_player = \{\};|\(function \(\) \{\s*["']use strict["']/), i1 = pre.lastIndexOf("_result.n = ");
    if (i0 < 0 || i1 < 0) throw new Error("unexpected shape of the full solver's output");
    const tailEnd = Math.max(pre.lastIndexOf("})(_yt_player);"), pre.lastIndexOf("}).call(this);"), pre.lastIndexOf("})();"));
    // preamble, tail and entry call come from the token-level scan; the full solver is only the reference
    const entry = findEntry(src), { preamble, tail } = solverText(entry.call, entry.setup); row.entry = entry.call + " (" + entry.how + ")";
    row.entrySameAsFull = pre.slice(i1, tailEnd).includes("const url = " + entry.call + '"https');
    // 1. lazy file with every body available
    const L = lazifyPlayer(src, { tail, preamble, minBytes });
    Object.assign(row, L.stats);
    const lazyRel = `${outDir}/${name}.lazy.js`; writeFileSync(join(ROOT, lazyRel), L.code);
    const rt2 = makeRuntime([]);
    await rt2.run(`yt_load(${JSON.stringify(lazyRel)})`);
    rt2.ev("globalThis.__ls = function(){ return JSON.stringify(yt_lazy()); }");
    // the device flow checks the entry's behaviour before recording (driver.js yt_entry_check); same here, so that the recorded set matches
    row.entryCheck = rt2.ev(`yt_entry_check(${JSON.stringify(entry.call)}, ${JSON.stringify(entry.setup)})`);
    if (row.entryCheck !== "ok") throw new Error("entry check: " + row.entryCheck);
    for (const c of WARM_N) await rt2.run(`yt_solve("n", ${JSON.stringify(c)})`);
    for (const c of WARM_SIG) await rt2.run(`yt_solve("sig", ${JSON.stringify(c)})`);
    const warm = JSON.parse(rt2.ev("__ls()"));
    row.compiled = warm.compiled; row.compiledBytes = warm.compiledBytes;
    const lazyAns = await solveAll(rt2);
    row.lazyEqual = same(ref, lazyAns);
    const after = JSON.parse(rt2.ev("__ls()"));
    row.compiledAfterAll = after.compiled;
    // 2. trimmed file: only the bodies that ran during load + warm-up
    const T = lazifyPlayer(src, { tail, preamble, minBytes, only: new Set(warm.used) });
    row.trimmedBytes = T.stats.outBytes;
    const trimRel = `${outDir}/${name}.trim.js`; writeFileSync(join(ROOT, trimRel), T.code);
    const rt3 = makeRuntime([]);
    await rt3.run(`yt_load(${JSON.stringify(trimRel)})`);
    const trimAns = await solveAll(rt3);
    row.trimEqual = same(ref, trimAns);
    // 3. slim file: static slice in which only the bodies that ran count as code (the rest are dead stubs)
    const entries = [entry.name];
    const M = slicePlayer(src, { entries, tail, preamble, lazy: { only: new Set(warm.used), minBytes } });
    row.slimBytes = M.stats.sliceBytes; row.slimStatements = M.stats.keptStatements;
    const slimRel = `${outDir}/${name}.slim.js`; writeFileSync(join(ROOT, slimRel), M.code);
    try { const rt4 = makeRuntime([]); await rt4.run(`yt_load(${JSON.stringify(slimRel)})`); const slimAns = await solveAll(rt4); row.slimEqual = same(ref, slimAns); if (!row.slimEqual) row.slimDiff = slimAns.map((v, i) => (v === ref[i] ? null : v)).filter(Boolean).slice(0, 2); }
    catch (e) { row.slimEqual = false; row.slimDiff = ["LOAD " + String(e.message || e).split("\n")[0].slice(0, 160)]; }
    if (!row.trimEqual) row.trimDiff = trimAns.map((v, i) => (v === ref[i] ? null : v)).filter(Boolean).slice(0, 2);
    if (!row.lazyEqual) row.lazyDiff = lazyAns.map((v, i) => (v === ref[i] ? null : v)).filter(Boolean).slice(0, 2);
  } catch (e) { row.error = String(e.message || e).split("\n").slice(0, 2).join(" | ").slice(0, 300); }
  results.push(row);
  console.log(`| ${row.player} | ${row.bytes} | ${row.lazyBodies ?? "-"} | ${row.compiled ?? "-"} (${row.compiledAfterAll ?? "-"} after all) | ${row.compiledBytes ?? "-"} | ${row.error ? "ERROR " + row.error : row.lazyEqual ? "yes" : "NO " + JSON.stringify(row.lazyDiff)} | ${row.trimmedBytes ?? "-"} | ${row.error ? "-" : row.trimEqual ? "yes" : "NO " + JSON.stringify(row.trimDiff)} | ${row.slimBytes ?? "-"} | ${row.error ? "-" : row.slimEqual ? "yes" : "NO " + JSON.stringify(row.slimDiff)} |`);
}
writeFileSync(join(ROOT, outDir, "lazy-check.json"), JSON.stringify(results, null, 1));
