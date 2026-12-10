// Shared by the Node and Chrome op tracers: the BotGuard VM evals small handler functions ("ops") for every
// interaction with the outside world. We put conditional breakpoints (never pausing) on the ones that call, construct,
// read, test or write host properties, and log their operands. The op source is not modified, so the program's own
// integrity hashing is unaffected.
export const HELPER = `(function (g) {
  var log = [], ots = Object.prototype.toString, fts = Function.prototype.toString, busy = false;
  function d(v, deep) { try {
    if (typeof v === "function") { var s = fts.call(v); return /\\[native code\\]/.test(s) ? "fn:" + (v.name || "?") : "fn<script " + s.length + ">"; }
    if (typeof v === "string") return JSON.stringify(v.length > 60 ? v.slice(0, 60) + "..." : v);
    if (typeof v === "number") return Math.abs(v) > 1e6 || (v % 1) ? "num" : String(v);
    if (v === null || typeof v !== "object") return String(v);
    if (Array.isArray(v)) return deep ? "[" + v.slice(0, 6).map(function (x) { return d(x, false); }).join(",") + "]" : "arr" + v.length;
    var t = ots.call(v).slice(8, -1); var c = t === "Object" && Object.prototype.hasOwnProperty.call(v, "constructor") && typeof v.constructor === "function" && v.constructor.name;
    if (c) return "<proto " + c + ">";
    return t === "Object" ? "{" + Object.keys(v).slice(0, 5).join(",") + "}" : "<" + t + ">";
  } catch (e) { return "?"; } }
  Object.defineProperty(g, "__TR", { enumerable: false, configurable: true, value: function (kind, a, b, c) {
    if (busy) return false; busy = true;
    try { log.push(kind === "mix" ? "mix r" + a + " -> r" + b + " = " + (typeof c) + " " + (function () { try { return typeof c === "function" ? "fn" : Array.isArray(c) ? "[" + c.slice(0, 8).map(function (x) { return typeof x === "function" ? "fn" : String(x).slice(0, 40); }).join(",") + "]" : JSON.stringify(typeof c === "string" ? c.slice(0, 300) : c); } catch (e) { return "?"; } })() : kind === "call" ? "call " + (Array.isArray(b) && b.length <= 6 ? "arr" + b.length + JSON.stringify(b, function (k, v) { return typeof v === "object" && v !== null && k !== "" ? (Array.isArray(v) ? "arr" + v.length : "obj") : typeof v === "function" ? "fn" : typeof v === "string" && v.length > 40 ? v.slice(0, 40) + "..." : v; }) : d(b)) + " . " + d(a) + " " + d(c, true) + (function () { var o = ""; for (var i = 0; c && i < c.length; i++) { var v = c[i]; if (Array.isArray(v) && v.length >= 24 && v.length <= 160 && v.every(function (x) { return typeof x === "number" && x >= 0 && x < 256; })) o += " ::" + v.join(","); } return o; })() : kind === "new" ? "new " + d(b) + " " + d(c, true) : kind === "set" ? "set " + d(a) + " [" + d(b) + "] = " + d(c) : kind + " " + d(a) + " [" + d(b) + "]" + (kind === "get" ? " => " + (function () { try { return d(a[b]); } catch (e) { return "THROWS " + e.message; } })() : kind === "in" ? " => " + (function () { try { return String(b in a); } catch (e) { return "THROWS"; } })() : "")); } catch (e) {}
    busy = false; return false; } });
  var pcs = [], ops = {};
  Object.defineProperty(g, "__TRPC", { enumerable: false, configurable: true, value: function (pc, op, h, key) { pcs.push(pc + ":" + op + (key === undefined ? "" : ":" + key)); if (typeof h === "function" && !ops[op]) { try { ops[op] = fts.call(h); } catch (e) {} } return false; } });
  Object.defineProperty(g, "__TROPS", { enumerable: false, configurable: true, value: function () { return JSON.stringify(ops); } });
  Object.defineProperty(g, "__TRPCLOG", { enumerable: false, configurable: true, value: function () { return pcs.join(" "); } });
  Object.defineProperty(g, "__TRLOG", { enumerable: false, configurable: true, value: function () { return JSON.stringify(log); } });
})(globalThis);`;

