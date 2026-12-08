// Native port of harness/slicer/{slice,lazy,entry}.mjs: cuts YouTube's player JS down to what the signature / n
// solver runs, without a syntax tree. See report/notes-player-slicing.md.
//
//   Slicer s; s.scan(playerSource, err)          token scan, statement split, entry detection
//   s.lazy()                                      whole player with every function body behind a stub
//   s.slim(used)                                  only what the recorded run (list of body indices) reaches
//
// Output is byte-identical to the JavaScript prototype (checked by harness/slicer/native-check.mjs), so the
// prototype stays the readable reference for the algorithm.
#pragma once
#include <cstdint>
#include <cstdio>
#include <functional>
#include <cstring>
#include <string>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "solver_template.inc"   // SOLVER_PREAMBLE, SOLVER_TAIL (written by harness/slicer/make-template.mjs)

class Slicer {
 public:
  std::string entryCall, entryName, entryHow, entrySetup;
  struct Cand { std::string how, name, call, setup; };
  std::vector<Cand> candidates;   // most trusted first; the host tries them in the engine (yt_entry_check) and calls useCandidate()
  size_t tokenCount = 0, statementCount = 0, lazyBodies = 0;

  bool scan(const std::string& source, std::string& err, bool useStrict = true) {
    src = &source;
    try {
      split();
      findEntries(useStrict);
      useCandidate(0);
      lz.assign(stmts.size(), LazyRange());
      lazyIndex.assign(stmts.size(), -1);
      for (size_t i = 0; i < stmts.size(); i++) if (lazyRange(stmts[i].a, stmts[i].b, 80, lz[i])) lazyIndex[i] = (int)lazyBodies++;
      tokenCount = toks.size(); statementCount = stmts.size();
    } catch (const std::string& e) { err = e; return false; }
    return true;
  }

  // lazy.mjs lazifyPlayer(src, {tail, preamble, minBytes: 80})
  std::string lazy() const {
    const std::string& s = *src;
    std::string out, hoist, store; std::vector<long long> offs; size_t u16 = 0;
    for (size_t i = 0; i < stmts.size(); i++) {
      uint32_t a = toks[stmts[i].a].s, e = toks[stmts[i].b].e;
      if (lazyIndex[i] < 0) { out.append(s, a, e - a); char last = s[e - 1]; if (last != ';' && last != '}') out += ';'; out += '\n'; continue; }
      const LazyRange& r = lz[i]; std::string t = lazyText(r);
      size_t n = utf16len(t); offs.push_back((long long)u16); offs.push_back((long long)(u16 + n)); u16 += n; store += t;
      std::string stub = "__M(" + std::to_string(lazyIndex[i]) + ");\n";
      if (r.decl) hoist += "var " + s.substr(r.nameS, r.nameE - r.nameS) + "=" + stub; else { out.append(s, a, r.s - a); out += stub; }
    }
    return std::string(SOLVER_PREAMBLE) + s.substr(0, bodyStart) + "\n" + runtime(offs, store) + "_result.probe=function(c){return eval(c)};\n" + hoist + out + tail + "\n" + s.substr(bodyEnd);
  }

