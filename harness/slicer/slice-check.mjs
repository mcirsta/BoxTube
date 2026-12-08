// Checks the slicer against the full solver on player files.
// For each player: full preprocess (the existing AST solver, in the Node reference) gives the reference answers,
// the entry name and the solver tail; the slicer cuts the ORIGINAL player; both are run on the same challenges.
// Usage: node harness/slicer/slice-check.mjs [player.js ...]   (default: every player in fixtures/2026-12-06)
//        --out dir   where to write <name>.slice.js (default build/work/slices)   --no-member-slice
import { readFileSync, writeFileSync, mkdirSync, readdirSync } from "node:fs";
import { join, basename, relative } from "node:path";
import { ROOT } from "../ref/net.mjs";
import { makeRuntime } from "../ref/node-ref.mjs";
import { slicePlayer } from "./slice.mjs";

const args = process.argv.slice(2), flag = (k) => args.includes("--" + k), arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const outDir = arg("out", "build/work/slices");
let files = args.filter((a, i) => !a.startsWith("--") && args[i - 1] !== "--out");
if (!files.length) files = readdirSync(join(ROOT, "fixtures/2026-12-06")).filter((f) => /^player-.*\.js$/.test(f)).map((f) => "fixtures/2026-12-06/" + f);
mkdirSync(join(ROOT, outDir), { recursive: true });

const N_IN = ["rYKKd90cGmViBQaX", "SvbBF-TW0oaneNlRGN", "6xBqavbcxyIu0M77zu", "abcdefghijklmnop"];
const SIG_IN = [Array.from({ length: 0x6b }, (_, i) => String.fromCharCode(i)).join(""), "AOq0QJ8wRgIhAJkZt3sQp0V1yq3x-Kq4n7mN1zZ0b3hH8dS9fT6uY5wEAiEA2pL9cX7vB4nM1kJ0hG3fD6sA5qW8eR2tY7uI9oP0aSdF"];

console.log("| player | bytes | slice bytes | ratio | statements kept | answers equal | full: prep / load ms | slice: cut / load ms |");
console.log("|---|---|---|---|---|---|---|---|");
const results = [];
for (const f of files) {
  const rel = relative(ROOT, join(ROOT, f)).replace(/\\/g, "/"), name = basename(f, ".js");
  const src = readFileSync(join(ROOT, rel), "utf8");
  const row = { player: name, bytes: src.length };
  try {
    // reference: the full solver
    const rt = makeRuntime([]);
    const preRel = `${outDir}/${name}.full.pre.js`;
    let t = performance.now();
    await rt.run(`yt_preprocess(${JSON.stringify(rel)}, ${JSON.stringify(preRel)})`);
    row.fullPrepMs = Math.round(performance.now() - t);
    const pre = readFileSync(join(ROOT, preRel), "utf8");
    t = performance.now(); await rt.run(`yt_load(${JSON.stringify(preRel)})`); row.fullLoadMs = Math.round(performance.now() - t);
    const ref = { n: {}, sig: {} };
    for (const c of N_IN) ref.n[c] = (await rt.run(`yt_solve("n", ${JSON.stringify(c)})`)).value;
    for (const c of SIG_IN) ref.sig[c] = (await rt.run(`yt_solve("sig", ${JSON.stringify(c)})`)).value;
    // what the slicer borrows from the full solver for now: preamble (environment stubs), tail, entry name
    const i0 = pre.indexOf("var _yt_player = {};"), i1 = pre.lastIndexOf("_result.n = "), i2 = pre.lastIndexOf("})(_yt_player);");
    if (i0 < 0 || i1 < 0 || i2 < 0) throw new Error("unexpected shape of the full solver's output");
    const preamble = pre.slice(0, i0), tail = pre.slice(i1, i2);
    const entries = [...new Set([...tail.matchAll(/const url = ([\w$.]+)\(/g)].map((m) => m[1]))];
    row.entries = entries;
    t = performance.now();
    const { code, stats } = slicePlayer(src, { entries, tail, preamble, memberSlice: !flag("no-member-slice"), keepEffects: arg("effects", "attributed") });
    row.sliceCutMs = Math.round(performance.now() - t);
    Object.assign(row, stats);
    const sliceRel = `${outDir}/${name}.slice.js`;
    writeFileSync(join(ROOT, sliceRel), code);
    const rt2 = makeRuntime([]);
    t = performance.now(); await rt2.run(`yt_load(${JSON.stringify(sliceRel)})`); row.sliceLoadMs = Math.round(performance.now() - t);
    let equal = true; const diffs = [];
    for (const c of N_IN) { let v; try { v = (await rt2.run(`yt_solve("n", ${JSON.stringify(c)})`)).value; } catch (e) { v = "ERR " + String(e.message || e).split("\n")[0]; } if (v !== ref.n[c]) { equal = false; diffs.push(`n ${c}: ${v} != ${ref.n[c]}`); } }
    for (const c of SIG_IN) { let v; try { v = (await rt2.run(`yt_solve("sig", ${JSON.stringify(c)})`)).value; } catch (e) { v = "ERR " + String(e.message || e).split("\n")[0]; } if (v !== ref.sig[c]) { equal = false; diffs.push(`sig: ${String(v).slice(0, 80)}`); } }
    row.equal = equal; row.diffs = diffs.slice(0, 3);
  } catch (e) { row.error = String(e.message || e).split("\n").slice(0, 2).join(" | ").slice(0, 300); }
  results.push(row);
  console.log(`| ${row.player} | ${row.bytes} | ${row.sliceBytes ?? "-"} | ${row.sliceBytes ? (100 * row.sliceBytes / row.bytes).toFixed(1) + "%" : "-"} | ${row.keptStatements ?? "-"}/${row.statements ?? "-"} | ${row.error ? "ERROR " + row.error : row.equal ? "yes" : "NO " + row.diffs.join("; ")} | ${row.fullPrepMs ?? "-"} / ${row.fullLoadMs ?? "-"} | ${row.sliceCutMs ?? "-"} / ${row.sliceLoadMs ?? "-"} |`);
}
writeFileSync(join(ROOT, outDir, "slice-check.json"), JSON.stringify(results, null, 1));
