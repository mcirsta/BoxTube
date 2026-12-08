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
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "solver_template.inc"   // SOLVER_PREAMBLE, SOLVER_TAIL (written by harness/slicer/make-template.mjs)

class Slicer {
 public:
  std::string entryCall, entryName, entryHow;
  size_t tokenCount = 0, statementCount = 0, lazyBodies = 0;

  bool scan(const std::string& source, std::string& err) {
    src = &source;
    try {
      split();
      findEntry();
      tail = SOLVER_TAIL;
      for (size_t p; (p = tail.find("@@CALL@@")) != std::string::npos;) tail.replace(p, 8, entryCall);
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
    return std::string(SOLVER_PREAMBLE) + s.substr(0, bodyStart) + "\n" + runtime(offs, store) + hoist + out + tail + "\n" + s.substr(bodyEnd);
  }

  // slice.mjs slicePlayer(src, {entries: [entryName], tail, preamble, lazy: {only: used, minBytes: 80}})
  std::string slim(const std::vector<int>& used) {
    const std::string& s = *src;
    std::vector<char> ran(lazyBodies, 0); for (int u : used) if (u >= 0 && (size_t)u < lazyBodies) ran[u] = 1;
    std::vector<St> S(stmts.size());
    for (size_t i = 0; i < stmts.size(); i++) { analyse(stmts[i].a, stmts[i].b, (int)i, S[i]); if (lazyIndex[i] >= 0 && !ran[lazyIndex[i]]) { S[i].unused = true; S[i].ids.clear(); S[i].gprops.clear(); S[i].props.clear(); } }
    // top-level symbols; class alias blocks (g.k=X.prototype; g.k.m=...; ...)
    std::unordered_map<int, std::vector<int>> defs, members_i; std::unordered_map<int, std::vector<int>> members_n;
    std::unordered_set<int> declared, aliasSyms; std::vector<int> defOrder;
    auto addDef = [&](int sym, int i) { auto& l = defs[sym]; if (l.empty()) defOrder.push_back(sym); l.push_back(i); };
    for (size_t i = 0; i < S.size(); i++) {
      St& st = S[i];
      if (st.kind == K_VAR) for (int v : st.vars) { declared.insert(v); if (!st.pureDecl) addDef(v, (int)i); }
      else if (st.kind == K_DEF) { addDef(st.def, (int)i); if (!isG(st.def)) declared.insert(st.def); }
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
    for (int sym : needSym) if (!isG(sym) && declared.count(sym)) { names += names.empty() ? "var " : ","; names += strs[sym]; }
    if (!names.empty()) names += ";\n";
    std::string body, hoist, store; std::vector<long long> offs; size_t u16 = 0; int nstore = 0;
    for (size_t i = 0; i < S.size(); i++) {
      const St& st = S[i];
      if (!keep[i] || (st.kind == K_VAR && st.pureDecl)) continue;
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
  struct St { int a = 0, b = 0; Kind kind = K_EFFECT; int def = -1, owner = -1, member = -1, target = -1, rhsFrom = -1, aliasOf = -1; bool viaProto = false, pureDecl = false, unused = false; std::vector<int> vars, ids, gprops, props; };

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
    std::string o = "var __B=[],__N=0,__Z=0,__U=[],__O=[";
    for (size_t i = 0; i < offs.size(); i++) { if (i) o += ','; o += std::to_string(offs[i]); }
    o += "],__S=" + jsonString(store) + ";\n";
    o += "var __L=function(i,t,a){var f=__B[i];if(!f){if(i<0||__O[2*i]<0)throw new Error('lazy player: a function that was trimmed away got called');var s=__O[2*i],e=__O[2*i+1];f=__B[i]=eval('('+__S.slice(s,e)+')');__N++;__Z+=e-s;__U.push(i)}return f.apply(t,a)};\n";
    o += "var __M=function(i){return function(){return __L(i,this,arguments)}};\n";
    o += "_result.lazy=function(){return{compiled:__N,compiledBytes:__Z,bodies:__O.length/2,used:__U.slice()}};\n";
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
      st.pureDecl = !hasInit;
    } else if (toks[a].type == 'i' && t0 == "function" && isI(a + 1)) { st.kind = K_DEF; st.def = intern(txt(a + 1)); }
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

  // ---- entry detection (entry.mjs) ----
  // name of the function whose body has offset `pos` at its top level: function NAME(..){ or NAME=function(..){
  bool functionAround(size_t pos, std::string& name) const {
    const std::string& s = *src; int depth = 0; long long q = (long long)pos, lim = (long long)pos - 4000;
    for (; q > lim && q >= 0; q--) { char c = s[(size_t)q]; if (c == '}') depth++; else if (c == '{') { if (depth == 0) break; depth--; } }
    if (q < 1 || s[(size_t)q] != '{' || s[(size_t)q - 1] != ')') return false;
    long long p = q - 1; int par = 0;
    for (; p > q - 400 && p >= 0; p--) { char c = s[(size_t)p]; if (c == ')') par++; else if (c == '(') { par--; if (!par) break; } }
    if (p < 0) return false;
    // /(?:(async\s+)?function\s+([\w$]+)|([\w$.]+)\s*=\s*function)\s*$/ on the 80 characters before p
    size_t lo = (size_t)(p > 80 ? p - 80 : 0), e = (size_t)p;
    while (e > lo && ws((unsigned char)s[e - 1])) e--;
    size_t n0 = e; while (n0 > lo && wordChar((unsigned char)s[n0 - 1])) n0--;
    if (n0 == e) return false;
    std::string last = s.substr(n0, e - n0);
    size_t b = n0; while (b > lo && ws((unsigned char)s[b - 1])) b--;
    if (b < n0 && b >= lo + 8 && s.compare(b - 8, 8, "function") == 0) {   // function NAME
      size_t f = b - 8, a = f; while (a > lo && ws((unsigned char)s[a - 1])) a--;
      if (a < f && a >= lo + 5 && s.compare(a - 5, 5, "async") == 0) return false;
      name = last; return true;
    }
    if (last == "function") {   // NAME = function
      size_t x = n0; while (x > lo && ws((unsigned char)s[x - 1])) x--;
      if (x == lo || s[x - 1] != '=') return false; x--;
      while (x > lo && ws((unsigned char)s[x - 1])) x--;
      size_t y = x; while (y > lo && (wordChar((unsigned char)s[y - 1]) || s[y - 1] == '.')) y--;
      if (y == x) return false;
      name = s.substr(y, x - y); return true;
    }
    return false;
  }
  // name of the top-level statement (function) that contains offset pos
  bool enclosing(size_t pos, std::string& name) const {
    const std::string& s = *src;
    for (const Stmt& st : stmts) {
      if (toks[st.a].s > pos || toks[st.b].e < pos) continue;
      int a = st.a;
      if (tokIs(a, "function") && a + 2 <= st.b && toks[a + 1].type == 'i' && tokIs(a + 2, "(")) { name = txt(a + 1); return true; }
      if (tokIs(a, "var")) a++;
      if (a > st.b || toks[a].type != 'i') continue;
      size_t n0 = toks[a].s; int k = a + 1;
      while (k + 1 <= st.b && tokIs(k, ".") && toks[k + 1].type == 'i') k += 2;
      if (k + 2 <= st.b && tokIs(k, "=") && tokIs(k + 1, "function") && tokIs(k + 2, "(")) { name = s.substr(n0, toks[k - 1].e - n0); return true; }
    }
    return false;
  }
  static bool parseIx(const std::string& s, size_t& q, bool& hasVar, long long& num) {   // (?:([\w$]+)\^)?(\d+)
    size_t p = q, w = p; while (w < s.size() && wordChar((unsigned char)s[w])) w++;
    hasVar = false;
    if (w > p && w < s.size() && s[w] == '^') { hasVar = true; p = w + 1; }
    size_t d = p; num = 0; while (d < s.size() && s[d] >= '0' && s[d] <= '9') { num = num * 10 + (s[d] - '0'); d++; }
    if (d == p) return false;
    q = d; return true;
  }
  void findEntry() {
    const std::string& s = *src;
    // direct form: ;x.set("alr","yes");  at the top level of a plain function
    static const char* PAT = ".set(\"alr\",\"yes\");";
    for (size_t p = s.find(PAT); p != std::string::npos; p = s.find(PAT, p + 1)) {
      size_t a = p; while (a > 0 && wordChar((unsigned char)s[a - 1])) a--;
      if (a == p || a == 0 || s[a - 1] != ';') continue;
      std::string name;
      if (functionAround(a - 1, name)) { entryHow = "direct"; entryName = name; entryCall = name + "("; return; }
    }
    // dispatcher form: string table  T='..'.split("<sep>")  within the first 400000 characters
    std::string tname; long long iSet = -1, iAlr = -1, iYes = -1; bool table = false;
    size_t headEnd = s.size() < 400000 ? s.size() : 400000;
    for (size_t i = 2; i < headEnd && !table; i++) {
      char qc = s[i];
      if ((qc != '\'' && qc != '"') || s[i - 1] != '=') continue;
      size_t n1 = i - 1, n0 = n1; while (n0 > 0 && (wordChar((unsigned char)s[n0 - 1]) || s[n0 - 1] == '.')) n0--;
      if (n0 == n1) continue;
      size_t j = i + 1; bool bad = false;
      for (; j < headEnd; j++) { char c = s[j]; if (c == '\\') { j++; if (j < headEnd && s[j] == '\n') { bad = true; break; } } else if (c == '\n') { bad = true; break; } else if (c == qc) break; }
      if (bad || j >= headEnd || j - i - 1 < 2000) continue;
      if (s.compare(j + 1, 7, ".split(") != 0) { continue; }
      size_t k = j + 8; char sq = k < s.size() ? s[k] : 0; if (sq != '\'' && sq != '"') continue;
      size_t e = k + 2; while (e + 1 < headEnd && !(s[e] == sq && s[e + 1] == ')')) e++;
      if (e + 1 >= headEnd) continue;
      std::string sep = s.substr(k + 1, e - k - 1), lit = unescape(s.substr(i + 1, j - i - 1));
      long long idx = 0; size_t from = 0; iSet = iAlr = iYes = -1;
      while (true) { size_t nx = lit.find(sep, from); std::string item = lit.substr(from, nx == std::string::npos ? std::string::npos : nx - from);
        if (item == "set" && iSet < 0) iSet = idx; else if (item == "alr" && iAlr < 0) iAlr = idx; else if (item == "yes" && iYes < 0) iYes = idx;
        idx++; if (nx == std::string::npos) break; from = nx + sep.size(); }
      if (iSet >= 0 && iAlr >= 0 && iYes >= 0) { table = true; tname = s.substr(n0, n1 - n0); }
      else i = e + 1;
    }
    if (!table) throw std::string("entry not found: no literal alr/yes call and no string table with set/alr/yes");
    // x[T[h^P]](T[h^A],T[h^B])
    std::string open = "[" + tname + "[";
    for (size_t p = s.find(open); p != std::string::npos; p = s.find(open, p + 1)) {
      size_t q = p + open.size(); bool v1, v2, v3; long long P, A, B;
      const std::string m1 = "]](" + tname + "[", m2 = "]," + tname + "[";
      if (!parseIx(s, q, v1, P) || s.compare(q, m1.size(), m1) != 0) continue; q += m1.size();
      if (!parseIx(s, q, v2, A) || s.compare(q, m2.size(), m2) != 0) continue; q += m2.size();
      if (!parseIx(s, q, v3, B) || s.compare(q, 2, "])") != 0) continue;
      if ((P ^ A) != (iSet ^ iAlr) || (A ^ B) != (iAlr ^ iYes)) continue;
      std::string name; if (!enclosing(p, name)) continue;
      if (!(v1 && v2 && v3)) { if (P == iSet) { entryHow = "table-direct"; entryName = name; entryCall = name + "("; return; } continue; }
      long long key = P ^ iSet;
      std::string call = name + "(";
      for (size_t c = s.find(call); c != std::string::npos; c = s.find(call, c + 1)) {
        if (c > 0 && (wordChar((unsigned char)s[c - 1]) || s[c - 1] == '.')) continue;
        size_t d = c + call.size(); long long a = 0, b = 0; size_t d0 = d;
        while (d < s.size() && s[d] >= '0' && s[d] <= '9') { a = a * 10 + (s[d] - '0'); d++; }
        if (d == d0 || s[d] != ',') continue; d++; d0 = d;
        while (d < s.size() && s[d] >= '0' && s[d] <= '9') { b = b * 10 + (s[d] - '0'); d++; }
        if (d == d0 || (s[d] != ',' && s[d] != ')')) continue;
        if ((a ^ b) == key || a + b == key || a - b == key) { entryHow = "dispatcher"; entryName = name; entryCall = name + "(" + std::to_string(a) + ", " + std::to_string(b) + ", "; return; }
      }
    }
    throw std::string("entry not found: string table present but no set(alr,yes) call matched");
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