  // slice.mjs slicePlayer(src, {entries: [entryName], tail, preamble, lazy: {only: used, minBytes: 80}})
  std::string slim(const std::vector<int>& used) {
    const std::string& s = *src;
    std::vector<char> ran(lazyBodies, 0); for (int u : used) if (u >= 0 && (size_t)u < lazyBodies) ran[u] = 1;
    std::vector<St> S(stmts.size());
    for (size_t i = 0; i < stmts.size(); i++) { analyse(stmts[i].a, stmts[i].b, (int)i, S[i]); if (lazyIndex[i] >= 0 && !ran[lazyIndex[i]]) { S[i].unused = true; S[i].ids.clear(); S[i].gprops.clear(); S[i].props.clear(); } }
    // top-level symbols; class alias blocks (g.k=X.prototype; g.k.m=...; ...)
    std::unordered_map<int, std::vector<int>> defs, members_i; std::unordered_map<int, std::vector<int>> members_n;
    std::unordered_set<int> declared, lexical, aliasSyms; std::vector<int> defOrder;
    auto addDef = [&](int sym, int i) { auto& l = defs[sym]; if (l.empty()) defOrder.push_back(sym); l.push_back(i); };
    for (size_t i = 0; i < S.size(); i++) {
      St& st = S[i];
      if (st.kind == K_VAR) for (int v : st.vars) { declared.insert(v); if (st.lex) lexical.insert(v); if (!st.pureDecl || st.lex) addDef(v, (int)i); }
      else if (st.kind == K_DEF) { addDef(st.def, (int)i); if (!isG(st.def)) { declared.insert(st.def); if (st.lex) lexical.insert(st.def); } }
    }
    for (int sym : defOrder) { auto& l = defs[sym]; if (l.size() > 3) { size_t n = 0; for (int i : l) { const St& st = S[i]; if (st.rhsFrom >= 0 && st.b >= 1 && tokIs(st.b - 1, "prototype")) n++; } if (2 * n > l.size()) aliasSyms.insert(sym); } }
    auto addMember = [&](int owner, int i, int name) { members_i[owner].push_back(i); members_n[owner].push_back(name); };
    std::unordered_map<int, int> cur;
    for (size_t i = 0; i < S.size(); i++) {
      St& st = S[i];
      if (st.kind == K_DEF && aliasSyms.count(st.def)) {
        int k = st.b - 3; std::vector<std::string> path;
        while (k >= st.rhsFrom && toks[k].type == 'i') { path.insert(path.begin(), txt(k)); if (k - 1 >= st.rhsFrom && tokIs(k - 1, ".")) k -= 2; else break; }
        int owner = path.empty() ? -1 : (path[0] == "g" && path.size() > 1 ? intern("g." + path[1]) : intern(path[0]));
        cur[st.def] = owner; st.kind = K_ALIASSET; st.owner = owner; if (owner >= 0) addMember(owner, (int)i, -1);
      } else if (st.kind == K_MEMBER && aliasSyms.count(st.owner)) {
        auto it = cur.find(st.owner); int owner = it == cur.end() ? -1 : it->second;
        st.aliasOf = st.owner; st.owner = owner; st.viaProto = true; if (owner >= 0) addMember(owner, (int)i, st.member); else st.kind = K_EFFECT;
      } else if (st.kind == K_MEMBER) addMember(st.owner, (int)i, st.member);
      else if (st.kind == K_EFFECT && st.target >= 0) addMember(st.target, (int)i, -1);
    }
    for (int sym : aliasSyms) defs.erase(sym);
    // reachability
    std::vector<char> keep(S.size(), 0); std::unordered_set<int> needSymSet, needProp; std::vector<int> needSym, queue;
    std::unordered_map<int, std::vector<int>> deferred;
    auto want = [&](int sym) { if (needSymSet.insert(sym).second) { needSym.push_back(sym); queue.push_back(sym); } };
    std::function<void(int)> take = [&](int i) {
      if (keep[i]) return; keep[i] = 1; const St& st = S[i];
      for (int v : st.ids) if (declared.count(v) || defs.count(v) || members_i.count(v)) want(v);
      for (int v : st.gprops) want(gsym(v));
      if (st.aliasOf >= 0 && needSymSet.insert(st.aliasOf).second) needSym.push_back(st.aliasOf);
      for (int p : st.props) if (needProp.insert(p).second) { auto it = deferred.find(p); if (it != deferred.end()) { std::vector<int> l = std::move(it->second); deferred.erase(it); for (int j : l) take(j); } }
    };
    int entry = intern(entryName);
    want(entry);
    forWords(tail, 0, tail.size(), [&](const char* w, size_t n) { int id = intern(std::string(w, n)); needProp.insert(id); if (declared.count(id) || defs.count(id)) want(id); });
    while (!queue.empty()) {
      int sym = queue.back(); queue.pop_back();
      auto d = defs.find(sym); if (d != defs.end()) { std::vector<int> l = d->second; for (int i : l) take(i); }
      auto m = members_i.find(sym);
      if (m != members_i.end()) {
        std::vector<int> li = m->second, ln = members_n[sym];
        for (size_t k = 0; k < li.size(); k++) {
          int i = li[k], name = ln[k];
          if (name >= 0 && S[i].viaProto && sym != entry && !needProp.count(name)) deferred[name].push_back(i);
          else take(i);
        }
      }
    }
    // emit
    std::string names;
    for (int sym : needSym) if (!isG(sym) && declared.count(sym) && !lexical.count(sym)) { names += names.empty() ? "var " : ","; names += strs[sym]; }
    if (!names.empty()) names += ";\n";
    std::string body, hoist, store; std::vector<long long> offs; size_t u16 = 0; int nstore = 0;
    for (size_t i = 0; i < S.size(); i++) {
      const St& st = S[i];
      if (!keep[i] || (st.kind == K_VAR && st.pureDecl && !st.lex)) continue;
      uint32_t a = toks[st.a].s, e = toks[st.b].e;
      if (lazyIndex[i] >= 0) {
        const LazyRange& r = lz[i]; int k = -1;
        if (!st.unused) { std::string t = lazyText(r); size_t n = utf16len(t); k = nstore++; offs.push_back((long long)u16); offs.push_back((long long)(u16 + n)); u16 += n; store += t; }
        std::string stub = "__M(" + std::to_string(k) + ");\n";
        if (r.decl) hoist += "var " + s.substr(r.nameS, r.nameE - r.nameS) + "=" + stub; else { body.append(s, a, r.s - a); body += stub; }
      } else { body.append(s, a, e - a); if (s[e - 1] != ';') body += ';'; body += '\n'; }
    }
    return std::string(SOLVER_PREAMBLE) + (gShape ? std::string("var _yt_player={};(function(g){var window=this;\n") : s.substr(0, bodyStart) + "\n") + names +
           runtime(offs, store) + hoist + body + tail + "\n" + (gShape ? std::string("})(_yt_player);\n") : s.substr(bodyEnd));
  }

 private:
  struct Tok { uint32_t s, e; uint32_t tpl : 24; uint32_t type : 8; };   // 12 bytes; tpl: for a template, 1 + index into `tpls` (its ${...} tokens in `pool`)
  struct Range { uint32_t a, b; };
  struct Stmt { int a, b; };
  struct LazyRange { uint32_t s = 0, e = 0, nameS = 0, nameE = 0; bool decl = false; };
  enum Kind { K_EFFECT, K_VAR, K_DEF, K_MEMBER, K_ALIASSET };
  struct St { int a = 0, b = 0; Kind kind = K_EFFECT; int def = -1, owner = -1, member = -1, target = -1, rhsFrom = -1, aliasOf = -1; bool viaProto = false, pureDecl = false, unused = false, lex = false; std::vector<int> vars, ids, gprops, props; };

  const std::string* src = nullptr;
  std::vector<Tok> toks, pool; std::vector<Range> tpls;
  std::vector<Stmt> stmts;
  std::vector<LazyRange> lz; std::vector<int> lazyIndex;
  size_t bodyStart = 0, bodyEnd = 0; bool gShape = false;
  std::string tail;
  std::unordered_map<std::string, int> ids; std::vector<std::string> strs; std::vector<int> gsyms; std::vector<char> kw;
  std::vector<int> stampI, stampG, stampP;

