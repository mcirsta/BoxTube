// Finds the player's "make a stream URL object" entry function without a syntax tree, and builds the solver tail.
// Same idea as the full (AST) solver, done on text and tokens so that it can be ported to a few hundred lines of C:
//   direct form      NAME=function(a,b,c){...; a.set("alr","yes"); ...}          -> call NAME(url,"s",sig)
//   dispatcher form  strings come from a table T='..}..'.split("}") and the function is selected by two numbers:
//                    x[T[h^P]](T[h^A],T[h^B]) with h=b^a   -> find P,A,B that spell set/alr/yes, then a call site
//                    NAME(a,b,...) with a^b == h           -> call NAME(a,b,url,"s",sig)
import { readFileSync } from "node:fs";
import { splitStatements } from "./slice.mjs";

const esc = (s) => s.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");

/** Name of the top-level function that contains offset `at`. */
function enclosing(src, at) {
  try {
    const { toks, stmts } = splitStatements(src);
    for (const [a, b] of stmts) {
      if (toks[a][1] > at || toks[b][2] < at) continue;
      const head = src.slice(toks[a][1], Math.min(toks[a][1] + 120, toks[b][2]));
      const m = /^function\s+([\w$]+)\s*\(/.exec(head) || /^(?:var\s+)?([\w$.]+)\s*=\s*function\s*\(/.exec(head);
      if (m) return m[1];
    }
  } catch { /* other wrapper shape: fall through to the text scan */ }
  const before = src.slice(Math.max(0, at - 4000), at);
  let m, last = null; const re = /function\s+([\w$]+)\s*\(|([\w$.]+)\s*=\s*function\s*\(/g;
  while ((m = re.exec(before))) last = m[1] || m[2];
  return last;
}

/** If offset `at` is at the top level of the body of  function NAME(..){  or  NAME=function(..){ , returns NAME. */
function functionAround(src, at) {
  let depth = 0, q = at;
  for (; q > at - 4000 && q >= 0; q--) { const c = src[q]; if (c === "}") depth++; else if (c === "{") { if (depth === 0) break; depth--; } }
  if (src[q] !== "{" || src[q - 1] !== ")") return null;
  let p = q - 1, par = 0;
  for (; p > q - 400; p--) { const c = src[p]; if (c === ")") par++; else if (c === "(") { par--; if (!par) break; } }
  const m = /(?:(async\s+)?function\s+([\w$]+)|([\w$.]+)\s*=\s*function)\s*$/.exec(src.slice(Math.max(0, p - 80), p));
  return m && !m[1] ? m[2] || m[3] : null;
}

function stringTable(src) {
  const head = src.slice(0, 400000);
  const re = /([\w$.]+)=('(?:[^'\\\n]|\\.){2000,}'|"(?:[^"\\\n]|\\.){2000,}")\.split\((["'])(.+?)\3\)/g; let m;
  while ((m = re.exec(head))) {
    const list = Function("return " + m[2])().split(m[4]);
    const s = list.indexOf("set"), a = list.indexOf("alr"), y = list.indexOf("yes");
    if (s >= 0 && a >= 0 && y >= 0) return { name: m[1], set: s, alr: a, yes: y };
  }
  return null;
}

export function findEntry(src) {
  // direct form: the statement  <identifier>.set("alr","yes");  at the top level of a plain (non-async) function
  const dre = /;[\w$]+\.set\("alr","yes"\);/g; let d;
  while ((d = dre.exec(src))) { const name = functionAround(src, d.index); if (name) return { how: "direct", name, call: name + "(" }; }
  const T = stringTable(src);
  if (!T) throw new Error("entry not found: no literal alr/yes call and no string table with set/alr/yes");
  const t = esc(T.name);
  // table index is either a plain number or  <var>^<number>
  const ix = "(?:([\\w$]+)\\^)?(\\d+)";
  const re = new RegExp("\\[" + t + "\\[" + ix + "\\]\\]\\(" + t + "\\[" + ix + "\\]," + t + "\\[" + ix + "\\]\\)", "g"); let m;
  while ((m = re.exec(src))) {
    const P = +m[2], A = +m[4], B = +m[6], xor = !!(m[1] && m[3] && m[5]);
    if ((P ^ A) !== (T.set ^ T.alr) || (A ^ B) !== (T.alr ^ T.yes)) continue;
    const name = enclosing(src, m.index); if (!name) continue;
    if (!xor) { if (P === T.set) return { how: "table-direct", name, call: name + "(" }; continue; }
    const key = P ^ T.set;
    const cs = new RegExp("(?:^|[^\\w$.])" + esc(name) + "\\((\\d+),(\\d+)[,)]", "g"); let c;
    while ((c = cs.exec(src))) { const a = +c[1], b = +c[2]; if ((a ^ b) === key || a + b === key || a - b === key) return { how: "dispatcher", name, key, call: `${name}(${a}, ${b}, ` }; }
  }
  throw new Error("entry not found: string table present but no set(alr,yes) call matched");
}

// Preamble (environment stubs) and solver tail are fixed text taken from the full solver's output; only the entry
// call differs between players.  solver-template.json is written by make-template.mjs.
let TPL = null;
export function solverText(call) {
  TPL ||= JSON.parse(readFileSync(new URL("./solver-template.json", import.meta.url), "utf8"));
  return { preamble: TPL.preamble, tail: TPL.tail.split("@@CALL@@").join(call) };
}