/** For an op's source text, returns [{ column, condition }] breakpoints (empty when the op is not interesting). */
export function breakpointsFor(src) {
  const out = []; let m;
  if (src.length > 1200) return out;
  if ((m = /(\w+)\.apply\((\w+),(\w+)\.(\w+)\)/.exec(src))) out.push({ column: m.index, condition: `typeof __TR==="function"&&__TR("call",${m[1]},${m[2]},${m[3]}.${m[4]})` });
  if ((m = /(\w+)=(\w+)==0\?new (\w+)\[(\w+)\]/.exec(src))) {
    const a = /(\w+)=(\w+)\.Y,/.exec(src) || /(\w+)=\w+\.Y/.exec(src);
    out.push({ column: src.indexOf("new ", m.index), all: /new \w+\[\w+\]/g, condition: `typeof __TR==="function"&&__TR("new",0,${m[4]},${a ? a[1] : "0"})` });
  }
  if ((m = /\((\w+),(\w+),(\w+)\[(\w+)\]\)\}$/.exec(src))) out.push({ column: m.index, condition: `typeof __TR==="function"&&__TR("get",${m[3]},${m[4]})` });
  else if ((m = /\((\w+)\((\w+),(\w+),(\w+)\[(\w+)\]\),/.exec(src))) out.push({ column: m.index + 1 + m[1].length, condition: `typeof __TR==="function"&&__TR("get",${m[4]},${m[5]})` });
  if ((m = /\((\w+),(\w+),(\w+) in (\w+)\|0\)/.exec(src))) out.push({ column: m.index, condition: `typeof __TR==="function"&&__TR("in",${m[4]},${m[3]})` });
  return out;
}

/** Instruction-level trace: one breakpoint on the VM's dispatch site in the interpreter script, logging "pc:opcode" for
 *  every instruction (HELPER's __TRPC / __TRPCLOG). Two environments running the same saved program can then be
 *  compared instruction by instruction. withKey: also log register 212, from which the VM derives the key that decrypts its own bytecode (a wrong key derails the program without a visible error). Returns { lineNumber, columnNumber, condition } or null. */
export function pcBreakpoint(src, withKey) {
  const d = /\?(\w+)\((\w+),(\w+)\):(\w+)\(\2,0,\[(\w+),21,(\w+)\],255\)/.exec(src), a = /if\((\w+)=(\w+)\((\w+),178\),\1>=\w+\)break/.exec(src);
  if (!d || !a) return null;
  const idx = d.index + 1, nl = src.lastIndexOf("\n", idx);
  return { lineNumber: src.slice(0, idx).split("\n").length - 1, columnNumber: idx - nl - 1, condition: `typeof __TRPC==="function"&&__TRPC(${a[1]},${d[6]},${d[1]}${withKey ? `,(function(){try{return String(${a[2]}(${a[3]},212))}catch(e){return "E"}})()` : ""})` };
}

/** Register-write trace: one breakpoint at the top of the VM's "set register" function, logging "mix r0 -> r<reg> = value"
 *  through HELPER's __TR. Values the program computes about its surroundings travel through registers into register
 *  212, the key its bytecode is decrypted with; the first write that differs between two environments running the
 *  same saved program names the observation that differs. Returns { lineNumber, columnNumber, condition } or null. */
export function writeBreakpoint(src) {
  // the setter is recognised by its special case for registers 178 (pc) and 220: F=function(M,u,h){if(u==178||u==220)...
  const f = /[,;{ ][\w$]+=function\((\w+),(\w+),(\w+)\)\{(?=if\(\2==178\|\|\2==220\))/.exec(src);
  if (!f) return null;
  const idx = f.index + f[0].length, nl = src.lastIndexOf("\n", idx);
  return { lineNumber: src.slice(0, idx).split("\n").length - 1, columnNumber: idx - nl - 1, condition: `typeof __TR==="function"&&__TR("mix",0,${f[2]},${f[3]})` };
}