  // ---- small helpers ----
  static bool idStart(unsigned c) { return (c >= 65 && c <= 90) || (c >= 97 && c <= 122) || c == 36 || c == 95 || c > 127; }
  static bool idChar(unsigned c) { return idStart(c) || (c >= 48 && c <= 57); }
  static bool wordChar(unsigned c) { return (c >= 65 && c <= 90) || (c >= 97 && c <= 122) || c == 36 || c == 95 || (c >= 48 && c <= 57); }   // [\w$]
  static bool ws(unsigned c) { return c == 32 || c == 9 || c == 10 || c == 13 || c == 11 || c == 12; }
  unsigned at(size_t i) const { return i < src->size() ? (unsigned char)(*src)[i] : 0; }
  std::string txt(int k) const { return src->substr(toks[k].s, toks[k].e - toks[k].s); }
  bool tokIs(int k, const char* v) const { if (k < 0 || (size_t)k >= toks.size()) return false; size_t n = strlen(v); return toks[k].e - toks[k].s == n && src->compare(toks[k].s, n, v) == 0; }
  bool tIs(const Tok& t, const char* v) const { size_t n = strlen(v); return t.e - t.s == n && src->compare(t.s, n, v) == 0; }
  int intern(const std::string& s) { auto it = ids.find(s); if (it != ids.end()) return it->second; int id = (int)strs.size(); ids.emplace(s, id); strs.push_back(s); gsyms.push_back(-1); kw.push_back(inList(s, KW()) ? 1 : 0); return id; }
  int gsym(int v) { if (gsyms[v] < 0) { int g = intern("g." + strs[v]); gsyms[v] = g; } return gsyms[v]; }
  bool isG(int sym) const { const std::string& s = strs[sym]; return s.size() > 1 && s[0] == 'g' && s[1] == '.'; }
  static size_t utf16len(const std::string& t) { size_t n = 0; for (unsigned char c : t) { if ((c & 0xC0) != 0x80) n++; if (c >= 0xF0) n++; } return n; }
  template <class F> static void forWords(const std::string& s, size_t lo, size_t hi, F f) {   // /[A-Za-z_$][\w$]*/g
    size_t i = lo;
    while (i < hi) { unsigned c = (unsigned char)s[i]; if ((c >= 65 && c <= 90) || (c >= 97 && c <= 122) || c == 95 || c == 36) { size_t j = i + 1; while (j < hi && wordChar((unsigned char)s[j])) j++; f(s.data() + i, j - i); i = j; } else i++; }
  }
  static bool inList(const std::string& v, const char* list) {   // list: space separated, with a leading and trailing space
    std::string k = " " + v + " "; return strstr(list, k.c_str()) != nullptr;
  }
  static const char* KW() { return " break case catch class const continue debugger default delete do else export extends finally for function if import in instanceof let new return super switch this throw try typeof var void while with yield await async of static get set null true false undefined NaN Infinity arguments "; }
  static const char* RE_PREV_KW() { return " return typeof instanceof in of new delete void throw case do else yield await "; }

