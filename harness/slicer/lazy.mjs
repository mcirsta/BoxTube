// Lazy player: instead of deciding statically what the solver needs (YouTube merges unrelated code into shared
// dispatcher functions, which defeats name-based slicing), every top-level function body is replaced by a stub
// that compiles the real body on first call. The engine then parses stubs plus only the functions that actually
// run. Nothing is ever missing, so there is no correctness risk from the cut itself.
//
//   X=function(a,b){BODY};      ->   X=function(){return __L(17,this,arguments)};
//   g.m.foo=function(a){BODY};  ->   g.m.foo=function(){return __L(18,this,arguments)};
//
// __L lives inside the player's wrapper function and uses direct eval, so a compiled body sees the same top-level
// names as before. Bodies are kept in one string (__S); a device build would read them from the player file on
// disk instead. Uses the same token scan as slice.mjs: no syntax tree.
//
// lazifyPlayer(src, { tail, preamble, minBytes, only }) -> { code, stats }
//   only: optional Set of body indices to keep as real lazy bodies; all others become stubs that throw
//         (used to write a "trimmed" file from a recorded run).
import { splitStatements, lazyRange, lazyRuntime, lazyText } from "./slice.mjs";

export const PROBE_HOOK = "_result.probe=function(c){return eval(c)};\n";
export function lazifyPlayer(src, { tail, preamble = "", minBytes = 80, only = null, embed = true }) {
  const { toks, stmts, bodyStart, bodyEnd } = splitStatements(src);
  const txt = (k) => src.slice(toks[k][1], toks[k][2]);
  const bodies = [];                      // [start, end) of each lazified function expression in src
  let out = "", hoist = "", lazyBytes = 0, eagerBytes = 0, dropped = 0;
  for (const [a, b] of stmts) {
    const stmtText = src.slice(toks[a][1], toks[b][2]);
    const lr = lazyRange(src, toks, a, b, minBytes);
    if (!lr) { out += stmtText + (stmtText.endsWith(";") || stmtText.endsWith("}") ? "" : ";") + "\n"; eagerBytes += stmtText.length; continue; }
    const i = bodies.length, s = lr[0], e = lr[1];
    bodies.push(lr); lazyBytes += e - s;
    if (only && !only.has(i)) dropped++;
    if (lr.decl) hoist += "var " + lr.decl + "=__M(" + i + ");\n";   // function declarations are hoisted, so their stubs go first
    else out += src.slice(toks[a][1], s) + "__M(" + i + ");\n";      // one shared stub function: thousands of closures, not thousands of functions
  }
  // body store
  let store = "", offs = [];
  bodies.forEach((lr, i) => { if (only && !only.has(i)) { offs.push(-1, -1); return; } const t = lazyText(src, lr); offs.push(store.length, store.length + t.length); store += t; });
  const rt = lazyRuntime(offs, embed ? store : "");
  const head = src.slice(0, bodyStart), foot = src.slice(bodyEnd);
  // probe hook: lets the host try entry candidates inside the player's scope (yt_entry_check). Not in the slim file.
  const code = preamble + head + "\n" + rt + PROBE_HOOK + hoist + out + tail + "\n" + foot;
  return { code, stats: { playerBytes: src.length, statements: stmts.length, lazyBodies: bodies.length, lazyBytes, eagerBytes, storeBytes: store.length, droppedBodies: dropped, outBytes: code.length, skeletonBytes: code.length - store.length } };
}
