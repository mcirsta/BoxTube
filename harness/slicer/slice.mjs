// Player slicer prototype: cuts YouTube's player JS down to the statements the signature / n solver can reach,
// WITHOUT building a syntax tree. One linear token scan splits the player's wrapper function into top-level
// statements; a name-based dependency walk from the entry function keeps what is reachable.
//
// It over-includes on purpose (any identifier that matches a top-level name counts as a reference, locals included),
// so the slice can be larger than necessary but should never miss a dependency that is referenced by name.
//
// API:  slicePlayer(playerSource, { entries: ["iQ"], tail: "<solver tail using the entries>", preamble })
//         -> { code, stats }
// Entry name and solver tail: entry.mjs (token level). slice-check.mjs still takes them from the full solver.
// Native port of all of this: harness/native/slicer.h (kept byte-identical, see native-check.mjs).

const KW = new Set("break case catch class const continue debugger default delete do else export extends finally for function if import in instanceof let new return super switch this throw try typeof var void while with yield await async of static get set null true false undefined NaN Infinity arguments".split(" "));
const RE_PREV_KW = new Set("return typeof instanceof in of new delete void throw case do else yield await".split(" "));

/** Tokens: [type, start, end] with type i(dentifier) n(umber) s(tring) t(emplate) r(egex) p(unctuation). */
export function tokenize(src, from = 0, to = src.length, untilClose = false) {
  const T = []; let open = 0;   // untilClose: stop at the first unmatched "}" (end of a template expression); T.end = its offset
  let i = from, prevSig = null;   // previous significant token text, for regex-vs-division
  const isIdStart = (c) => (c >= 65 && c <= 90) || (c >= 97 && c <= 122) || c === 36 || c === 95 || c > 127;
  const isId = (c) => isIdStart(c) || (c >= 48 && c <= 57);
  while (i < to) {
    const c = src.charCodeAt(i);
    if (c === 32 || c === 10 || c === 13 || c === 9) { i++; continue; }
    if (c === 47) {                                         // /
      const d = src.charCodeAt(i + 1);
      if (d === 47) { i = src.indexOf("\n", i); if (i < 0) i = to; continue; }
      if (d === 42) { i = src.indexOf("*/", i + 2) + 2; if (i < 2) i = to; continue; }
      const regexOk = prevSig === null || (prevSig.t === "p" && prevSig.v !== ")" && prevSig.v !== "]") || (prevSig.t === "i" && RE_PREV_KW.has(prevSig.v));
      if (regexOk) {
        let j = i + 1, cls = false;
        for (; j < to; j++) { const e = src.charCodeAt(j); if (e === 92) j++; else if (e === 91) cls = true; else if (e === 93) cls = false; else if (e === 47 && !cls) break; else if (e === 10) break; }
        j++; while (j < to && isId(src.charCodeAt(j))) j++;
        T.push(["r", i, j]); prevSig = { t: "r" }; i = j; continue;
      }
    }
    if (isIdStart(c)) { let j = i + 1; while (j < to && isId(src.charCodeAt(j))) j++; T.push(["i", i, j]); prevSig = { t: "i", v: src.slice(i, j) }; i = j; continue; }
    if ((c >= 48 && c <= 57) || (c === 46 && src.charCodeAt(i + 1) >= 48 && src.charCodeAt(i + 1) <= 57)) {
      let j = i + 1; while (j < to) { const e = src.charCodeAt(j); if (isId(e) || e === 46 || ((e === 43 || e === 45) && (src.charCodeAt(j - 1) | 32) === 101 && !/^0[xX]/.test(src.slice(i, i + 2)))) j++; else break; }
      T.push(["n", i, j]); prevSig = { t: "n" }; i = j; continue;
    }
    if (c === 34 || c === 39) { let j = i + 1; for (; j < to; j++) { const e = src.charCodeAt(j); if (e === 92) j++; else if (e === c) break; } T.push(["s", i, j + 1]); prevSig = { t: "s" }; i = j + 1; continue; }
    if (c === 96) {                                         // template literal; expressions inside are tokenized too
      let j = i + 1; const inner = [];
      for (; j < to; j++) {
        const e = src.charCodeAt(j);
        if (e === 92) j++;
        else if (e === 96) break;
        else if (e === 36 && src.charCodeAt(j + 1) === 123) {
          const sub = tokenize(src, j + 2, to, true);   // scans only up to the matching }
          for (const tk of sub) inner.push(tk);
          j = sub.end;
        }
      }
      T.push(["t", i, j + 1, inner]); prevSig = { t: "s" }; i = j + 1; continue;
    }
    // punctuation: only single characters matter here, except "=>" and "==" family which must not look like "="
    let len = 1;
    const two = src.substr(i, 2), three = src.substr(i, 3);
    if (three === "===" || three === "!==" || three === "..." || three === ">>>" || three === "**=" || three === "<<=" || three === ">>=" || three === "&&=" || three === "||=" || three === "??=") len = 3;
    else if (["==", "!=", "=>", "<=", ">=", "&&", "||", "??", "?.", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<", ">>", "**"].includes(two)) len = 2;
    if (untilClose && len === 1) { if (c === 123) open++; else if (c === 125 && open-- === 0) { T.end = i; return T; } }
    T.push(["p", i, i + len]); prevSig = { t: "p", v: src.substr(i, len) }; i += len;
  }
  T.end = to;
  return T;
}

/** Splits the body of the player's wrapper function into top-level statements. */
export function splitStatements(src) {
  // (function(g){ ... })(_yt_player)   or, TV players:   (function(){'use strict'; ... }).call(this)
  const open = /\(function\s*\(\s*g?\s*\)\s*\{(?:\s*['"]use strict['"];)?/.exec(src);
  if (!open) throw new Error("player wrapper function not found");
  const bodyStart = open.index + open[0].length;
  const toks = tokenize(src, bodyStart);
  const stmts = []; let depth = 0, first = 0, bodyEnd = -1;
  const txt = (k) => src.slice(toks[k][1], toks[k][2]);
  const BLOCKY = new Set(["function", "if", "for", "while", "try", "switch", "class", "do", "async"]);
  for (let k = 0; k < toks.length; k++) {
    const tk = toks[k];
    if (tk[0] !== "p") continue;
    const ch = src[tk[1]];
    if (ch === "(" || ch === "[" || ch === "{") depth++;
    else if (ch === ")" || ch === "]") depth--;
    else if (ch === "}") {
      if (depth === 0) { bodyEnd = tk[1]; if (first < k) stmts.push([first, k - 1]); break; }
      depth--;
      if (depth === 0 && toks[first][0] === "i" && BLOCKY.has(txt(first))) {
        const nx = toks[k + 1] && toks[k + 1][0] === "i" ? txt(k + 1) : "";
        if (nx === "else" || nx === "catch" || nx === "finally" || (nx === "while" && txt(first) === "do")) continue;
        if (toks[k + 1] && src[toks[k + 1][1]] === ";" ) continue;       // let the ";" close it
        if (toks[k + 1] && src[toks[k + 1][1]] === "(" && txt(first) === "function") continue;   // function(){...}(...) call
        stmts.push([first, k]); first = k + 1;
      }
    } else if (ch === ";" && tk[2] - tk[1] === 1 && depth === 0) {
      if (toks[k + 1] && toks[k + 1][0] === "i" && txt(k + 1) === "else") continue;   // if(x)a=1;else{...} is one statement
      if (first <= k) stmts.push([first, k]); first = k + 1;
    }
  }
  if (bodyEnd < 0) throw new Error("end of player wrapper function not found");
  return { toks, stmts, bodyStart, bodyEnd, head: src.slice(0, bodyStart), foot: src.slice(bodyEnd) };
}

/** Classifies one statement and lists the names it mentions. */
function analyse(src, toks, a, b) {
  const txt = (k) => src.slice(toks[k][1], toks[k][2]);
  const isP = (k, v) => k <= b && toks[k][0] === "p" && txt(k) === v;
  const isI = (k) => k <= b && toks[k][0] === "i";
  const st = { a, b, kind: "effect", def: null, owner: null, member: null, vars: null, ids: new Set(), gprops: new Set(), props: new Set(), bytes: toks[b][2] - toks[a][1] };
  // references
  const walk = (list, lo, hi) => {
    for (let k = lo; k <= hi; k++) {
      const tk = list[k];
      if (tk[0] === "s" || tk[0] === "t") {
        // any word inside a string may end up as a property name (the player keeps a "a{b{c".split("{") name table)
        for (const m of src.slice(tk[1] + 1, tk[2] - 1).matchAll(/[A-Za-z_$][\w$]*/g)) st.props.add(m[0]);
        if (tk[0] === "t" && tk[3] && tk[3].length) walk(tk[3], 0, tk[3].length - 1);
        continue;
      }
      if (tk[0] !== "i") continue;
      const v = src.slice(tk[1], tk[2]);
      const prev = k > lo ? list[k - 1] : null, afterDot = prev && prev[0] === "p" && (src.slice(prev[1], prev[2]) === "." || src.slice(prev[1], prev[2]) === "?.");
      if (afterDot) {
        st.props.add(v);
        const pp = k > lo + 1 ? list[k - 2] : null, ppp = k > lo + 2 ? list[k - 3] : null;
        if (pp && pp[0] === "i" && src.slice(pp[1], pp[2]) === "g" && !(ppp && ppp[0] === "p" && src.slice(ppp[1], ppp[2]) === ".")) st.gprops.add(v);
      } else if (!KW.has(v)) st.ids.add(v);
    }
  };
  walk(toks, a, b);
  // definition shape
  const t0 = txt(a);
  if (toks[a][0] === "i" && t0 === "var" || t0 === "let" || t0 === "const") {
    st.kind = "var"; st.vars = []; let depth = 0, expectName = true, hasInit = false;
    for (let k = a + 1; k <= b; k++) {
      const tk = toks[k], v = txt(k);
      if (tk[0] === "p") { if (v === "(" || v === "[" || v === "{") depth++; else if (v === ")" || v === "]" || v === "}") depth--; else if (v === "," && depth === 0) expectName = true; else if (v === "=" && depth === 0) hasInit = true; }
      else if (tk[0] === "i" && expectName && depth === 0) { st.vars.push(v); expectName = false; }
    }
    st.pureDecl = !hasInit; st.lex = t0 !== "var";   // let/const: cannot be re-declared by the var header, must stay in place
  } else if (toks[a][0] === "i" && t0 === "function" && isI(a + 1)) { st.kind = "def"; st.def = txt(a + 1); }
  else if (toks[a][0] === "i" && t0 === "class" && isI(a + 1)) { st.kind = "def"; st.def = txt(a + 1); st.lex = true; }
  else if (toks[a][0] === "i" && !KW.has(t0)) {
    // path: id(.id)*  followed by "="
    const path = [t0]; let k = a + 1;
    while (isP(k, ".") && isI(k + 1)) { path.push(txt(k + 1)); k += 2; }
    if (isP(k, "=")) {
      const sym = path[0] === "g" && path.length > 1 ? "g." + path[1] : path[0], rest = path[0] === "g" ? path.slice(2) : path.slice(1);
      if (!(path[0] === "g" && path.length === 1)) {
        if (rest.length === 0) { st.kind = "def"; st.def = sym; st.rhsFrom = k + 1; }
        else { st.kind = "member"; st.owner = sym; st.member = rest[rest.length - 1]; st.viaProto = rest[0] === "prototype"; }
      }
    } else if (isP(k, "[")) {
      // X[...]... = ...  : computed member of X (newer players write  g.Ca[da[0]][da[41]]=function...  for
      // g.Ca.prototype.set). The name is not known statically, so it is kept whenever X is.
      const sym = path[0] === "g" && path.length > 1 ? "g." + path[1] : path[0];
      if (!(path[0] === "g" && path.length === 1)) { st.kind = "member"; st.owner = sym; st.member = null; }
    } else if (isP(k, "(")) {
      // call statement F(A, ...): attributed to its first argument when that is a plain name
      const p0 = []; let j = k + 1; if (isI(j)) { p0.push(txt(j)); j++; while (isP(j, ".") && isI(j + 1)) { p0.push(txt(j + 1)); j += 2; } }
      if (p0.length && (isP(j, ",") || isP(j, ")"))) st.target = p0[0] === "g" && p0.length > 1 ? "g." + p0[1] : p0[0];
    }
  }
  return st;
}

/** If the statement is  <target> = function(...){...};  returns [start, end) of the function expression, else null. */
export function lazyRange(src, toks, a, b, minBytes = 80) {
  const txt = (k) => src.slice(toks[k][1], toks[k][2]);
  if (toks[a][0] === "i" && txt(a) === "function" && toks[a + 1][0] === "i" && txt(a + 2) === "(" && txt(b) === "}") {   // function NAME(..){..}
    if (toks[b][2] - toks[a][1] < minBytes) return null;
    const r = [toks[a][1], toks[b][2]]; r.decl = txt(a + 1); r.nameEnd = toks[a + 1][2]; return r;
  }
  if (txt(b) !== ";" || toks[a][0] !== "i" || ["var", "let", "const", "function", "if", "for", "while", "try", "switch", "class", "do", "return", "new", "throw"].includes(txt(a))) return null;
  let depth = 0, eq = -1;
  for (let k = a; k < b; k++) { if (toks[k][0] !== "p") continue; const v = txt(k); if (v === "(" || v === "[" || v === "{") depth++; else if (v === ")" || v === "]" || v === "}") depth--; else if (v === "=" && depth === 0) { eq = k; break; } }
  if (eq < 0 || eq + 2 >= b || toks[eq + 1][0] !== "i" || txt(eq + 1) !== "function" || txt(eq + 2) !== "(") return null;
  let d = 0, close = -1, k = eq + 2;
  for (; k < b; k++) { if (toks[k][0] !== "p") continue; const v = txt(k); if (v === "(") d++; else if (v === ")") { d--; if (!d) break; } }
  if (txt(k + 1) === "{") { d = 0; for (let j = k + 1; j < b; j++) { if (toks[j][0] !== "p") continue; const v = txt(j); if (v === "{") d++; else if (v === "}") { d--; if (!d) { close = j; break; } } } }
  return close === b - 1 && toks[close][2] - toks[eq + 1][1] >= minBytes ? [toks[eq + 1][1], toks[close][2]] : null;
}

/** Text stored for a lazy body. A declaration loses its name: as a named function expression the name would be a
 *  constant, and players contain functions that reassign their own name (self-replacing initialisers). */
export const lazyText = (src, r) => (r.decl ? "function" + src.slice(r.nameEnd, r[1]) : src.slice(r[0], r[1]));

/** Wrapper-local runtime of the lazy player: __M(i) makes a stub, __L compiles body i on first call (direct eval, so
 *  the body sees the wrapper's names). offs = [start,end,...] into store; i < 0 means the body was trimmed away. */
export function lazyRuntime(offs, store) {
  return "var __B=[],__N=0,__Z=0,__T=0,__U=[],__O=[" + offs.join(",") + "],__S=" + JSON.stringify(store) + ";\n" +
    "var __L=function(i,t,a){var f=__B[i];if(!f){if(i<0||__O[2*i]<0){__T++;throw new Error('lazy player: a function that was trimmed away got called')}var s=__O[2*i],e=__O[2*i+1];f=__B[i]=eval('('+__S.slice(s,e)+')');__N++;__Z+=e-s;__U.push(i)}return f.apply(t,a)};\n" +
    "var __M=function(i){return function(){return __L(i,this,arguments)}};\n" +
    "_result.lazy=function(){return{compiled:__N,compiledBytes:__Z,bodies:__O.length/2,used:__U.slice(),trimmedCalls:__T}};\n";
}

/** lazy: { only: Set of lazy-body indices (numbered in statement order, as lazifyPlayer does) that are known to run,
 *          minBytes }  -> bodies outside the set count as empty for reachability and are emitted as dead stubs. */
export function slicePlayer(src, { entries, tail, preamble = "", keepEffects = "attributed", memberSlice = true, lazy = null, log = null }) {
  const { toks, stmts, bodyStart, bodyEnd, head, foot } = splitStatements(src);
  const gShape = /\(\s*g\s*\)\s*\{$/.test(head);
  const S = stmts.map(([a, b]) => analyse(src, toks, a, b));
  if (lazy) { let n = 0; for (const st of S) { const r = lazyRange(src, toks, st.a, st.b, lazy.minBytes || 80); if (!r) continue; st.lz = r; if (!lazy.only.has(n++)) { st.lzUnused = true; st.ids = new Set(); st.gprops = new Set(); st.props = new Set(); } } }
  const txt = (k) => src.slice(toks[k][1], toks[k][2]);
  // Symbols defined at top level. A symbol assigned many times with ".prototype" on the right is a class alias
  // (Closure emits  g.k=Foo.prototype; g.k.method=...; ...): its member statements belong to the aliased class.
  const defs = new Map();                    // symbol -> [statement index]
  const addDef = (sym, i) => { let l = defs.get(sym); if (!l) defs.set(sym, (l = [])); l.push(i); };
  const declared = new Set(), lexical = new Set();   // lexical: declared by let / const / class
  S.forEach((st, i) => { if (st.kind === "var") st.vars.forEach((v) => { declared.add(v); if (st.lex) lexical.add(v); if (!st.pureDecl || st.lex) addDef(v, i); }); else if (st.kind === "def") { addDef(st.def, i); if (!st.def.startsWith("g.")) { declared.add(st.def); if (st.lex) lexical.add(st.def); } } });
  const aliasSyms = new Set();
  for (const [sym, l] of defs) if (l.length > 3) { const protoRhs = l.filter((i) => { const st = S[i]; return st.rhsFrom && toks[st.b - 1] && txt(st.b - 1) === "prototype"; }).length; if (protoRhs > l.length / 2) aliasSyms.add(sym); }
  // Resolve alias blocks: after  ALIAS = X.prototype , statements  ALIAS.m = ...  are members of X.
  const members = new Map();                 // owner symbol -> [{i, name}]
  const addMember = (owner, i, name) => { let l = members.get(owner); if (!l) members.set(owner, (l = [])); l.push({ i, name }); };
  const cur = new Map();
  S.forEach((st, i) => {
    if (st.kind === "def" && aliasSyms.has(st.def)) {
      // owner = the path before ".prototype"
      let k = st.b - 3; const path = [];           // tokens: ... owner . prototype ;
      while (k >= st.rhsFrom && toks[k][0] === "i") { path.unshift(txt(k)); if (k - 1 >= st.rhsFrom && txt(k - 1) === ".") k -= 2; else break; }
      const owner = path[0] === "g" && path.length > 1 ? "g." + path[1] : path[0];
      cur.set(st.def, owner || null); st.kind = "aliasset"; st.owner = owner || null; if (owner) addMember(owner, i, null);
    } else if (st.kind === "member" && aliasSyms.has(st.owner)) { const owner = cur.get(st.owner); st.aliasOf = st.owner; st.owner = owner; st.viaProto = true; if (owner) addMember(owner, i, st.member); else st.kind = "effect"; }
    else if (st.kind === "member") addMember(st.owner, i, st.member);
    else if (st.kind === "effect" && st.target) addMember(st.target, i, null);
  });
  for (const sym of aliasSyms) defs.delete(sym);
  // Reachability.
  const keep = new Uint8Array(S.length), needSym = new Set(), needProp = new Set(), queue = [];
  const deferred = new Map();                // property name -> [statement index] (members waiting for a mention)
  const want = (sym) => { if (!needSym.has(sym)) { needSym.add(sym); queue.push(sym); } };
  const take = (i) => {
    if (keep[i]) return; keep[i] = 1; const st = S[i];
    for (const v of st.ids) if (declared.has(v) || defs.has(v) || members.has(v)) want(v);
    for (const v of st.gprops) want("g." + v);
    if (st.aliasOf) needSym.add(st.aliasOf);
    for (const p of st.props) if (!needProp.has(p)) { needProp.add(p); const l = deferred.get(p); if (l) { deferred.delete(p); l.forEach(take); } }
  };
  const entrySet = new Set(entries);
  for (const e of entries) want(e);
  for (const m of tail.matchAll(/[A-Za-z_$][\w$]*/g)) { needProp.add(m[0]); if (declared.has(m[0]) || defs.has(m[0])) want(m[0]); }
  S.forEach((st, i) => { if (st.kind === "effect" && !st.target && keepEffects === "all") take(i); });
  while (queue.length) {
    const sym = queue.pop();
    for (const i of defs.get(sym) || []) take(i);
    for (const { i, name } of members.get(sym) || []) {
      // prototype methods are kept only once their name is mentioned somewhere in kept code (entry classes: all)
      if (memberSlice && name && S[i].viaProto && !entrySet.has(sym) && !needProp.has(name)) { let l = deferred.get(name); if (!l) deferred.set(name, (l = [])); l.push(i); }
      else take(i);
    }
  }
  // Emit: declarations for every plain name that is needed, then the kept statements in original order.
  const names = [...needSym].filter((s) => !s.startsWith("g.") && declared.has(s) && !lexical.has(s));
  let out = preamble + (gShape ? "var _yt_player={};(function(g){var window=this;\n" : head + "\n") + (names.length ? "var " + names.join(",") + ";\n" : "");
  let keptBytes = 0, keptCount = 0, body = "", hoist = "", store = ""; const offs = [];
  S.forEach((st, i) => {
    if (!keep[i] || (st.kind === "var" && st.pureDecl && !st.lex)) return;
    let s;
    if (st.lz) {   // lazy mode: function bodies become stubs; bodies that never ran are not stored at all
      let k = -1;
      if (!st.lzUnused) { const t = lazyText(src, st.lz); k = offs.length / 2; offs.push(store.length, store.length + t.length); store += t; }
      s = (st.lz.decl ? "var " + st.lz.decl + "=" : src.slice(toks[st.a][1], st.lz[0])) + "__M(" + k + ");";
      if (st.lz.decl) { hoist += s + "\n"; keptBytes += s.length; keptCount++; return; }   // declarations are hoisted in the original
    } else { s = src.slice(toks[st.a][1], toks[st.b][2]); if (!s.endsWith(";")) s += ";"; }
    body += s + "\n"; keptBytes += s.length; keptCount++;
  });
  out += (lazy ? lazyRuntime(offs, store) : "") + hoist + body + tail + "\n" + (gShape ? "})(_yt_player);\n" : foot);
  const stats = { playerBytes: src.length, statements: S.length, keptStatements: keptCount, keptBytes, sliceBytes: out.length, symbols: needSym.size, aliasSyms: [...aliasSyms], deferredMembers: [...deferred.values()].reduce((n, l) => n + l.length, 0),
    kinds: S.reduce((m, st) => { m[st.kind] = (m[st.kind] || 0) + 1; return m; }, {}), unattributedEffects: S.filter((st) => st.kind === "effect" && !st.target).length };
  if (log) log({ S, keep, defs, members, needSym, toks });
  return { code: out, stats };
}