  // ---- tokenizer (slice.mjs tokenize) ----
  size_t tokenize(size_t from, size_t to, bool untilClose, std::vector<Tok>& T) {
    const std::string& s = *src; size_t i = from; int open = 0;
    char pt = 0; std::string pv;   // previous significant token: type and (for i/p) text
    while (i < to) {
      unsigned c = (unsigned char)s[i];
      if (c == 32 || c == 10 || c == 13 || c == 9) { i++; continue; }
      if (c == 47) {
        unsigned d = at(i + 1);
        if (d == 47) { size_t n = s.find('\n', i); i = n == std::string::npos ? to : n; continue; }
        if (d == 42) { size_t n = s.find("*/", i + 2); i = n == std::string::npos ? to : n + 2; continue; }
        bool regexOk = pt == 0 || (pt == 'p' && pv != ")" && pv != "]") || (pt == 'i' && inList(pv, RE_PREV_KW()));
        if (regexOk) {
          size_t j = i + 1; bool cls = false;
          for (; j < to; j++) { unsigned e = (unsigned char)s[j]; if (e == 92) j++; else if (e == 91) cls = true; else if (e == 93) cls = false; else if (e == 47 && !cls) break; else if (e == 10) break; }
          j++; while (j < to && idChar((unsigned char)s[j])) j++;
          T.push_back({(uint32_t)i, (uint32_t)j, 0, 'r'}); pt = 'r'; i = j; continue;
        }
      }
      if (idStart(c)) { size_t j = i + 1; while (j < to && idChar((unsigned char)s[j])) j++; T.push_back({(uint32_t)i, (uint32_t)j, 0, 'i'}); pt = 'i'; pv.assign(s, i, j - i); i = j; continue; }
      if ((c >= 48 && c <= 57) || (c == 46 && at(i + 1) >= 48 && at(i + 1) <= 57)) {
        bool hex = c == 48 && (at(i + 1) == 'x' || at(i + 1) == 'X');
        size_t j = i + 1;
        while (j < to) { unsigned e = (unsigned char)s[j]; if (idChar(e) || e == 46 || ((e == 43 || e == 45) && (((unsigned char)s[j - 1]) | 32) == 101 && !hex)) j++; else break; }
        T.push_back({(uint32_t)i, (uint32_t)j, 0, 'n'}); pt = 'n'; i = j; continue;
      }
      if (c == 34 || c == 39) { size_t j = i + 1; for (; j < to; j++) { unsigned e = (unsigned char)s[j]; if (e == 92) j++; else if (e == c) break; } T.push_back({(uint32_t)i, (uint32_t)(j + 1), 0, 's'}); pt = 's'; i = j + 1; continue; }
      if (c == 96) {
        size_t j = i + 1; std::vector<Tok> inner;
        for (; j < to; j++) {
          unsigned e = (unsigned char)s[j];
          if (e == 92) j++;
          else if (e == 96) break;
          else if (e == 36 && at(j + 1) == 123) j = tokenize(j + 2, to, true, inner);
        }
        uint32_t ref = 0;
        if (!inner.empty()) { uint32_t in0 = (uint32_t)pool.size(); pool.insert(pool.end(), inner.begin(), inner.end()); tpls.push_back({in0, (uint32_t)pool.size()}); ref = (uint32_t)tpls.size(); }
        T.push_back({(uint32_t)i, (uint32_t)(j + 1), ref, 't'}); pt = 's'; i = j + 1; continue;
      }
      size_t len = 1;
      if (isThree(s.data() + i, s.size() - i)) len = 3; else if (isTwo(s.data() + i, s.size() - i)) len = 2;
      if (untilClose && len == 1) { if (c == 123) open++; else if (c == 125 && open-- == 0) return i; }
      T.push_back({(uint32_t)i, (uint32_t)(i + len), 0, 'p'}); pt = 'p'; pv.assign(s, i, len); i += len;
    }
    return to;
  }
  static bool isThree(const char* p, size_t left) {
    if (left < 3) return false;
    static const char* L[] = {"===", "!==", "...", ">>>", "**=", "<<=", ">>=", "&&=", "||=", "?" "?="};
    for (const char* x : L) if (!memcmp(p, x, 3)) return true;
    return false;
  }
  static bool isTwo(const char* p, size_t left) {
    if (left < 2) return false;
    static const char* L[] = {"==", "!=", "=>", "<=", ">=", "&&", "||", "??", "?.", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<", ">>", "**"};
    for (const char* x : L) if (!memcmp(p, x, 2)) return true;
    return false;
  }

  // ---- statement split (slice.mjs splitStatements) ----
  void split() {
    const std::string& s = *src;
    // /\(function\s*\(\s*g?\s*\)\s*\{(?:\s*['"]use strict['"];)?/
    size_t open = std::string::npos, len = 0; bool hasG = false, directive = false;
    for (size_t p = s.find("(function"); p != std::string::npos; p = s.find("(function", p + 1)) {
      size_t q = p + 9; while (ws(at(q))) q++;
      if (at(q) != '(') continue; q++; while (ws(at(q))) q++;
      bool g = false; if (at(q) == 'g') { g = true; q++; } while (ws(at(q))) q++;
      if (at(q) != ')') continue; q++; while (ws(at(q))) q++;
      if (at(q) != '{') continue; q++;
      size_t r = q; while (ws(at(r))) r++;
      bool dir = false;
      if ((at(r) == '\'' || at(r) == '"') && s.compare(r + 1, 10, "use strict") == 0 && (at(r + 11) == '\'' || at(r + 11) == '"') && at(r + 12) == ';') { dir = true; q = r + 13; }
      open = p; len = q - p; hasG = g; directive = dir; break;
    }
    if (open == std::string::npos) throw std::string("player wrapper function not found");
    bodyStart = open + len; gShape = hasG && !directive;
    toks.reserve(s.size() / 2 + 1024);
    tokenize(bodyStart, s.size(), false, toks);
    int depth = 0, first = 0; bool found = false;
    static const char* BLOCKY = " function if for while try switch class do async ";
    for (int k = 0; k < (int)toks.size(); k++) {
      const Tok& tk = toks[k];
      if (tk.type != 'p') continue;
      char ch = s[tk.s];
      if (ch == '(' || ch == '[' || ch == '{') depth++;
      else if (ch == ')' || ch == ']') depth--;
      else if (ch == '}') {
        if (depth == 0) { bodyEnd = tk.s; found = true; if (first < k) stmts.push_back({first, k - 1}); break; }
        depth--;
        if (depth == 0 && toks[first].type == 'i' && inList(txt(first), BLOCKY)) {
          bool hasNext = k + 1 < (int)toks.size();
          std::string nx = hasNext && toks[k + 1].type == 'i' ? txt(k + 1) : "";
          if (nx == "else" || nx == "catch" || nx == "finally" || (nx == "while" && tokIs(first, "do"))) continue;
          if (hasNext && s[toks[k + 1].s] == ';') continue;
          if (hasNext && s[toks[k + 1].s] == '(' && tokIs(first, "function")) continue;
          stmts.push_back({first, k}); first = k + 1;
        }
      } else if (ch == ';' && tk.e - tk.s == 1 && depth == 0) {
        if (k + 1 < (int)toks.size() && toks[k + 1].type == 'i' && tokIs(k + 1, "else")) continue;
        if (first <= k) stmts.push_back({first, k});
        first = k + 1;
      }
    }
    if (!found) throw std::string("end of player wrapper function not found");
    toks.shrink_to_fit();
  }

  // ---- lazy bodies (slice.mjs lazyRange / lazyText / lazyRuntime) ----
  bool lazyRange(int a, int b, uint32_t minBytes, LazyRange& r) const {
    if (toks[a].type == 'i' && tokIs(a, "function") && a + 2 <= b && toks[a + 1].type == 'i' && tokIs(a + 2, "(") && tokIs(b, "}")) {
      if (toks[b].e - toks[a].s < minBytes) return false;
      r.s = toks[a].s; r.e = toks[b].e; r.decl = true; r.nameS = toks[a + 1].s; r.nameE = toks[a + 1].e; return true;
    }
    if (!tokIs(b, ";") || toks[a].type != 'i' || inList(txt(a), " var let const function if for while try switch class do return new throw ")) return false;
    int depth = 0, eq = -1;
    for (int k = a; k < b; k++) { if (toks[k].type != 'p') continue; if (tokIs(k, "(") || tokIs(k, "[") || tokIs(k, "{")) depth++; else if (tokIs(k, ")") || tokIs(k, "]") || tokIs(k, "}")) depth--; else if (depth == 0 && tokIs(k, "=")) { eq = k; break; } }
    if (eq < 0 || eq + 2 >= b || toks[eq + 1].type != 'i' || !tokIs(eq + 1, "function") || !tokIs(eq + 2, "(")) return false;
    int d = 0, close = -1, k = eq + 2;
    for (; k < b; k++) { if (toks[k].type != 'p') continue; if (tokIs(k, "(")) d++; else if (tokIs(k, ")")) { d--; if (!d) break; } }
    if (tokIs(k + 1, "{")) { d = 0; for (int j = k + 1; j < b; j++) { if (toks[j].type != 'p') continue; if (tokIs(j, "{")) d++; else if (tokIs(j, "}")) { d--; if (!d) { close = j; break; } } } }
    if (close != b - 1 || toks[close].e - toks[eq + 1].s < minBytes) return false;
    r.s = toks[eq + 1].s; r.e = toks[close].e; r.decl = false; return true;
  }
  std::string lazyText(const LazyRange& r) const { return r.decl ? "function" + src->substr(r.nameE, r.e - r.nameE) : src->substr(r.s, r.e - r.s); }
  static std::string jsonString(const std::string& t) {   // JSON.stringify of a string (input is UTF-8, kept as is)
    std::string o; o.reserve(t.size() + t.size() / 16 + 2); o += '"';
    for (unsigned char c : t) {
      switch (c) {
        case '"': o += "\\\""; break; case '\\': o += "\\\\"; break; case '\n': o += "\\n"; break; case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break; case '\b': o += "\\b"; break; case '\f': o += "\\f"; break;
        default: if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; } else o += (char)c;
      }
    }
    return o + '"';
  }
  static std::string runtime(const std::vector<long long>& offs, const std::string& store) {
    std::string o = "var __B=[],__N=0,__Z=0,__T=0,__U=[],__O=[";
    for (size_t i = 0; i < offs.size(); i++) { if (i) o += ','; o += std::to_string(offs[i]); }
    o += "],__S=" + jsonString(store) + ";\n";
    o += "var __L=function(i,t,a){var f=__B[i];if(!f){if(i<0||__O[2*i]<0){__T++;throw new Error('lazy player: a function that was trimmed away got called')}var s=__O[2*i],e=__O[2*i+1];f=__B[i]=eval('('+__S.slice(s,e)+')');__N++;__Z+=e-s;__U.push(i)}return f.apply(t,a)};\n";
    o += "var __M=function(i){return function(){return __L(i,this,arguments)}};\n";
    o += "_result.lazy=function(){return{compiled:__N,compiledBytes:__Z,bodies:__O.length/2,used:__U.slice(),trimmedCalls:__T}};\n";
    return o;
  }

