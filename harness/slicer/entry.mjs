// Finds the player's "make a stream URL object" entry function without a syntax tree, and builds the solver tail.
// Same rules as the full (AST) solver, applied to the token stream of the top-level statements so that they port to
// plain C++ (harness/native/slicer.h, kept in step with this file):
//
//   For each top-level function, in file order:
//   direct form   its body has the statement  x.set("alr","yes");                    -> call NAME(url,"s",sig)
//   table forms   strings come from a name table T, found in the first 30 statements: '..}..'.split("}") or an array
//                 of more than 500 strings. The body must contain  new X(a,!0)  and a call  x[T[v^P]](T[v^A],T[v^B])
//                 whose indices spell set/alr/yes under one key (key = P^set). How the key reaches v decides the call:
//                   - plain indices, no v                                              -> NAME(url,"s",sig)
//                   - a call site NAME(a,b,..) / (0,NAME)(a,b,..) with a^b, a+b or a-b == key -> NAME(a,b,url,"s",sig)
//                   - a call site NAME(key,..)                                         -> NAME(key,url,"s",sig)
//                   - one of the first 5 statements initialises from a global (var v=G[37]%51070)
//                                                                                      -> G[37]=<value>; NAME(url,"s",sig)
//
// Second layer (findEntries): the strict rules above describe today's players. The loose rules only ask "which
// functions mention alr and yes at all, literally or through the name table under some key, and which leading
// numbers are they called with anywhere". They over-generate on purpose; the candidates are then tried in the engine
// against the loaded lazy player (yt_entry_check in harness/js/driver.js) and the first one that behaves like the
// entry wins: get("alr") is "yes", n changes and is stable, the signature comes back as a fixed rearrangement.
import { readFileSync } from "node:fs";
import { splitStatements } from "./slice.mjs";

/** -> { how, name, call, setup }   call is the text up to the first real argument; setup is "" or a statement to run first. */
export function findEntry(src) { return scan(src, false)[0]; }
/** -> candidates, most trusted first: the strict rules' answer (unless strict === false or it has none), then the
 *  loose ones. Empty list: nothing in the file mentions alr / yes in a top-level function. */
export function findEntries(src, { strict = true } = {}) { return scan(src, true, strict); }

