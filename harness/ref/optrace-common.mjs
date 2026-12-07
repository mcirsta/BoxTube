// Shared by the Node and Chrome op tracers: the BotGuard VM evals small handler functions ("ops") for every
// interaction with the outside world. We put conditional breakpoints (never pausing) on the ones that call, construct,
// read, test or write host properties, and log their operands. The op source is not modified, so the program's own
// integrity hashing is unaffected.
export const HELPER = `(function (g) {
  var log = [], ots = Object.prototype.toString, fts = Function.prototype.toString, busy = false;
  function d(v, deep) { try {
    if (typeof v === "function") { var s = fts.call(v); return /\[native code\]/.test(s) ? "fn:" + (v.name || "?") : "fn<script " + s.length + ">"; }
    if (typeof v === "string") return JSON.stringify(v.length > 60 ? v.slice(0, 60) + "..." : v);
    if (typeof v === "number") return Math.abs(v) > 1e6 || (v % 1) ? "num" : String(v);
    if (v === null || typeof v !== "object") return String(v);
    if (Array.isArray(v)) return deep ? "[" + v.slice(0, 6).map(function (x) { return d(x, false); }).join(",") + "]" : "arr" + v.length;
    var t = ots.call(v).slice(8, -1); return t === "Object" ? "{" + Object.keys(v).slice(0, 5).join(",") + "}" : "<" + t + ">";
  } catch (e) { return "?"; } }
  Object.defineProperty(g, "__TR", { enumerable: false, configurable: true, value: function (kind, a, b, c) {
    if (busy) return false; busy = true;
    try { log.push(kind === "call" ? "call " + d(b) + " . " + d(a) + " " + d(c, true) : kind === "new" ? "new " + d(b) + " " + d(c, true) : kind === "set" ? "set " + d(a) + " [" + d(b) + "] = " + d(c) : kind + " " + d(a) + " [" + d(b) + "]" + (kind === "get" ? " => " + (function () { try { return d(a[b]); } catch (e) { return "THROWS " + e.message; } })() : kind === "in" ? " => " + (function () { try { return String(b in a); } catch (e) { return "THROWS"; } })() : "")); } catch (e) {}
    busy = false; return false; } });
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