  // ---- statement analysis (slice.mjs analyse) ----
  void addOnce(std::vector<int>& list, std::vector<int>& stamp, int id, int stmt) { if ((size_t)id >= stamp.size()) stamp.resize(strs.size() + 1024, -1); if (stamp[id] != stmt) { stamp[id] = stmt; list.push_back(id); } }
  void walk(const std::vector<Tok>& list, int lo, int hi, int si, St& st) {
    const std::string& s = *src;
    for (int k = lo; k <= hi; k++) {
      const Tok tk = list[k];
      if (tk.type == 's' || tk.type == 't') {
        if (tk.e - tk.s >= 2) forWords(s, tk.s + 1, tk.e - 1, [&](const char* w, size_t n) { addOnce(st.props, stampP, intern(std::string(w, n)), si); });
        if (tk.type == 't' && tk.tpl) { Range r = tpls[tk.tpl - 1]; walk(pool, (int)r.a, (int)r.b - 1, si, st); }
        continue;
      }
      if (tk.type != 'i') continue;
      int v = intern(s.substr(tk.s, tk.e - tk.s));
      bool afterDot = k > lo && list[k - 1].type == 'p' && (tIs(list[k - 1], ".") || tIs(list[k - 1], "?."));
      if (afterDot) {
        addOnce(st.props, stampP, v, si);
        if (k > lo + 1 && list[k - 2].type == 'i' && tIs(list[k - 2], "g") && !(k > lo + 2 && list[k - 3].type == 'p' && tIs(list[k - 3], "."))) addOnce(st.gprops, stampG, v, si);
      } else if (!kw[v]) addOnce(st.ids, stampI, v, si);
    }
  }
  void analyse(int a, int b, int si, St& st) {
    st.a = a; st.b = b;
    walk(toks, a, b, si, st);
    auto isP = [&](int k, const char* v) { return k <= b && toks[k].type == 'p' && tokIs(k, v); };
    auto isI = [&](int k) { return k <= b && toks[k].type == 'i'; };
    auto symOf = [&](const std::vector<std::string>& path) { return path[0] == "g" && path.size() > 1 ? intern("g." + path[1]) : intern(path[0]); };
    std::string t0 = txt(a);
    if ((toks[a].type == 'i' && t0 == "var") || t0 == "let" || t0 == "const") {
      st.kind = K_VAR; int depth = 0; bool expectName = true, hasInit = false;
      for (int k = a + 1; k <= b; k++) {
        const Tok& tk = toks[k];
        if (tk.type == 'p') { if (tokIs(k, "(") || tokIs(k, "[") || tokIs(k, "{")) depth++; else if (tokIs(k, ")") || tokIs(k, "]") || tokIs(k, "}")) depth--; else if (depth == 0 && tokIs(k, ",")) expectName = true; else if (depth == 0 && tokIs(k, "=")) hasInit = true; }
        else if (tk.type == 'i' && expectName && depth == 0) { st.vars.push_back(intern(txt(k))); expectName = false; }
      }
      st.pureDecl = !hasInit; st.lex = t0 != "var";
    } else if (toks[a].type == 'i' && t0 == "function" && isI(a + 1)) { st.kind = K_DEF; st.def = intern(txt(a + 1)); }
    else if (toks[a].type == 'i' && t0 == "class" && isI(a + 1)) { st.kind = K_DEF; st.def = intern(txt(a + 1)); st.lex = true; }
    else if (toks[a].type == 'i' && !inList(t0, KW())) {
      std::vector<std::string> path{t0}; int k = a + 1;
      while (isP(k, ".") && isI(k + 1)) { path.push_back(txt(k + 1)); k += 2; }
      bool bareG = path[0] == "g" && path.size() == 1;
      if (isP(k, "=")) {
        if (!bareG) {
          size_t restFrom = path[0] == "g" ? 2 : 1;
          if (path.size() <= restFrom) { st.kind = K_DEF; st.def = symOf(path); st.rhsFrom = k + 1; }
          else { st.kind = K_MEMBER; st.owner = symOf(path); st.member = intern(path.back()); st.viaProto = path[restFrom] == "prototype"; }
        }
      } else if (isP(k, "[")) {
        if (!bareG) { st.kind = K_MEMBER; st.owner = symOf(path); st.member = -1; }
      } else if (isP(k, "(")) {
        std::vector<std::string> p0; int j = k + 1;
        if (isI(j)) { p0.push_back(txt(j)); j++; while (isP(j, ".") && isI(j + 1)) { p0.push_back(txt(j + 1)); j += 2; } }
        if (!p0.empty() && (isP(j, ",") || isP(j, ")"))) st.target = symOf(p0);
      }
    }
  }

  // ---- entry detection (entry.mjs findEntry, same order of checks) ----
  int NT() const { return (int)toks.size(); }
  bool isT(int k, const char* v) const { return k >= 0 && k < NT() && toks[k].type != 's' && toks[k].type != 't' && tokIs(k, v); }
  bool isIdT(int k) const { return k >= 0 && k < NT() && toks[k].type == 'i'; }
  bool isNumT(int k) const { if (k < 0 || k >= NT() || toks[k].type != 'n') return false; for (uint32_t i = toks[k].s; i < toks[k].e; i++) if ((*src)[i] < '0' || (*src)[i] > '9') return false; return true; }
  long long numT(int k) const { long long v = 0; for (uint32_t i = toks[k].s; i < toks[k].e; i++) v = v * 10 + ((*src)[i] - '0'); return v; }
  bool isStrT(int k, const char* v) const { if (k < 0 || k >= NT() || toks[k].type != 's') return false; size_t n = strlen(v); return toks[k].e - toks[k].s == n + 2 && src->compare(toks[k].s + 1, n, v) == 0; }
  std::string strVal(int k) const { return unescape(src->substr(toks[k].s + 1, toks[k].e - toks[k].s - 2)); }
  int closer(int k, const char* open, const char* close, int limit) const { int d = 0; for (; k <= limit; k++) { if (isT(k, open)) d++; else if (isT(k, close) && !--d) return k; } return -1; }
  void depthStep(int k, int& d) const { if (toks[k].type != 'p') return; char ch = (*src)[toks[k].s]; if (ch == '(' || ch == '[' || ch == '{') d++; else if (ch == ')' || ch == ']' || ch == '}') d--; }
  std::string joinT(int a, int b) const { std::string o; for (int i = a; i < b; i++) o += txt(i); return o; }

