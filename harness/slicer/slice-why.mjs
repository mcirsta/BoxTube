// Explains a slice: why is a symbol kept (shortest reference chain from the entry) and what the big contributors are.
// Usage: node harness/slicer/slice-why.mjs <player.js> <entry> [symbol ...]
import { readFileSync } from "node:fs";
import { slicePlayer } from "./slice.mjs";
const [file, entry, ...syms] = process.argv.slice(2);
const src = readFileSync(file, "utf8");
let D;
const { stats } = slicePlayer(src, { entries: [entry], tail: "url.set(1);url.get(1);url.clone();", log: (d) => (D = d) });
console.log(JSON.stringify({ ...stats, aliasSyms: stats.aliasSyms }));
const { S, keep, defs, members, needSym, toks } = D;
const declared = new Set([...defs.keys()]);
// length histogram of plain top-level names, and how many kept statements each kind contributes
const hist = {}; for (const s of needSym) if (!s.startsWith("g.")) hist[s.length] = (hist[s.length] || 0) + 1;
console.log("needed plain names by length:", JSON.stringify(hist));
const byKind = {}; S.forEach((st, i) => { if (keep[i]) { byKind[st.kind] = byKind[st.kind] || [0, 0]; byKind[st.kind][0]++; byKind[st.kind][1] += st.bytes; } });
console.log("kept by kind [count, bytes]:", JSON.stringify(byKind));
// fan-out: which kept statements mention the most top-level names
const fan = []; S.forEach((st, i) => { if (keep[i]) { let n = 0; for (const v of st.ids) if (defs.has(v) || members.has(v)) n++; n += st.gprops.size; fan.push([n, st.bytes, src.slice(toks[st.a][1], toks[st.a][1] + 60).replace(/\s+/g, " ")]); } });
fan.sort((a, b) => b[0] - a[0]);
console.log("largest fan-out (names mentioned, bytes, start):"); for (const f of fan.slice(0, 12)) console.log("  ", f.join(" | "));
// reference chain for the requested symbols (BFS over "statement of X mentions Y")
const stmtsOf = (sym) => [...(defs.get(sym) || []), ...((members.get(sym) || []).map((m) => m.i))].filter((i) => keep[i]);
const prev = new Map([[entry, null]]), q = [entry];
while (q.length) { const s = q.shift(); for (const i of stmtsOf(s)) { const st = S[i]; const outs = [...st.ids].filter((v) => defs.has(v) || members.has(v)).concat([...st.gprops].map((v) => "g." + v)); for (const o of outs) if (!prev.has(o)) { prev.set(o, s); q.push(o); } } }
for (const s of syms) { const chain = []; for (let c = s; c != null; c = prev.get(c)) chain.unshift(c); console.log("chain to", s + ":", prev.has(s) ? chain.join(" -> ") : "(not reached by name; kept through a property mention or not kept)"); }
// depth histogram: how far from the entry the kept symbols are
const depth = new Map(); for (const s of prev.keys()) { let d = 0; for (let c = s; prev.get(c) != null; c = prev.get(c)) d++; depth.set(d, (depth.get(d) || 0) + 1); }
console.log("symbols by distance from entry:", JSON.stringify([...depth].sort((a, b) => a[0] - b[0])));