function scan(src, wantLoose, wantStrict = true) {
  const { toks, stmts } = splitStatements(src), N = toks.length;
  const txt = (k) => src.slice(toks[k][1], toks[k][2]);
  const is = (k, v) => k >= 0 && k < N && toks[k][0] !== "s" && toks[k][0] !== "t" && toks[k][2] - toks[k][1] === v.length && src.startsWith(v, toks[k][1]);
  const isId = (k) => k < N && toks[k][0] === "i";
  const isNum = (k) => k < N && toks[k][0] === "n" && /^\d+$/.test(txt(k));
  const isStr = (k, v) => k < N && toks[k][0] === "s" && txt(k).slice(1, -1) === v;
  const closer = (k, open, close, limit) => { let d = 0; for (; k <= limit; k++) { if (is(k, open)) d++; else if (is(k, close) && !--d) return k; } return -1; };

  // ---- name table, in the first 30 statements:  T='a}b}c'.split("}")  or  T=["a","b",...] (more than 500 strings)
  let T = null;
  const tableFrom = (eq, list) => {   // eq: index of "=";  the name is the id(.id)* path before it
    let k = eq - 1; if (!isId(k)) return null; while (is(k - 1, ".") && isId(k - 2)) k -= 2;
    const s = list.indexOf("set"), a = list.indexOf("alr"), y = list.indexOf("yes");
    return s >= 0 && a >= 0 && y >= 0 ? { path: Array.from({ length: eq - k }, (_, i) => txt(k + i)), set: s, alr: a, yes: y } : null;
  };
  const strVal = (k) => Function("return " + txt(k))();
  for (const [a, b] of stmts.slice(0, 30)) {
    for (let k = a; k < b && !T; k++) {
      if (!is(k, "=")) continue;
      if (k + 1 < N && toks[k + 1][0] === "s" && is(k + 2, ".") && is(k + 3, "split") && is(k + 4, "(") && k + 5 < N && toks[k + 5][0] === "s" && is(k + 6, ")")) T = tableFrom(k, strVal(k + 1).split(strVal(k + 5)));
      else if (is(k + 1, "[") && k + 2 < N && toks[k + 2][0] === "s") {
        const list = []; let j = k + 2;
        while (j < N && toks[j][0] === "s" && (is(j + 1, ",") || is(j + 1, "]"))) { list.push(j); if (is(j + 1, "]")) break; j += 2; }
        if (list.length > 500 && is(j + 1, "]")) T = tableFrom(k, list.map(strVal));
      }
    }
    if (T) break;
  }
  // T[ <num> | v^<num> | <num>^v ]  starting at token k  -> { val, xor, end } (end: index after "]")
  const tableIndex = (k) => {
    for (const p of T.path) { if (!is(k, p)) return null; k++; }
    if (!is(k, "[")) return null; k++;
    if (isNum(k) && is(k + 1, "]")) return { val: +txt(k), xor: false, end: k + 2 };
    if (isId(k) && is(k + 1, "^") && isNum(k + 2) && is(k + 3, "]")) return { val: +txt(k + 2), xor: true, end: k + 4 };
    if (isNum(k) && is(k + 1, "^") && isId(k + 2) && is(k + 3, "]")) return { val: +txt(k), xor: true, end: k + 4 };
    return null;
  };

  // ---- plain functions at top level:  function NAME(..){..}  |  PATH=function(..){..};  |  var A=..,NAME=function(..){..},..;
  const fns = [];
  for (const [a, b] of stmts) {
    if (is(a, "function") && isId(a + 1) && is(a + 2, "(")) { fns.push({ name: txt(a + 1), par: a + 2, b }); continue; }
    if (is(a, "var") || is(a, "let") || is(a, "const")) {
      const extra = !is(a, "var");
      for (let k = a + 1, d = 0; k < b; k++) {
        if (toks[k][0] === "p") { const ch = src[toks[k][1]]; if (ch === "(" || ch === "[" || ch === "{") d++; else if (ch === ")" || ch === "]" || ch === "}") d--; }
        if (d === 0 && isId(k) && (k === a + 1 || is(k - 1, ",")) && is(k + 1, "=") && is(k + 2, "function") && is(k + 3, "(")) fns.push({ name: txt(k), par: k + 3, b, extra });
      }
      continue;
    }
    if (isId(a) && !is(a, "async")) { let k = a + 1; while (is(k, ".") && isId(k + 1)) k += 2; if (is(k, "=") && is(k + 1, "function") && is(k + 2, "(")) fns.push({ name: src.slice(toks[a][1], toks[k - 1][2]), par: k + 2, b }); }
  }
  // key read from a global in one of the first <maxStmts> statements of the body o..c:  var v=G[37]%51070;  or  v=G.x^12;
  // -> setup statements that make the initialiser evaluate to key. allEq: look at every "=" (loose), not only the first.
  const member = (k, end) => { if (!isId(k)) return -1; let j = k + 1, acc = 0; while (j < end) { if (is(j, ".") && isId(j + 1)) { j += 2; acc++; } else if (is(j, "[")) { const cl = closer(j, "[", "]", end - 1); if (cl < 0) return -1; j = cl + 1; acc++; } else break; } return acc ? j : -1; };
  const text = (k, j) => { let o2 = ""; for (let i = k; i < j; i++) o2 += txt(i); return o2; };
  const globalSetups = (o, c, key, maxStmts, allEq) => {
    const found = [];
    for (let s0 = o + 1, n = 0; s0 < c && n < maxStmts; n++) {
      let e = s0, d = 0;   // end of this statement: ";" at depth 0
      for (; e < c; e++) { if (toks[e][0] === "p") { const ch = src[toks[e][1]]; if (ch === "(" || ch === "[" || ch === "{") d++; else if (ch === ")" || ch === "]" || ch === "}") d--; else if (ch === ";" && d === 0) break; } }
      if (is(s0, "var") || is(s0, "let") || is(s0, "const") || isId(s0)) {
        d = 0;
        for (let k = s0; k < e; k++) {
          if (toks[k][0] === "p") { const ch = src[toks[k][1]]; if (ch === "(" || ch === "[" || ch === "{") d++; else if (ch === ")" || ch === "]" || ch === "}") d--; }
          if (d !== 0 || !is(k, "=")) continue;
          // initialiser: up to "," at depth 0 or the end of the statement
          const q = k + 1; let r = q, d2 = 0;
          for (; r < e; r++) { if (toks[r][0] === "p") { const ch = src[toks[r][1]]; if (ch === "(" || ch === "[" || ch === "{") d2++; else if (ch === ")" || ch === "]" || ch === "}") d2--; else if (ch === "," && d2 === 0) break; } }
          const m = member(q, r); let setup = null;
          if (m === r) setup = `${text(q, m)} = ${key}`;
          else if (m > 0 && m + 2 === r && toks[m][0] === "p" && isNum(m + 1)) setup = formula(text(q, m), txt(m), +txt(m + 1), key, true);
          else if (isNum(q) && toks[q + 1] && toks[q + 1][0] === "p" && member(q + 2, r) === r) setup = formula(text(q + 2, r), txt(q + 1), +txt(q), key, false);
          if (setup) found.push(setup);
          if (!allEq) break;
        }
      }
      s0 = e + 1;
    }
    return found;
  };
  const bodyOf = (par, b) => { const pe = closer(par, "(", ")", b); if (pe < 0 || !is(pe + 1, "{")) return null; const o = pe + 1, c = closer(o, "{", "}", b); return c < 0 ? null : [o, c]; };

  const strict = () => {
  for (const { name, par, b, extra } of fns) {
    if (extra) continue;
    const pe = closer(par, "(", ")", b); if (pe < 0 || !is(pe + 1, "{")) continue;
    const o = pe + 1, c = closer(o, "{", "}", b); if (c < 0) continue;

    // ---- direct form: statement  x.set("alr","yes")  at the top level of the body
    for (let k = o + 1, d = 0; k < c; k++) {
      if (toks[k][0] === "p") { const ch = src[toks[k][1]]; if (ch === "(" || ch === "[" || ch === "{") d++; else if (ch === ")" || ch === "]" || ch === "}") d--; }
      if (d === 0 && isId(k) && (k === o + 1 || is(k - 1, ";") || is(k - 1, "}") || is(k - 1, "{")) && is(k + 1, ".") && isId(k + 2) && is(k + 3, "(") && isStr(k + 4, "alr") && is(k + 5, ",") && isStr(k + 6, "yes") && is(k + 7, ")") && (is(k + 8, ";") || k + 8 === c))
        return { how: "direct", name, call: name + "(", setup: "" };
    }
    if (!T) continue;

    // ---- table forms. The entry builds its URL object with  new X(a,!0)
    let hasNew = false;
    for (let k = o + 1; k < c && !hasNew; k++) {
      if (!is(k, "new")) continue;
      let p = k + 1; while (p < c && !is(p, "(") && (isId(p) || is(p, "."))) p++;
      if (!is(p, "(")) continue;
      const e = closer(p, "(", ")", c); if (e < 0) continue;
      for (let j = p + 1, d = 0; j < e; j++) {
        if (toks[j][0] === "p") { const ch = src[toks[j][1]]; if (ch === "(" || ch === "[" || ch === "{") d++; else if (ch === ")" || ch === "]" || ch === "}") d--; }
        if (d === 0 && is(j, ",")) { hasNew = (is(j + 1, "!") && is(j + 2, "0") || is(j + 1, "true")) && (is(j + 3, ",") || j + 3 === e || (is(j + 1, "true") && (is(j + 2, ",") || j + 2 === e))); break; }
      }
    }
    if (!hasNew) continue;
    // first call  x[T[P]](T[A],T[B]..)  whose indices spell set/alr/yes
    let hit = null;
    for (let k = o + 1; k < c && !hit; k++) {
      if (!is(k, "[")) continue;
      const p = tableIndex(k + 1); if (!p || !is(p.end, "]") || !is(p.end + 1, "(")) continue;
      const x = tableIndex(p.end + 2); if (!x || !is(x.end, ",")) continue;
      const y = tableIndex(x.end + 1); if (!y || !(is(y.end, ")") || is(y.end, ","))) continue;
      if ((p.val ^ x.val) === (T.set ^ T.alr) && (x.val ^ y.val) === (T.alr ^ T.yes)) hit = { key: p.val ^ T.set, direct: !p.xor && !x.xor && !y.xor };
    }
    if (!hit) continue;
    if (hit.direct) return { how: "table-direct", name, call: name + "(", setup: "" };
    const key = hit.key, last = name.slice(name.lastIndexOf(".") + 1);
    // call sites anywhere:  NAME(a,b,..)  x.NAME(a,b,..)  (0,x.NAME)(a,b,..)
    for (let k = 0; k < N; k++) {
      if (!isId(k) || !is(k, last)) continue;
      const p = is(k + 1, "(") ? k + 2 : is(k + 1, ")") && is(k + 2, "(") ? k + 3 : -1;
      if (p < 0 || !isNum(p)) continue;
      const x = +txt(p);
      if (is(p + 1, ",") && isNum(p + 2) && (is(p + 3, ",") || is(p + 3, ")"))) { const y = +txt(p + 2); if ((x ^ y) === key || x + y === key || x - y === key) return { how: "dispatcher", name, key, call: `${name}(${x}, ${y}, `, setup: "" }; }
      if (x === key && (is(p + 1, ",") || is(p + 1, ")"))) return { how: "dispatcher-1", name, key, call: `${name}(${x}, `, setup: "" };
    }
    const setups = globalSetups(o, c, key, 5, false);
    if (setups.length) return { how: "global-key", name, key, call: name + "(", setup: setups[0] };
  }
  return null;
  };

  // ---- loose candidates: any top-level function whose body mentions alr and yes, as strings or as name-table
  // indices under some key (T[v^N], T[v+N], T[v-N], either side); called plainly, with the leading numbers of any of
  // its call sites, with the key itself, or after setting the global its key is read from. No statement shapes.
  const loose = () => {
    const out = [], seen = new Set();
    const add = (how, name, call, setup = "") => { const id = setup + "|" + call; if (!seen.has(id) && out.length < 64) { seen.add(id); out.push({ how, name, call, setup }); } };
    const looseIndex = (k) => {   // T[ <num> | id op <num> | <num> op id ]  -> { num, op, left } (op "" = plain)
      for (const p of T.path) { if (!is(k, p)) return null; k++; }
      if (!is(k, "[")) return null; k++;
      if (isNum(k) && is(k + 1, "]")) return { num: +txt(k), op: "", left: false };
      for (const op of ["^", "+", "-"]) {
        if (isId(k) && is(k + 1, op) && isNum(k + 2) && is(k + 3, "]")) return { num: +txt(k + 2), op, left: true };
        if (isNum(k) && is(k + 1, op) && isId(k + 2) && is(k + 3, "]")) return { num: +txt(k), op, left: false };
      }
      return null;
    };
    const value = (x, v) => (x.op === "^" ? v ^ x.num : x.op === "+" ? v + x.num : x.left ? v - x.num : x.num - v);      // index for a given v
    const solve = (x, target) => (x.op === "^" ? target ^ x.num : x.op === "+" ? target - x.num : x.left ? target + x.num : x.num - target);
    for (const { name, par, b } of fns) {
      const body = bodyOf(par, b); if (!body) continue;
      const [o, c] = body, keys = [];   // null: no key needed
      let sa = false, sy = false; const ix = [];
      for (let k = o + 1; k < c; k++) {
        if (toks[k][0] === "s") { if (isStr(k, "alr")) sa = true; else if (isStr(k, "yes")) sy = true; }
        else if (T && is(k, T.path[0])) { const x = looseIndex(k); if (x) ix.push(x); }
      }
      if (sa && sy) keys.push(null);
      if (T) {
        if (!keys.length && ix.some((x) => !x.op && x.num === T.alr) && ix.some((x) => !x.op && x.num === T.yes)) keys.push(null);
        for (const x of ix) {
          if (!x.op) continue;
          const v = solve(x, T.alr);
          if (v >= 0 && !keys.includes(v) && [T.yes, T.set].every((want) => ix.some((y) => y.op === x.op && y.left === x.left && value(y, v) === want))) keys.push(v);
        }
      }
      if (!keys.length) continue;
      // leading numbers at call sites:  NAME(5,7,..)  x.NAME(5,..)  (0,NAME)(5,7,..)
      const last = name.slice(name.lastIndexOf(".") + 1), sites = [];
      for (let k = 0; k < N && sites.length < 12; k++) {
        if (!isId(k) || !is(k, last) || is(k - 1, "function")) continue;
        let p = is(k + 1, "(") ? k + 2 : is(k + 1, ")") && is(k + 2, "(") ? k + 3 : -1;
        if (p < 0) continue;
        const nums = [];
        while (nums.length < 3 && isNum(p) && (is(p + 1, ",") || is(p + 1, ")"))) { nums.push(txt(p)); if (is(p + 1, ")")) break; p += 2; }
        const t = nums.join(", ");
        if (nums.length && !sites.includes(t)) sites.push(t);
      }
      for (const key of keys) {
        if (key === null) add("loose", name, name + "(");
        for (const t of sites) add("loose-site", name, `${name}(${t}, `);
        if (key === null) continue;
        add("loose-key", name, `${name}(${key}, `);
        for (const setup of globalSetups(o, c, key, 8, true)) add("loose-global", name, name + "(", setup);
        add("loose", name, name + "(");
      }
    }
    return out;
  };

  const first = wantStrict ? strict() : null;
  if (!wantLoose) {
    if (first) return [first];
    throw new Error(T ? "entry not found: name table present but no usable set(alr,yes) function" : "entry not found: no literal alr/yes statement and no name table with set/alr/yes");
  }
  const list = first ? [first] : [];
  for (const c of loose()) if (!list.some((x) => x.call === c.call && x.setup === c.setup)) list.push(c);
  return list;
}

// value the global must have so that  <global> op u  (or  u op <global>) evaluates to key
function formula(member, op, u, key, memberLeft) {
  const v = op === "%" ? (u > key ? key : key + u) : op === "^" ? key ^ u : op === "+" ? key - u : op === "-" ? (memberLeft ? key + u : u - key) : op === "&" || op === "|" ? key : null;
  return v === null ? null : `${member} = ${v}`;
}

// Preamble (environment stubs) and solver tail are fixed text taken from the full solver's output; only the entry
// call (and an optional setup statement before it) differs between players.  solver-template.json is written by
// make-template.mjs.
let TPL = null;
export function solverText(call, setup = "") {
  TPL ||= JSON.parse(readFileSync(new URL("./solver-template.json", import.meta.url), "utf8"));
  return { preamble: TPL.preamble, tail: TPL.tail.split("const url = @@CALL@@").join((setup ? setup + ";\n" : "") + "const url = " + call) };
}