  struct Table { std::vector<std::string> path; long long set = -1, alr = -1, yes = -1; bool ok = false; };
  struct Ix { long long val; bool xr; int end; };
  bool tableFrom(int eq, const std::vector<std::string>& list, Table& T) const {
    int k = eq - 1; if (!isIdT(k)) return false; while (isT(k - 1, ".") && isIdT(k - 2)) k -= 2;
    long long s = -1, a = -1, y = -1;
    for (size_t i = 0; i < list.size(); i++) { if (s < 0 && list[i] == "set") s = (long long)i; if (a < 0 && list[i] == "alr") a = (long long)i; if (y < 0 && list[i] == "yes") y = (long long)i; }
    if (s < 0 || a < 0 || y < 0) return false;
    T.path.clear(); for (int i = k; i < eq; i++) T.path.push_back(txt(i));
    T.set = s; T.alr = a; T.yes = y; T.ok = true; return true;
  }
  bool tableIndex(const Table& T, int k, Ix& r) const {
    for (const std::string& p : T.path) { if (!isT(k, p.c_str())) return false; k++; }
    if (!isT(k, "[")) return false; k++;
    if (isNumT(k) && isT(k + 1, "]")) { r = {numT(k), false, k + 2}; return true; }
    if (isIdT(k) && isT(k + 1, "^") && isNumT(k + 2) && isT(k + 3, "]")) { r = {numT(k + 2), true, k + 4}; return true; }
    if (isNumT(k) && isT(k + 1, "^") && isIdT(k + 2) && isT(k + 3, "]")) { r = {numT(k), true, k + 4}; return true; }
    return false;
  }
  int memberEnd(int k, int end) const {   // id followed by .id / [..] accessors (at least one); index after it, or -1
    if (!isIdT(k)) return -1; int j = k + 1, acc = 0;
    while (j < end) { if (isT(j, ".") && isIdT(j + 1)) { j += 2; acc++; } else if (isT(j, "[")) { int cl = closer(j, "[", "]", end - 1); if (cl < 0) return -1; j = cl + 1; acc++; } else break; }
    return acc ? j : -1;
  }
  static bool formula(const std::string& member, const std::string& op, long long u, long long key, bool memberLeft, std::string& out) {
    long long v;
    if (op == "%") v = u > key ? key : key + u; else if (op == "^") v = key ^ u; else if (op == "+") v = key - u; else if (op == "-") v = memberLeft ? key + u : u - key; else if (op == "&" || op == "|") v = key; else return false;
    out = member + " = " + std::to_string(v); return true;
  }
 public:
  void useCandidate(size_t i) {   // make candidate i the entry: fields + solver tail
    const Cand& c = candidates[i]; entryHow = c.how; entryName = c.name; entryCall = c.call; entrySetup = c.setup;
    tail = SOLVER_TAIL;
    const std::string mark = "const url = @@CALL@@", with = (entrySetup.empty() ? std::string() : entrySetup + ";\n") + "const url = " + entryCall;
    for (size_t p; (p = tail.find(mark)) != std::string::npos;) tail.replace(p, mark.size(), with);
  }
 private:
  struct Fn { std::string name; int par, b; bool extra = false; };
  Table T_; std::vector<Fn> fns_;

  // entry.mjs findEntries: the strict rules' answer first (if wanted and present), then the loose candidates
  void findEntries(bool useStrict) {
    prepEntry(); candidates.clear();
    Cand c; if (useStrict && strictEntry(c)) candidates.push_back(c);
    std::vector<Cand> loose; looseEntries(loose);
    for (const Cand& x : loose) { bool dup = false; for (const Cand& y : candidates) if (y.call == x.call && y.setup == x.setup) dup = true; if (!dup) candidates.push_back(x); }
    if (candidates.empty()) throw std::string(T_.ok ? "entry not found: name table present but no function that mentions set/alr/yes" : "entry not found: no function with alr/yes strings and no name table with set/alr/yes");
  }
  void prepEntry() {
    const std::string& s = *src; const int N = NT();
    // name table in the first 30 statements
    Table& T = T_; T = Table();
    for (size_t si = 0; si < stmts.size() && si < 30 && !T.ok; si++) {
      int a = stmts[si].a, b = stmts[si].b;
      for (int k = a; k < b && !T.ok; k++) {
        if (!isT(k, "=")) continue;
        if (k + 6 < N && toks[k + 1].type == 's' && isT(k + 2, ".") && isT(k + 3, "split") && isT(k + 4, "(") && toks[k + 5].type == 's' && isT(k + 6, ")")) {
          std::string lit = strVal(k + 1), sep = strVal(k + 5); std::vector<std::string> list;
          if (sep.empty()) continue;
          for (size_t from = 0;;) { size_t nx = lit.find(sep, from); list.push_back(lit.substr(from, nx == std::string::npos ? std::string::npos : nx - from)); if (nx == std::string::npos) break; from = nx + sep.size(); }
          tableFrom(k, list, T);
        } else if (isT(k + 1, "[") && k + 2 < N && toks[k + 2].type == 's') {
          std::vector<int> idx; int j = k + 2;
          while (j < N && toks[j].type == 's' && (isT(j + 1, ",") || isT(j + 1, "]"))) { idx.push_back(j); if (isT(j + 1, "]")) break; j += 2; }
          if (idx.size() > 500 && isT(j + 1, "]")) { std::vector<std::string> list; list.reserve(idx.size()); for (int i : idx) list.push_back(strVal(i)); tableFrom(k, list, T); }
        }
      }
    }
    // plain functions at top level
    std::vector<Fn>& fns = fns_; fns.clear();
    for (const Stmt& st : stmts) {
      int a = st.a, b = st.b;
      if (isT(a, "function") && isIdT(a + 1) && isT(a + 2, "(")) { fns.push_back({txt(a + 1), a + 2, b}); continue; }
      if (isT(a, "var") || isT(a, "let") || isT(a, "const")) {   // let / const: loose rules only
        const bool extra = !isT(a, "var");
        for (int k = a + 1, d = 0; k < b; k++) {
          depthStep(k, d);
          if (d == 0 && isIdT(k) && (k == a + 1 || isT(k - 1, ",")) && isT(k + 1, "=") && isT(k + 2, "function") && isT(k + 3, "(")) fns.push_back({txt(k), k + 3, b, extra});
        }
        continue;
      }
      if (isIdT(a) && !isT(a, "async")) { int k = a + 1; while (isT(k, ".") && isIdT(k + 1)) k += 2; if (isT(k, "=") && isT(k + 1, "function") && isT(k + 2, "(")) fns.push_back({s.substr(toks[a].s, toks[k - 1].e - toks[a].s), k + 2, b}); }
    }
  }
  bool bodyOf(const Fn& fn, int& o, int& c) const {
    int pe = closer(fn.par, "(", ")", fn.b); if (pe < 0 || !isT(pe + 1, "{")) return false;
    o = pe + 1; c = closer(o, "{", "}", fn.b); return c >= 0;
  }
  // key read from a global in one of the first maxStmts statements of the body o..c -> setup statements that make the
  // initialiser evaluate to key. allEq: look at every "=" at depth 0 (loose), not only the first.
  std::vector<std::string> globalSetups(int o, int c, long long key, int maxStmts, bool allEq) const {
    const std::string& s = *src; const int N = NT(); std::vector<std::string> found;
    for (int s0 = o + 1, n = 0; s0 < c && n < maxStmts; n++) {
      int e = s0, d = 0;
      for (; e < c; e++) { if (toks[e].type == 'p') { char ch = s[toks[e].s]; if (ch == '(' || ch == '[' || ch == '{') d++; else if (ch == ')' || ch == ']' || ch == '}') d--; else if (ch == ';' && d == 0 && toks[e].e - toks[e].s == 1) break; } }
      if (isT(s0, "var") || isT(s0, "let") || isT(s0, "const") || isIdT(s0)) {
        d = 0;
        for (int k = s0; k < e; k++) {
          depthStep(k, d);
          if (d != 0 || !isT(k, "=")) continue;
          int q = k + 1, r = q, d2 = 0;
          for (; r < e; r++) { if (toks[r].type == 'p') { char ch = s[toks[r].s]; if (ch == '(' || ch == '[' || ch == '{') d2++; else if (ch == ')' || ch == ']' || ch == '}') d2--; else if (ch == ',' && d2 == 0) break; } }
          int m = memberEnd(q, r); std::string setup; bool got = false;
          if (m == r) { setup = joinT(q, m) + " = " + std::to_string(key); got = true; }
          else if (m > 0 && m + 2 == r && toks[m].type == 'p' && isNumT(m + 1)) got = formula(joinT(q, m), txt(m), numT(m + 1), key, true, setup);
          else if (isNumT(q) && q + 1 < N && toks[q + 1].type == 'p' && memberEnd(q + 2, r) == r) got = formula(joinT(q + 2, r), txt(q + 1), numT(q), key, false, setup);
          if (got) found.push_back(setup);
          if (!allEq) break;
        }
      }
      s0 = e + 1;
    }
    return found;
  }

  bool strictEntry(Cand& out) const {
    const int N = NT(); const Table& T = T_;
    for (const Fn& fn : fns_) {
      if (fn.extra) continue;
      const std::string& name = fn.name;
      int pe = closer(fn.par, "(", ")", fn.b); if (pe < 0 || !isT(pe + 1, "{")) continue;
      int o = pe + 1, c = closer(o, "{", "}", fn.b); if (c < 0) continue;
      // direct form
      for (int k = o + 1, d = 0; k < c; k++) {
        depthStep(k, d);
        if (d == 0 && isIdT(k) && (k == o + 1 || isT(k - 1, ";") || isT(k - 1, "}") || isT(k - 1, "{")) && isT(k + 1, ".") && isIdT(k + 2) && isT(k + 3, "(") && isStrT(k + 4, "alr") && isT(k + 5, ",") && isStrT(k + 6, "yes") && isT(k + 7, ")") && (isT(k + 8, ";") || k + 8 == c)) { out = Cand{"direct", name, name + "(", ""}; return true; }
      }
      if (!T.ok) continue;
      // new X(a,!0)
      bool hasNew = false;
      for (int k = o + 1; k < c && !hasNew; k++) {
        if (!isT(k, "new")) continue;
        int p = k + 1; while (p < c && !isT(p, "(") && (isIdT(p) || isT(p, "."))) p++;
        if (!isT(p, "(")) continue;
        int e = closer(p, "(", ")", c); if (e < 0) continue;
        for (int j = p + 1, d = 0; j < e; j++) {
          depthStep(j, d);
          if (d == 0 && isT(j, ",")) { hasNew = ((isT(j + 1, "!") && isT(j + 2, "0")) || isT(j + 1, "true")) && (isT(j + 3, ",") || j + 3 == e || (isT(j + 1, "true") && (isT(j + 2, ",") || j + 2 == e))); break; }
        }
      }
      if (!hasNew) continue;
      // first call x[T[P]](T[A],T[B]..) spelling set/alr/yes
      bool hit = false, direct = false; long long key = 0;
      for (int k = o + 1; k < c && !hit; k++) {
        if (!isT(k, "[")) continue;
        Ix p, x, y;
        if (!tableIndex(T, k + 1, p) || !isT(p.end, "]") || !isT(p.end + 1, "(")) continue;
        if (!tableIndex(T, p.end + 2, x) || !isT(x.end, ",")) continue;
        if (!tableIndex(T, x.end + 1, y) || !(isT(y.end, ")") || isT(y.end, ","))) continue;
        if ((p.val ^ x.val) == (T.set ^ T.alr) && (x.val ^ y.val) == (T.alr ^ T.yes)) { hit = true; key = p.val ^ T.set; direct = !p.xr && !x.xr && !y.xr; }
      }
      if (!hit) continue;
      if (direct) { out = Cand{"table-direct", name, name + "(", ""}; return true; }
      size_t dot = name.rfind('.'); std::string last = dot == std::string::npos ? name : name.substr(dot + 1);
      for (int k = 0; k < N; k++) {
        if (!isIdT(k) || !isT(k, last.c_str())) continue;
        int p = isT(k + 1, "(") ? k + 2 : (isT(k + 1, ")") && isT(k + 2, "(")) ? k + 3 : -1;
        if (p < 0 || !isNumT(p)) continue;
        long long x = numT(p);
        if (isT(p + 1, ",") && isNumT(p + 2) && (isT(p + 3, ",") || isT(p + 3, ")"))) { long long y = numT(p + 2); if ((x ^ y) == key || x + y == key || x - y == key) { out = Cand{"dispatcher", name, name + "(" + std::to_string(x) + ", " + std::to_string(y) + ", ", ""}; return true; } }
        if (x == key && (isT(p + 1, ",") || isT(p + 1, ")"))) { out = Cand{"dispatcher-1", name, name + "(" + std::to_string(x) + ", ", ""}; return true; }
      }
      std::vector<std::string> setups = globalSetups(o, c, key, 5, false);
      if (!setups.empty()) { out = Cand{"global-key", name, name + "(", setups[0]}; return true; }
    }
    return false;
  }

  // loose candidates: any top-level function whose body mentions alr and yes, as strings or as name-table indices
  // under some key (T[v^N], T[v+N], T[v-N], either side); called plainly, with the leading numbers of any of its call
  // sites, with the key itself, or after setting the global its key is read from. No statement shapes.
  struct LIx { long long num; char op; bool left; };
  bool looseIndex(int k, LIx& r) const {
    for (const std::string& p : T_.path) { if (!isT(k, p.c_str())) return false; k++; }
    if (!isT(k, "[")) return false; k++;
    if (isNumT(k) && isT(k + 1, "]")) { r = {numT(k), 0, false}; return true; }
    static const char* const OPS[] = {"^", "+", "-"};
    for (const char* op : OPS) {
      if (isIdT(k) && isT(k + 1, op) && isNumT(k + 2) && isT(k + 3, "]")) { r = {numT(k + 2), op[0], true}; return true; }
      if (isNumT(k) && isT(k + 1, op) && isIdT(k + 2) && isT(k + 3, "]")) { r = {numT(k), op[0], false}; return true; }
    }
    return false;
  }
  static long long looseValue(const LIx& x, long long v) { return x.op == '^' ? (v ^ x.num) : x.op == '+' ? v + x.num : x.left ? v - x.num : x.num - v; }
  static long long looseSolve(const LIx& x, long long t) { return x.op == '^' ? (t ^ x.num) : x.op == '+' ? t - x.num : x.left ? t + x.num : x.num - t; }
  void looseEntries(std::vector<Cand>& out) const {
    const int N = NT(); const Table& T = T_; std::vector<std::string> seen;
    auto add = [&](const char* how, const std::string& name, const std::string& call, const std::string& setup) {
      std::string id = setup + "|" + call;
      if (out.size() >= 64 || std::find(seen.begin(), seen.end(), id) != seen.end()) return;
      seen.push_back(id); out.push_back(Cand{how, name, call, setup});
    };
    for (const Fn& fn : fns_) {
      int o, c; if (!bodyOf(fn, o, c)) continue;
      const std::string& name = fn.name;
      bool sa = false, sy = false, plain = false; std::vector<LIx> ix; std::vector<long long> keys;
      for (int k = o + 1; k < c; k++) {
        if (toks[k].type == 's') { if (isStrT(k, "alr")) sa = true; else if (isStrT(k, "yes")) sy = true; }
        else if (T.ok && isT(k, T.path[0].c_str())) { LIx x; if (looseIndex(k, x)) ix.push_back(x); }
      }
      if (sa && sy) plain = true;
      if (T.ok) {
        if (!plain) { bool pa = false, py = false; for (const LIx& x : ix) if (!x.op) { if (x.num == T.alr) pa = true; if (x.num == T.yes) py = true; } plain = pa && py; }
        for (const LIx& x : ix) {
          if (!x.op) continue;
          long long v = looseSolve(x, T.alr);
          if (v < 0 || std::find(keys.begin(), keys.end(), v) != keys.end()) continue;
          bool hasYes = false, hasSet = false;
          for (const LIx& y : ix) if (y.op == x.op && y.left == x.left) { long long w = looseValue(y, v); if (w == T.yes) hasYes = true; if (w == T.set) hasSet = true; }
          if (hasYes && hasSet) keys.push_back(v);
        }
      }
      if (!plain && keys.empty()) continue;
      // leading numbers at call sites:  NAME(5,7,..)  x.NAME(5,..)  (0,NAME)(5,7,..)
      size_t dot = name.rfind('.'); std::string last = dot == std::string::npos ? name : name.substr(dot + 1);
      std::vector<std::string> sites;
      for (int k = 0; k < N && sites.size() < 12; k++) {
        if (!isIdT(k) || !isT(k, last.c_str()) || isT(k - 1, "function")) continue;
        int p = isT(k + 1, "(") ? k + 2 : (isT(k + 1, ")") && isT(k + 2, "(")) ? k + 3 : -1;
        if (p < 0) continue;
        std::string t; int cnt = 0;
        while (cnt < 3 && isNumT(p) && (isT(p + 1, ",") || isT(p + 1, ")"))) { if (cnt) t += ", "; t += txt(p); cnt++; if (isT(p + 1, ")")) break; p += 2; }
        if (cnt && std::find(sites.begin(), sites.end(), t) == sites.end()) sites.push_back(t);
      }
      if (plain) { add("loose", name, name + "(", ""); for (const std::string& t : sites) add("loose-site", name, name + "(" + t + ", ", ""); }
      for (long long key : keys) {
        for (const std::string& t : sites) add("loose-site", name, name + "(" + t + ", ", "");
        add("loose-key", name, name + "(" + std::to_string(key) + ", ", "");
        for (const std::string& setup : globalSetups(o, c, key, 8, true)) add("loose-global", name, name + "(", setup);
        add("loose", name, name + "(", "");
      }
    }
  }
  static std::string unescape(const std::string& t) {   // enough of a JS string literal for the name table
    std::string o; o.reserve(t.size());
    for (size_t i = 0; i < t.size(); i++) {
      if (t[i] != '\\' || i + 1 >= t.size()) { o += t[i]; continue; }
      char c = t[++i];
      if (c == 'n') o += '\n'; else if (c == 't') o += '\t'; else if (c == 'r') o += '\r';
      else if (c == 'x' && i + 2 < t.size()) { o += (char)strtol(t.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; }
      else o += c;
    }
    return o;
  }
};
