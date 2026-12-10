// Data-driven minimal DOM for the BotGuard VM (requires dom-data.js, generated from jsdom).
// What the VM does in a passing run (see harness/ref/bg-hybrid.mjs "trace"): reads document.readyState/
// body/documentElement, creates a hidden <iframe> and uses its contentWindow built-ins, registers
// mouseover/mouseout listeners, then samples a few RANDOM properties of a <div>.style and an <img>
// (different ones per challenge). So the stub exposes the complete property surface of those
// interfaces with layout-less default values. No parser, layout, rendering, events or network.
(function (g) {
  var DATA = g.__DOM_DATA, protos = {};
  function P(name, o) {            // reference-run probe: log reads of undefined properties
    if (!g.__PROBE) return o;
    var px = new Proxy(o, { get: function (t, k) {
      if (typeof k === "string" && !(k in t)) __touch("MISSING " + name + "." + k);
      if (g.__PROBE === "all" && typeof k === "string") { (g.__lastGets = g.__lastGets || []).push(name + "." + k); if (g.__lastGets.length > 14) g.__lastGets.shift(); }
      if (typeof k === "string" && !(k in t)) {} else if (g.__PROBE === "all" && typeof k === "string") { var v = t[k]; __touch("GET " + name + "." + k + " = " + (typeof v === "function" ? "fn" : typeof v === "object" ? (v === null ? "null" : "obj") : JSON.stringify(v))); }
      return t[k];
    }, set: function (t, k, v) { if (g.__PROBE === "all" && typeof k === "string") __touch("SET " + name + "." + k + " = " + (typeof v === "function" ? "fn" : typeof v === "object" ? (v === null ? "null" : "obj") : JSON.stringify(v))); t[k] = v; return true; } });
    if (STATE.has(o)) STATE.set(px, STATE.get(o));
    return px;
  }
  // WebIDL shape: attributes are accessors on the interface prototype and, like methods, check the receiver.
  // A real browser throws "TypeError: Illegal invocation" when one is used on a foreign object, and the BotGuard
  // program deliberately provokes that (e.g. Navigator.prototype's webdriver getter applied to window, canPlayType
  // applied to {}; observed in Chrome 158 with harness/ref/chrome-oracle.mjs, 2026-12-08).
  // Per-object state lives in a WeakMap, never on the object: in a browser navigator, document and fresh elements
  // have no own properties, and own properties on them are what anti-tamper checks look for.
  var STATE = new WeakMap();
  function S(o) { return o !== null && (typeof o === "object" || typeof o === "function") ? STATE.get(o) : undefined; }
  function branded(o, cls) { var r = S(o); return !!(r && r.b[cls] === true); }
  function illegal() { return new TypeError("Illegal invocation"); }
  // Stand-ins for browser built-ins must print exactly like Chrome's: "function get plugins() { [native code] }".
  // The program stringifies the accessors it probes (plugins, mimeTypes, hrefTranslate on 2026-12-08). No engine
  // prints a script function that way, so Function.prototype.toString is replaced by a version that answers from a
  // registry and itself prints as native. applyNativeToString() does the same in a second realm (iframe window).
  var nativeNames = typeof WeakMap === "function" ? new WeakMap() : null;
  function nat(fn, name) { try { Object.defineProperty(fn, "name", { value: name, configurable: true }); } catch (e) {} if (nativeNames && !g.__BT_NO_NATIVE) nativeNames.set(fn, name); return fn; }
  g.__bt_native = nat;   // lets host glue and experiments register stand-ins
  function applyNativeToString(F) {
    if (!nativeNames || g.__BT_NO_NATIVE || !F || !F.prototype) return;
    var orig = F.prototype.toString;
    // QuickJS prints built-ins on three lines and bound functions as "function bound ()"; Chrome prints one line.
    function oneLine(t) { var m = /^function ([^(]*?) ?\(\) *\{\s*\[native code\]\s*\}$/.exec(t); return m ? "function " + (m[1] === "bound" ? "" : m[1]) + "() { [native code] }" : t; }
    var patched = { toString: function () { return (typeof this === "function" || (typeof this === "object" && this !== null)) && nativeNames.has(this) ? "function " + nativeNames.get(this) + "() { [native code] }" : oneLine(orig.call(this)); } }.toString;
    nativeNames.set(patched, "toString");
    Object.defineProperty(F.prototype, "toString", { value: patched, writable: true, configurable: true, enumerable: false });
  }
  applyNativeToString(Function);
  // Date.prototype.toString must end in the zone's English long name, as Chrome prints it: "... GMT+0200 (Eastern
  // European Standard Time)". The program reports that name with the UTC offset; a missing, generic ("GMT+02:00") or
  // inconsistent name costs a flag (measured 2026-12-08). Small engines print no name or the OS's own. The name comes
  // from the host (__host_tzname(isDst) or __BT_TZNAME = "std name|dst name"), else from a table of common zones.
  var TZ = { "0,0": ["Coordinated Universal Time"], "0,60": ["Greenwich Mean Time", "British Summer Time"], "60,120": ["Central European Standard Time", "Central European Summer Time"],
    "120,180": ["Eastern European Standard Time", "Eastern European Summer Time"], "180,180": ["Moscow Standard Time"], "330,330": ["India Standard Time"], "480,480": ["China Standard Time"],
    "540,540": ["Japan Standard Time"], "-300,-240": ["Eastern Standard Time", "Eastern Daylight Time"], "-360,-300": ["Central Standard Time", "Central Daylight Time"],
    "-420,-360": ["Mountain Standard Time", "Mountain Daylight Time"], "-480,-420": ["Pacific Standard Time", "Pacific Daylight Time"] };
  var tzInfo = (function () {
    var y = new Date().getFullYear(), a = -new Date(y, 0, 1).getTimezoneOffset(), b = -new Date(y, 6, 1).getTimezoneOffset(), std = Math.min(a, b);
    var names = typeof g.__BT_TZNAME === "string" ? g.__BT_TZNAME.split("|") : typeof g.__host_tzname === "function" ? [g.__host_tzname(false), g.__host_tzname(true)] : TZ[std + "," + Math.max(a, b)];
    return { std: std, names: names || null };
  })();
  function tzName(d) {
    var off = -d.getTimezoneOffset();
    if (tzInfo.names) return off === tzInfo.std || !tzInfo.names[1] ? tzInfo.names[0] : tzInfo.names[1];
    var m = Math.abs(off); return "GMT" + (off < 0 ? "-" : "+") + ("0" + Math.floor(m / 60)).slice(-2) + ":" + ("0" + (m % 60)).slice(-2);
  }
  function patchDate(D) {
    if (!D || !D.prototype || g.__BT_NO_TZNAME) return;
    var ts = D.prototype.toString, tt = D.prototype.toTimeString, now = new D(), cur = /\(([^)]*)\)$/.exec(ts.call(now));
    if (cur && (!tzInfo.names || cur[1] === tzName(now))) return;       // the engine already prints a name we have nothing better for
    function fix(s) { return /^Invalid/.test(s) ? s : s.replace(/ \([^)]*\)$/, "") + " (" + tzName(this) + ")"; }
    var o = { toString() { return fix.call(this, ts.call(this)); }, toTimeString() { return fix.call(this, tt.call(this)); } };
    Object.defineProperty(D.prototype, "toString", { value: nat(o.toString, "toString"), writable: true, configurable: true, enumerable: false });
    Object.defineProperty(D.prototype, "toTimeString", { value: nat(o.toTimeString, "toTimeString"), writable: true, configurable: true, enumerable: false });
  }
  patchDate(Date);
  function tag(o, name) { if (typeof Symbol === "function" && Symbol.toStringTag) Object.defineProperty(o, Symbol.toStringTag, { value: name, configurable: true }); return o; }
  // the shim's own child list of a node (an Array); text nodes are plain objects
  function kids(n) { var r = S(n); return r ? r.st.children || [] : n.children || []; }
  // What a property hands out for an internal Array where Chrome has a list object (childNodes, children, scripts):
  // the program tells arrays from objects when it asks for a property's type.
  var listViews = typeof WeakMap === "function" ? new WeakMap() : null, listProto = {};
  listProto.item = function (i) { return this[i] === undefined ? null : this[i]; };
  ["forEach", "indexOf", "slice", "map", "filter", "some", "every", "push", "splice"].forEach(function (m) { Object.defineProperty(listProto, m, { value: function () { return Array.prototype[m].apply(this, arguments); }, enumerable: false, configurable: true, writable: true }); });
  function listView(a) {
    var v = listViews && listViews.get(a), i;
    if (!v) { v = Object.create(listProto); Object.defineProperty(v, "length", { value: 0, writable: true, enumerable: false, configurable: true }); if (listViews) listViews.set(a, v); }
    for (i = a.length; i < v.length; i++) delete v[i];
    for (i = 0; i < a.length; i++) v[i] = a[i];
    v.length = a.length; return v;
  }
  var elemLists = typeof WeakMap === "function" ? new WeakMap() : null;
  function elemsOf(a) {   // the element children of an internal child array, as one stable array per source
    var e = elemLists && elemLists.get(a), i; if (!e) { e = []; if (elemLists) elemLists.set(a, e); }
    e.length = 0; for (i = 0; i < a.length; i++) if (a[i] && a[i].nodeType === 1) e.push(a[i]);
    return e;
  }
  function attrOut(self, cls, k, v) { if (k === "children" && Array.isArray(v)) v = elemsOf(v); return IF && v !== null && typeof v === "object" && Array.isArray(v) && ifTypeOf(cls, k) === "o" ? listView(v) : v; }
  function defAttr(p, cls, k, dflt) {
    Object.defineProperty(p, k, { enumerable: true, configurable: true,
      get: nat(function () { var r = S(this); if (!r || r.b[cls] !== true) throw illegal(); return k in r.st ? attrOut(this, cls, k, r.st[k]) : dflt === null && IF ? ifDefault(ifTypeOf(cls, k), this, k) : dflt; }, "get " + k),
      set: nat(function (v) { var r = S(this); if (!r || r.b[cls] !== true) throw illegal(); r.st[k] = v; }, "set " + k) });
  }
  function defMethod(p, cls, k, impl) { p[k] = nat(function () { if (!branded(this, cls)) throw illegal(); return impl.apply(this, arguments); }, k); }
  function instance(chain) {
    var o = Object.create(protoFor(chain)), b = {};
    for (var i = 0; i < chain.length; i++) b[chain[i]] = true;
    STATE.set(o, { b: b, st: {}, ls: null, attrs: {} });
    return o;
  }
  function noop(name) { return function () { __touch("noop " + name); return null; }; }
  function protoFor(chain) {       // chain: most-derived first, e.g. [HTMLImageElement, HTMLElement, Element, Node, EventTarget]
    var parent = Object.prototype;
    for (var i = chain.length - 1; i >= 0; i--) {
      var cls = chain[i];
      if (!protos[cls]) {
        var p = Object.create(parent), defs = DATA.classes[cls] || {};
        for (var k in defs) {
          if (defs[k] === "f") defMethod(p, cls, k, noop(cls + "." + k));
          else if (/^[A-Z][A-Z0-9_]*$/.test(k) && typeof defs[k] === "number") p[k] = defs[k];          // constants stay data properties
          else defAttr(p, cls, k, defs[k]);
        }
        var C = nat(function () { throw new TypeError("Illegal constructor"); }, cls);
        C.prototype = p; p.constructor = C; tag(p, cls); g[cls] = g[cls] || C; protos[cls] = p;
        if (ifReady) { try { iface(cls); } catch (e) { __touch("iface align failed " + cls); } }
      }
      parent = protos[cls];
    }
    return parent;
  }
  function def(cls, k, fn) { defMethod(protos[cls], cls, k, fn); }
  // internal write of an attribute value; makes sure an accessor for it exists on the interface prototype
  function setv(o, cls, k, v) { if (!(k in protos[cls])) defAttr(protos[cls], cls, k, undefined); S(o).st[k] = v; }

  // ---- CSSStyleDeclaration ----
  var styleProto = {};
  // Chrome's own names of an element's style when dom-ifaces.js has them (jsdom's list is older and shorter)
  var cssIF = g.__DOM_IFACES && typeof g.__DOM_IFACES.css === "string" && !g.__BT_NO_IFACES ? g.__DOM_IFACES.css.split(",") : null;
  if (cssIF) cssIF.forEach(function (e) { if (e.charAt(e.length - 2) !== "~") styleProto[e] = ""; });
  else DATA.css.forEach(function (k) { styleProto[k] = ""; });
  function camel(s) { return String(s).replace(/^-/, "").replace(/-([a-z])/g, function (_, c) { return c.toUpperCase(); }); }
  styleProto.getPropertyValue = function (n) { var v = this[camel(n)]; return typeof v === "string" ? v : ""; };
  styleProto.getPropertyPriority = function () { return ""; };
  styleProto.setProperty = function (n, v) { this[camel(n)] = v == null ? "" : String(v); };
  styleProto.removeProperty = function (n) { var k = camel(n), old = this[k]; delete this[k]; return typeof old === "string" ? old : ""; };
  styleProto.item = function () { return ""; };
  Object.defineProperty(styleProto, "cssText", {
    get: function () { var o = [], s = this; Object.keys(s).forEach(function (k) { if (s[k] !== "") o.push(k.replace(/[A-Z]/g, function (c) { return "-" + c.toLowerCase(); }) + ": " + s[k] + ";"); }); return o.join(" "); },
    set: function () {}, configurable: true
  });
  Object.defineProperty(styleProto, "length", { get: function () { return Object.keys(this).length; }, configurable: true });
  styleProto.parentRule = null; styleProto.cssFloat = "";

  // ---- elements ----
  function makeElement(tag) {
    var T = String(tag).toUpperCase(), chain = DATA.tags[T] || ["HTMLElement", "Element", "Node", "EventTarget"];
    var el = instance(chain);
    var kids = [];
    setv(el, "Element", "tagName", T); setv(el, "Node", "nodeName", T); setv(el, "Element", "localName", T.toLowerCase()); setv(el, "Node", "nodeType", 1);
    setv(el, "Element", "namespaceURI", "http://www.w3.org/1999/xhtml"); setv(el, "Node", "ownerDocument", doc); setv(el, "Node", "isConnected", false);
    setv(el, "Node", "parentNode", null); setv(el, "Node", "parentElement", null); setv(el, "Element", "children", kids); setv(el, "Node", "childNodes", kids);
    setv(el, "HTMLElement", "style", P(T + ".style", Object.create(styleProto)));
    return el;
  }
  protoFor(["HTMLElement", "Element", "Node", "EventTarget"]);
  // ---- interface surface of a real Chrome (dom-ifaces.js) ----
  // Per challenge the program takes the own property names of the iframe window, picks about ten constructors at
  // random (plus a few fixed ones: SpeechSynthesis, SpeechSynthesisEvent, Notification, HTMLVideoElement) and lists
  // the own property names of their prototypes. The service compares what it gets with the Chrome version the
  // User-Agent claims. A window that has only the shim's own sixty interfaces, or interface lists from another
  // Chrome version than the User-Agent, fails two checks (integrity token 64 bytes; 60-61 with this block; measured
  // 2026-12-10 on the same challenges). So the iframe window exposes every constructor of that Chrome:
  //  - interfaces the shim implements keep their behaviour; their prototypes get Chrome's names in Chrome's order;
  //  - all others are built on first read from one line of text: a constructor that throws, inert members;
  //  - the second realm's own built-ins (Map, Date, ...) get Chrome's order and stand-ins for methods the engine lacks.
  var IF = g.__DOM_IFACES && typeof g.__DOM_IFACES.d === "string" && !g.__BT_NO_IFACES ? g.__DOM_IFACES : null;
  var ifAt = null, ifNames = [], ifMade = Object.create(null), ifRealm = null, hasOwn = Object.prototype.hasOwnProperty;
  var ES_BUILTIN = /^(Object|Function|Array|Number|Boolean|String|Symbol|Date|Promise|RegExp|Error|AggregateError|EvalError|RangeError|ReferenceError|SyntaxError|TypeError|URIError|SuppressedError|ArrayBuffer|SharedArrayBuffer|DataView|Map|Set|WeakMap|WeakSet|WeakRef|FinalizationRegistry|Proxy|BigInt|Iterator|DisposableStack|AsyncDisposableStack|[A-Za-z0-9]+Array)$/;
  function ifIndex() {
    if (ifAt) return;
    ifAt = Object.create(null);
    for (var d = IF.d, i = 0, e; i < d.length; i = e + 1) {
      e = d.indexOf("\n", i); if (e < 0) e = d.length;
      var nm = d.slice(i, d.indexOf("|", i)); ifAt[nm] = i; ifNames.push(nm);
    }
  }
  function ifRec(name) {
    var i = ifAt[name]; if (i === undefined) return null;
    var e = IF.d.indexOf("\n", i), f = IF.d.slice(i, e < 0 ? IF.d.length : e).split("|");
    if (f[1].charAt(0) === "=") return { alias: f[1].slice(1) };     // a second name for another constructor (webkitURL)
    return { x: f[1], t: f[2] === "" ? name : f[2] === "-" ? null : f[2], s: f[3] ? f[3].split(",") : [], p: f[4] ? f[4].split(",") : [] };
  }
  // true when the top window holds a real constructor under this name (a lazy entry is not one; reading it would build it)
  function ifHas(name) { var d = Object.getOwnPropertyDescriptor(g, name); return !!d && typeof d.value === "function"; }
  function ifName(m) { var q = m.indexOf("="); if (q >= 0) return m.slice(1, q); return m.charAt(m.length - 2) === "~" ? m.slice(1, -2) : m.slice(1); }
  // The program asks for the type of a few properties per challenge (an <img>, a style, a mouse event, window, screen,
  // history; different ones each time) and folds the answers into the key its own bytecode is decrypted with. One
  // wrong type and it stops before its checks: no integrity token (about 1 challenge in 12 before this, measured
  // 2026-12-10). So a member the shim has no implementation for answers with a value of the type Chrome has there.
  var ifObjs = typeof WeakMap === "function" ? new WeakMap() : null, ifTypes = Object.create(null), ifReady = false;
  // type code of an accessor's value on a fresh instance ("0" = null), looked up on the interface and its parents
  function ifTypeOf(cls, k) {
    for (var c = cls, r; c && (r = ifAt && ifRec(c)) && !r.alias; c = r.x) {
      var t = ifTypes[c];
      if (!t) { t = ifTypes[c] = Object.create(null); for (var i = 0; i < r.p.length; i++) { var m = r.p[i], ch = m.charAt(0); if (ch === "g" || ch === "a") t[ifName(m)] = m.charAt(m.length - 2) === "~" ? m.charAt(m.length - 1) : "0"; } }
      if (k in t) return t[k];
    }
    return "0";
  }
  // A hand-built object (screen, history, location, performance, the window itself): every member Chrome's interfaces
  // have and it lacks is added to the object with a value of Chrome's type.
  function ifComplete(o, chain) {
    for (var c = 0; c < chain.length; c++) {
      var r = ifRec(chain[c]); if (!r || r.alias) continue;
      for (var i = 0; i < r.p.length; i++) {
        var m = r.p[i], kind = m.charAt(0), n = ifName(m), q = m.indexOf("=");
        if (n === "constructor" || n in o) continue;
        var v = kind === "f" ? nat(function () {}, n) : kind === "v" ? (q < 0 ? null : JSON.parse(m.slice(q + 1))) : ifDefault(m.charAt(m.length - 2) === "~" ? m.charAt(m.length - 1) : "0", o, n);
        try { Object.defineProperty(o, n, { value: v, writable: true, configurable: true, enumerable: kind !== "f" }); } catch (e) {}
      }
    }
  }
  function ifDefault(code, self, n) {
    if (code === "s") return ""; if (code === "n") return 0; if (code === "b") return false; if (code === "u") return undefined;
    if (code !== "o" && code !== "a") return null;
    var m = ifObjs && self !== null && typeof self === "object" ? ifObjs.get(self) : null;
    if (!m) { m = {}; if (ifObjs && self !== null && typeof self === "object") ifObjs.set(self, m); }
    return m[n] || (m[n] = code === "a" ? [] : {});
  }
  function ifIsBuiltin(name) { return ifRealm ? ifRealm[name] === true : ES_BUILTIN.test(name); }
  // One member the shim has no implementation for. On the prototype itself (or no receiver) it throws like a WebIDL
  // member; on an instance it does nothing. mode: 0 new interface, 1 interface the shim implements, 2 static.
  function ifMember(o, cls, m, mode) {
    var kind = m.charAt(0), n = ifName(m), q = m.indexOf("="), code = q < 0 && m.charAt(m.length - 2) === "~" ? m.charAt(m.length - 1) : "0";
    function check(self) { if (mode !== 2 && (self === o || self === null || self === undefined)) throw illegal(); __touch("stub " + cls + "." + n); }
    if (kind === "v") Object.defineProperty(o, n, q < 0 ? { value: null, writable: true, enumerable: false, configurable: true } : { value: JSON.parse(m.slice(q + 1)), writable: false, enumerable: true, configurable: false });
    else if (kind === "f") Object.defineProperty(o, n, { value: nat(function () { check(this); }, n), writable: true, enumerable: true, configurable: true });
    else Object.defineProperty(o, n, { enumerable: true, configurable: true,
      get: nat(function () { check(this); return ifDefault(code, this, n); }, "get " + n),
      // a class the shim implements may assign the name on its instances (this.encoding = ...): keep that working
      set: kind === "a" ? nat(function () { check(this); }, "set " + n) : mode === 1 ? nat(function (v) { check(this); Object.defineProperty(this, n, { value: v, writable: true, enumerable: true, configurable: true }); }, "set " + n) : undefined });
  }
  // A name Chrome has here and the shim answers further up the prototype chain: same behaviour, Chrome's place.
  function ifForward(p, m) {
    var kind = m.charAt(0), n = ifName(m), up = Object.getPrototypeOf(p);
    if (kind === "f") Object.defineProperty(p, n, { value: nat(function () { if (this === p || this === null || this === undefined) throw illegal(); return up[n].apply(this, arguments); }, n), writable: true, enumerable: true, configurable: true });
    else Object.defineProperty(p, n, { enumerable: true, configurable: true,
      get: nat(function () { if (this === p || this === null || this === undefined) throw illegal(); return Reflect.get(up, n, this); }, "get " + n),
      set: nat(function (v) { if (this === p || this === null || this === undefined) throw illegal(); Reflect.set(up, n, v, this); }, "set " + n) });
  }
  // One member on a parent interface, two behaviours: instances of cls use mine, all others the parent's.
  function ifBoth(cls, mine, theirs, n) {
    function pick(self) { return branded(self, cls) ? mine : theirs; }
    if (typeof mine.value === "function" && typeof theirs.value === "function") return { value: nat(function () { return pick(this).value.apply(this, arguments); }, n), writable: true, enumerable: theirs.enumerable, configurable: true };
    if (!mine.get || !theirs.get) return theirs;
    return { enumerable: theirs.enumerable, configurable: true,
      get: nat(function () { return pick(this).get.call(this); }, "get " + n),
      set: mine.set || theirs.set ? nat(function (v) { var d = pick(this); if (d.set) d.set.call(this, v); }, "set " + n) : undefined };
  }
  function ifStatics(C, cls, rec) { for (var i = 0; i < rec.s.length; i++) { if (!hasOwn.call(C, ifName(rec.s[i]))) { try { ifMember(C, cls, rec.s[i], 2); } catch (e) {} } } }
  // Language built-ins of the second realm (Array, Uint8Array, Error, ...): the program lists the own property names
  // of the interfaces it samples, and these are among them. V8 answers like Chrome by itself; other engines define
  // the same members in another order and add a few of their own (QuickJS-NG: Function.prototype.fileName,
  // Error.prototype.stack, ...), which costs one check on each challenge that samples such a built-in (grade 63).
  // Each object gets Chrome's names in Chrome's order: engine-only names are removed, configurable ones are
  // re-defined in order, and where a non-configurable property is in the way (BYTES_PER_ELEMENT, prototype) the
  // order is recorded and Object.getOwnPropertyNames / Reflect.ownKeys answer with it.
  var ifOrder = typeof WeakMap === "function" ? new WeakMap() : null, ifOrderUsed = false, ifWrappedIn = typeof WeakMap === "function" ? new WeakMap() : null, ifRealms = [];
  function ifOrderNote(o, exp) { if (!ifOrder) return; ifOrder.set(o, exp); ifOrderUsed = true; ifWrapNames(g); ifRealms.forEach(ifWrapNames); }
  function ifOrderOwn(o, want, recs, cls, mode) {
    var names = Object.getOwnPropertyNames(o), have = Object.create(null), wanted = Object.create(null), i, n;
    for (i = 0; i < names.length; i++) have[names[i]] = Object.getOwnPropertyDescriptor(o, names[i]);
    for (i = 0; i < want.length; i++) wanted[want[i]] = true;
    for (i = 0; i < names.length; i++) { n = names[i]; if (!wanted[n] && have[n].configurable) { try { delete o[n]; } catch (e) {} } }
    for (i = 0; i < want.length; i++) {
      n = want[i];
      if (have[n]) { if (have[n].configurable) { try { delete o[n]; Object.defineProperty(o, n, have[n]); } catch (e) {} } }
      else if (recs[i]) { try { ifMember(o, cls, recs[i], mode); } catch (e) {} }
    }
    var now = Object.getOwnPropertyNames(o), exp = want.filter(function (x) { return hasOwn.call(o, x); });
    if (now.join("\u0001") !== exp.join("\u0001")) ifOrderNote(o, exp);
  }
  function ifAlignBuiltin(cls, rec, C) {
    var p = C.prototype;
    if (p && (typeof p === "object" || typeof p === "function")) ifOrderOwn(p, rec.p.map(ifName), rec.p, cls, 1);
    ifOrderOwn(C, ["length", "name", "prototype"].concat(rec.s.map(ifName)), [null, null, null].concat(rec.s), cls, 2);
  }
  function ifOrdered(list, o) {
    var w = o !== null && (typeof o === "object" || typeof o === "function") ? ifOrder.get(o) : undefined, have, out, i;
    if (!w) return list;
    have = Object.create(null); out = [];
    for (i = 0; i < list.length; i++) if (typeof list[i] === "string") have[list[i]] = true;
    for (i = 0; i < w.length; i++) if (have[w[i]]) out.push(w[i]);
    for (i = 0; i < list.length; i++) if (typeof list[i] !== "string") out.push(list[i]);
    return out;
  }
  // The two functions that list own names, in one realm, answering with the recorded order. Method shorthand: like
  // the built-ins they stand in for, they have no prototype property and cannot be constructed.
  function ifWrapNames(w) {
    var O = w.Object, R = w.Reflect, names, keys;
    if (!ifOrder || !O || ifWrappedIn.get(O)) return; ifWrappedIn.set(O, true);
    names = O.getOwnPropertyNames; keys = R && R.ownKeys;
    Object.defineProperty(O, "getOwnPropertyNames", { value: nat(({ getOwnPropertyNames(o) { return ifOrdered(names(o), o); } }).getOwnPropertyNames, "getOwnPropertyNames"), writable: true, enumerable: false, configurable: true });
    if (keys) Object.defineProperty(R, "ownKeys", { value: nat(({ ownKeys(o) { return ifOrdered(keys(o), o); } }).ownKeys, "ownKeys"), writable: true, enumerable: false, configurable: true });
  }
  // Gives an existing prototype Chrome's own names in Chrome's order. builtin: an engine built-in of the second realm.
  function ifAlign(cls, rec, C, builtin) {
    if (builtin && !g.__BT_OLD_BUILTIN_ALIGN) return ifAlignBuiltin(cls, rec, C);
    var p = C.prototype; if (!p || (typeof p !== "object" && typeof p !== "function")) return;
    if (!builtin && rec.x) iface(rec.x);                      // parents first: members may move up to them
    var names = Object.getOwnPropertyNames(p), have = {}, want = {}, movable = true, i, n;
    for (i = 0; i < names.length; i++) { have[names[i]] = Object.getOwnPropertyDescriptor(p, names[i]); if (!have[names[i]].configurable) movable = false; }
    if (movable) for (i = 0; i < names.length; i++) delete p[names[i]];
    for (i = 0; i < rec.p.length; i++) {
      n = ifName(rec.p[i]); want[n] = true;
      if (hasOwn.call(have, n)) { if (movable) Object.defineProperty(p, n, have[n]); }
      else if (!builtin && n in p) ifForward(p, rec.p[i]);
      else ifMember(p, cls, rec.p[i], 1);
    }
    for (i = 0; movable && i < names.length; i++) {           // names only the shim (or this engine) has
      n = names[i]; if (want[n] === true) continue;
      var target = p;
      if (!builtin) {
        var found = false;
        for (var a = rec.x, r; a && !found && (r = ifRec(a)); a = r.x) {  // Chrome keeps it on a parent interface: move it there
          for (var k = 0; k < r.p.length; k++) if (ifName(r.p[k]) === n) { found = true; break; }
          if (found) { var A = iface(a); if (A && A.prototype) target = A.prototype; }
        }
        // a name that only jsdom's surface (dom-data.js) has, such as ontouchstart or audioTracks: Chrome has none
        if (!found && DATA.classes[cls] && hasOwn.call(DATA.classes[cls], n)) continue;
      }
      if (target !== p && hasOwn.call(target, n)) {          // the parent already answers for every subclass: this class keeps its own behaviour
        try { Object.defineProperty(target, n, ifBoth(cls, have[n], Object.getOwnPropertyDescriptor(target, n), n)); } catch (e) {}
        continue;
      }
      try { Object.defineProperty(target, n, have[n]); } catch (e) { Object.defineProperty(p, n, have[n]); }
    }
    if (!builtin && rec.t && typeof Symbol === "function" && Symbol.toStringTag && !hasOwn.call(p, Symbol.toStringTag)) tag(p, rec.t);
    // A class the engine brings itself (QuickJS-NG: DOMException) whose constants cannot be moved: Chrome's names
    // first and in Chrome's order, then whatever else it has, answered through the name-list functions.
    var now = Object.getOwnPropertyNames(p), first = [], rest = [];
    for (i = 0; i < rec.p.length; i++) if (hasOwn.call(p, ifName(rec.p[i]))) first.push(ifName(rec.p[i]));
    for (i = 0; i < now.length; i++) if (want[now[i]] !== true) rest.push(now[i]);
    if (now.join("\u0001") !== first.concat(rest).join("\u0001")) ifOrderNote(p, first.concat(rest));
    ifStatics(C, cls, rec);
  }
  function iface(name) {
    if (ifMade[name]) return ifMade[name];
    var rec = ifRec(name), C;
    if (rec && rec.alias) return (ifMade[name] = iface(rec.alias));
    if (ifHas(name)) {
      C = ifMade[name] = g[name];
      if (rec && !ifIsBuiltin(name)) ifAlign(name, rec, C, false);
      return C;
    }
    if (!rec) return null;
    var parent = rec.x ? iface(rec.x) : null, p = Object.create(parent && parent.prototype ? parent.prototype : Object.prototype);
    C = ifMade[name] = nat(function () { throw new TypeError("Illegal constructor"); }, name);
    if (parent) Object.setPrototypeOf(C, parent);
    for (var i = 0; i < rec.p.length; i++) {
      if (rec.p[i] === "fconstructor") Object.defineProperty(p, "constructor", { value: C, writable: true, enumerable: false, configurable: true });
      else ifMember(p, name, rec.p[i], 0);
    }
    if (!hasOwn.call(p, "constructor")) Object.defineProperty(p, "constructor", { value: C, writable: true, enumerable: false, configurable: true });
    if (rec.t) tag(p, rec.t);
    Object.defineProperty(C, "prototype", { value: p, writable: false, enumerable: false, configurable: false });
    ifStatics(C, name, rec);
    return C;
  }
  // Fills an iframe window. real: cw is a second realm with its own built-ins.
  function ifWindow(cw, real) {
    ifIndex();
    if (!ifRealm && real) { ifRealm = Object.create(null); Object.getOwnPropertyNames(cw).forEach(function (k) { ifRealm[k] = true; }); }
    ifNames.forEach(function (nm) {
      if (hasOwn.call(cw, nm)) {
        if (real && !g.__BT_NO_IFACE_BUILTINS && typeof cw[nm] === "function" && !ifRec(nm).alias) { try { ifAlign(nm, ifRec(nm), cw[nm], true); } catch (e) { __touch("iface align failed " + nm); } }
        else if (!real && !ifIsBuiltin(nm)) iface(nm);
        return;
      }
      if (ifHas(nm)) { Object.defineProperty(cw, nm, { value: iface(nm), writable: true, configurable: true, enumerable: false }); return; }
      ifLazy(cw, nm);
    });
    if (real) { ifRealms.push(cw); if (ifOrderUsed) { ifWrapNames(cw); ifWrapNames(g); } }
  }
  // An interface nobody has asked for yet: built on first read, then an ordinary data property like in a browser.
  function ifLazy(w, nm) {
    Object.defineProperty(w, nm, { configurable: true, enumerable: false,
      get: function () { var C = iface(nm); Object.defineProperty(w, nm, { value: C, writable: true, configurable: true, enumerable: false }); return C; },
      set: function (v) { Object.defineProperty(w, nm, { value: v, writable: true, configurable: true, enumerable: false }); } });
  }
  // The top window has the same constructors (measured: one byte better on some challenges than the iframe alone).
  function ifTop() {
    ifIndex(); ifNames.forEach(function (nm) { if (!hasOwn.call(g, nm)) ifLazy(g, nm); });
    // classes the shim built while loading get Chrome's names now, not only when an iframe is created: the program
    // also asks about fresh elements, events and the document of the top window
    Object.keys(protos).forEach(function (cls) { try { iface(cls); } catch (e) { __touch("iface align failed " + cls); } });
    ifReady = true;
    ifComplete(g, ["Window", "EventTarget"]);
    if (g.screen && typeof g.screen === "object") ifComplete(g.screen, ["Screen", "EventTarget"]);
    if (g.history && typeof g.history === "object") ifComplete(g.history, ["History"]);
    if (g.location && typeof g.location === "object") { ifComplete(g.location, ["Location"]); ["assign", "reload", "replace"].forEach(function (n) { if (!(n in g.location)) g.location[n] = nat(function () {}, n); }); }
    if (g.performance && typeof g.performance === "object") ifComplete(g.performance, ["Performance", "EventTarget"]);
    // every other own property Chrome's window has (onclick, scrollX, CSS, ...), with a value of Chrome's type
    if (typeof IF.win === "string") IF.win.split(",").forEach(function (e) {
      var t = e.charAt(e.length - 2) === "~" ? e.charAt(e.length - 1) : "f", nm = t === "f" && e.charAt(e.length - 2) !== "~" ? e : e.slice(0, -2);
      if (nm in g || t === "u" || t === "X") return;
      Object.defineProperty(g, nm, { value: t === "f" ? nat(function () {}, nm) : t === "o" ? {} : ifDefault(t, null, nm), writable: true, configurable: true, enumerable: t !== "f" });
    });
  }
  function connect(n, on) {
    n.isConnected = on;
    if (n.tagName === "IFRAME") {
      if (on && !n.contentWindow) {
        // A real iframe exposes a second global with pristine built-ins. Use a real second realm when
        // the host offers one (__host_new_realm), otherwise an object carrying this realm's built-ins.
        var cw = typeof g.__host_new_realm === "function" ? g.__host_new_realm() : {};
        if (typeof g.__host_new_realm !== "function") Object.getOwnPropertyNames(g).forEach(function (k) {
          if (IF && ifAt && ifAt[k] !== undefined && !ifHas(k)) return;      // not built yet: ifWindow() gives the iframe window its own entry
          if (/^[A-Z]/.test(k) || /^(parseInt|parseFloat|isNaN|isFinite|escape|unescape|eval|decodeURI|decodeURIComponent|encodeURI|encodeURIComponent|atob|btoa|setTimeout|clearTimeout|setInterval|clearInterval)$/.test(k)) { try { cw[k] = g[k]; } catch (e) {} }
        });
        if (IF && !g.__BT_NO_IFACES) ifWindow(cw, typeof g.__host_new_realm === "function");
        // DOM interfaces are shared with the top window (their prototypes carry the accessors the program fetches)
        if (typeof g.__host_new_realm === "function") Object.getOwnPropertyNames(g).forEach(function (k) {
          if (/^[A-Z]/.test(k) && !(k in cw) && typeof g[k] === "function") { try { Object.defineProperty(cw, k, { value: g[k], writable: true, configurable: true, enumerable: false }); } catch (e) {} }
        });
        try { cw.window = cw; cw.self = cw; cw.parent = g; cw.top = g; cw.document = doc; cw.navigator = g.navigator; tag(cw, "Window"); if (cw.Function !== Function) applyNativeToString(cw.Function); if (cw.Date !== Date) patchDate(cw.Date); } catch (e) {}
        setv(n, "HTMLIFrameElement", "contentWindow", P("iframe.contentWindow", cw)); setv(n, "HTMLIFrameElement", "contentDocument", doc);
      } else if (!on) { setv(n, "HTMLIFrameElement", "contentWindow", null); setv(n, "HTMLIFrameElement", "contentDocument", null); }
    }
    for (var k = kids(n), i = 0; i < k.length; i++) connect(k[i], on);
  }
  def("Node", "appendChild", function (c) {
    __touch("Node.appendChild"); if (c.parentNode) c.parentNode.removeChild(c);
    kids(this).push(c); c.parentNode = this; c.parentElement = this.nodeType === 1 ? this : null; connect(c, this.isConnected || this === doc); return c;
  });
  def("Node", "removeChild", function (c) {
    __touch("Node.removeChild"); var i = kids(this).indexOf(c); if (i < 0) throw new Error("NotFoundError");
    kids(this).splice(i, 1); c.parentNode = null; c.parentElement = null; connect(c, false); return c;
  });
  def("Node", "insertBefore", function (c, ref) {
    if (ref === null || ref === undefined) return this.appendChild(c);
    __touch("Node.insertBefore"); if (kids(this).indexOf(ref) < 0) throw new Error("NotFoundError");
    if (c.parentNode) c.parentNode.removeChild(c);
    kids(this).splice(kids(this).indexOf(ref), 0, c); c.parentNode = this; c.parentElement = this.nodeType === 1 ? this : null; connect(c, this.isConnected || this === doc); return c;
  });
  def("Node", "contains", function (c) { for (; c; c = c.parentNode) if (c === this) return true; return false; });
  def("Node", "hasChildNodes", function () { return kids(this).length > 0; });
  def("Node", "normalize", function () {});
  def("Node", "cloneNode", function () { return makeElement(this.tagName); });
  def("Node", "getRootNode", function () { var n = this; while (n.parentNode) n = n.parentNode; return n; });
  def("Node", "compareDocumentPosition", function () { return 1; });
  def("Node", "isEqualNode", function (o) { return o === this; });
  def("Node", "isSameNode", function (o) { return o === this; });
  def("Element", "setAttribute", function (k, v) { S(this).attrs[k] = String(v); });
  def("Element", "getAttribute", function (k) { return k in S(this).attrs ? S(this).attrs[k] : null; });
  def("Element", "hasAttribute", function (k) { return k in S(this).attrs; });
  def("Element", "hasAttributes", function () { return Object.keys(S(this).attrs).length > 0; });
  def("Element", "removeAttribute", function (k) { delete S(this).attrs[k]; });
  def("Element", "getAttributeNames", function () { return Object.keys(S(this).attrs); });
  def("Element", "getAttributeNode", function (k) { return k in S(this).attrs ? { name: k, value: S(this).attrs[k], specified: true, ownerElement: this } : null; });
  def("Element", "getBoundingClientRect", function () { return { x: 0, y: 0, top: 0, left: 0, bottom: 0, right: 0, width: 0, height: 0 }; });
  def("Element", "getClientRects", function () { return []; });
  def("Element", "matches", function () { return false; });
  def("Element", "closest", function () { return null; });
  def("Element", "querySelector", function () { return null; });
  def("Element", "querySelectorAll", function () { return []; });
  def("Element", "remove", function () { if (this.parentNode) this.parentNode.removeChild(this); });
  function byTag(root, T, out) { for (var k = kids(root), i = 0; i < k.length; i++) { var c = k[i]; if (T === "*" || c.tagName === T) out.push(c); byTag(c, T, out); } return out; }
  def("Element", "getElementsByTagName", function (t) { return byTag(this, String(t).toUpperCase(), []); });
  def("Element", "getElementsByClassName", function () { return []; });
  // Listeners are real: the program sets a.onclick and calls a.click(), and expects the handler to run with a
  // synthetic PointerEvent (Chrome 158: type click, isTrusted false, bubbles, cancelable, pointerId -1, detail 0).
  function listenersOf(t, type, create) { var r = S(t); if (!r) return []; if (!r.ls) { if (!create) return []; r.ls = {}; } return r.ls[type] || (create ? (r.ls[type] = []) : []); }
  def("EventTarget", "addEventListener", function (type, fn, opts) {
    __touch("addEventListener(" + type + ")"); if (typeof fn !== "function" && !(fn && typeof fn.handleEvent === "function")) return;
    var capture = typeof opts === "boolean" ? opts : !!(opts && opts.capture), ls = listenersOf(this, String(type), true);
    for (var i = 0; i < ls.length; i++) if (ls[i].fn === fn && ls[i].capture === capture) return;
    ls.push({ fn: fn, capture: capture, once: !!(opts && typeof opts === "object" && opts.once) });
  });
  def("EventTarget", "removeEventListener", function (type, fn, opts) {
    var capture = typeof opts === "boolean" ? opts : !!(opts && opts.capture), ls = listenersOf(this, String(type), false);
    for (var i = 0; i < ls.length; i++) if (ls[i].fn === fn && ls[i].capture === capture) { ls.splice(i, 1); return; }
  });
  function dispatch(target, ev) {
    var path = [], n, i, j, st = S(ev).st;
    for (n = target; n; n = n.parentNode) path.push(n);
    st.target = target; st.srcElement = target;
    function fire(node, phase) {
      st.currentTarget = node; st.eventPhase = phase;
      var ls = listenersOf(node, st.type, false).slice(), h;
      if (phase !== 1) { try { h = node["on" + st.type]; } catch (e) { h = null; } if (typeof h === "function") { try { h.call(node, ev); } catch (e) { __touch("listener threw"); } } }
      for (j = 0; j < ls.length; j++) if ((phase === 2) || (ls[j].capture === (phase === 1))) {
        if (ls[j].once) { var arr = listenersOf(node, st.type, false), ix = arr.indexOf(ls[j]); if (ix >= 0) arr.splice(ix, 1); }
        try { typeof ls[j].fn === "function" ? ls[j].fn.call(node, ev) : ls[j].fn.handleEvent(ev); } catch (e) { __touch("listener threw"); }
      }
    }
    for (i = path.length - 1; i > 0; i--) fire(path[i], 1);
    fire(target, 2);
    if (st.bubbles) for (i = 1; i < path.length; i++) fire(path[i], 3);
    st.currentTarget = null; st.eventPhase = 0;
    return !st.defaultPrevented;
  }
  def("EventTarget", "dispatchEvent", function (ev) { __touch("dispatchEvent"); if (!S(ev)) throw new TypeError("Failed to execute 'dispatchEvent' on 'EventTarget': parameter 1 is not of type 'Event'."); return dispatch(this, ev); });
  var pointerChain = ["PointerEvent"].concat(DATA.eventChain);
  protoFor(pointerChain);
  [["Event", "isTrusted", false], ["Event", "composed", false], ["Event", "srcElement", null], ["UIEvent", "which", 0], ["UIEvent", "view", null], ["UIEvent", "detail", 0],
   ["PointerEvent", "pointerId", 0], ["PointerEvent", "pointerType", ""], ["PointerEvent", "width", 1], ["PointerEvent", "height", 1], ["PointerEvent", "pressure", 0], ["PointerEvent", "isPrimary", false]
  ].forEach(function (a) { if (!(a[1] in protos[a[0]])) defAttr(protos[a[0]], a[0], a[1], a[2]); });
  function makeEvent(chain, init) { var e = instance(chain), k, st = S(e).st; for (k in init) st[k] = init[k]; st.timeStamp = g.performance.now(); return P("event", e); }
  def("HTMLElement", "click", function () {
    __touch("HTMLElement.click");
    dispatch(this, makeEvent(pointerChain, { type: "click", bubbles: true, cancelable: true, composed: true, isTrusted: false, detail: 0, view: g, which: 1, button: 0, buttons: 0,
      pointerId: -1, pointerType: "", width: 1, height: 1, pressure: 0, isPrimary: false, clientX: 0, clientY: 0, screenX: 0, screenY: 0, pageX: 0, pageY: 0, offsetX: 0, offsetY: 0, defaultPrevented: false }));
  });
  // Layout-less sizes that still answer the program's text-measurement probe like Chrome does: an attached block
  // with text is one line high (Chrome 158: 20px for line-height 20px whether hyphens is auto or none), else 0.
  function px(v) { var m = /^(-?[0-9.]+)px$/.exec(String(v || "")); return m ? parseFloat(m[1]) : NaN; }
  function boxHeight(el) { if (!el.isConnected || !String(el.textContent || "")) return 0; var lh = px(el.style.lineHeight), fs = px(el.style.fontSize); return Math.round(lh === lh ? lh : (fs === fs ? fs : 16) * 1.2); }
  function boxWidth(el) { if (!el.isConnected) return 0; var w = String(el.style.width || ""), fs = px(el.style.fontSize), m; if (px(w) === px(w)) return Math.round(px(w)); if ((m = /^([0-9.]+)ch$/.exec(w))) return Math.round(parseFloat(m[1]) * (fs === fs ? fs : 16) * 0.55); return 0; }
  // Inline layout, as measured in Chrome 159 on the watch page (harness/js/experiments/oracle/measure-spans.js): a
  // display:inline element starts after its left margin, text advances by its width, a child's box ends before its
  // right margin; offsetLeft / offsetWidth are the rounded position / width, offsetTop 0, offsetHeight 12 (10px font),
  // clientWidth / scrollWidth 0. Only the outermost inline element at the start of its line is modelled.
  var CHAR_W = { X: 6.270833492279053, m: 8.770833969116211, " ": 2.5 };
  function textW(t) { var w = 0, i; t = String(t || ""); for (i = 0; i < t.length; i++) w += CHAR_W[t.charAt(i)] || 5.65; return w; }
  function inlineOf(n) {
    if (!n || n.nodeType !== 1 || typeof n.getAttribute !== "function") return null;
    var st = String(n.getAttribute("style") || ""), m;
    if (!/(^|;)\s*display\s*:\s*inline\s*(!important)?\s*(;|$)/.test(st)) return null;
    m = /(^|;)\s*margin\s*:\s*([0-9.]+)px/.exec(st);
    return { margin: m ? parseFloat(m[2]) : 0 };
  }
  function inlineBox(el) {
    if (!el.isConnected || !inlineOf(el)) return null;
    var top = el, pos = 0, found = null;
    while (inlineOf(top.parentNode)) top = top.parentNode;
    (function walk(n) {
      var inf = inlineOf(n) || { margin: 0 }, k = kids(n), i, L;
      pos += inf.margin; L = pos;
      for (i = 0; i < k.length; i++) { if (k[i].nodeType === 3) pos += textW(k[i].data); else if (k[i].nodeType === 1) walk(k[i]); }
      if (n === el) found = { left: L, width: pos - L };
      pos += inf.margin;
    })(top);
    return found;
  }
  ["offsetLeft", "offsetTop"].forEach(function (k) { Object.defineProperty(protos.HTMLElement, k, { get: nat(function () { if (!branded(this, "HTMLElement")) throw illegal(); var b = k === "offsetLeft" && inlineBox(this); return b ? Math.round(b.left) : 0; }, "get " + k), enumerable: true, configurable: true }); });
  ["offsetHeight", "clientHeight", "scrollHeight"].forEach(function (k) { Object.defineProperty(protos.HTMLElement, k, { get: nat(function () { if (!branded(this, "HTMLElement")) throw illegal(); if (inlineBox(this)) return k === "offsetHeight" ? 12 : 0; return boxHeight(this); }, "get " + k), enumerable: true, configurable: true }); });
  ["offsetWidth", "clientWidth", "scrollWidth"].forEach(function (k) { Object.defineProperty(protos.HTMLElement, k, { get: nat(function () { if (!branded(this, "HTMLElement")) throw illegal(); var b = inlineBox(this); if (b) return k === "offsetWidth" ? Math.round(b.width) : 0; return boxWidth(this); }, "get " + k), enumerable: true, configurable: true }); });

  // ---- events ----
  var evProto = protoFor(DATA.eventChain);
  def("Event", "initEvent", function (type, b, c) { this.type = String(type); this.bubbles = !!b; this.cancelable = !!c; });
  def("Event", "preventDefault", function () { if (this.cancelable) this.defaultPrevented = true; });
  def("Event", "stopPropagation", function () {}); def("Event", "stopImmediatePropagation", function () {});
  def("Event", "composedPath", function () { return []; });
  def("UIEvent", "initUIEvent", function (type, b, c) { this.type = String(type); this.bubbles = !!b; this.cancelable = !!c; });
  def("MouseEvent", "initMouseEvent", function (type, b, c) { this.type = String(type); this.bubbles = !!b; this.cancelable = !!c; });
  def("MouseEvent", "getModifierState", function () { return false; });

  // ---- document ----
  var docChain = ["HTMLDocument"].concat(DATA.documentChain), doc = instance(docChain), docKids = [];
  function dset(k, v) { setv(doc, k in protos.Node ? "Node" : "Document", k, v); }
  dset("textContent", null);
  [["Node", "firstChild", "childNodes", 0], ["Node", "lastChild", "childNodes", 1], ["Element", "firstElementChild", "children", 0], ["Element", "lastElementChild", "children", 1], ["Document", "firstElementChild", "children", 0], ["Document", "lastElementChild", "children", 1]].forEach(function (d) {
    if (!protos[d[0]]) return;
    Object.defineProperty(protos[d[0]], d[1], { enumerable: true, configurable: true, get: nat(function () { var r = S(this); if (!r) throw illegal(); var k = r.st[d[2]]; if (k && d[2] === "children") k = elemsOf(k); return k && k.length ? k[d[3] ? k.length - 1 : 0] : null; }, "get " + d[1]) });
  });
  dset("nodeType", 9); dset("nodeName", "#document"); dset("children", docKids); dset("childNodes", docKids); dset("parentNode", null);
  dset("ownerDocument", null); dset("isConnected", true); dset("readyState", "complete");
  // The page presents itself as a background tab: document.hidden = true, visibilityState "hidden", no focus, and
  // requestAnimationFrame callbacks never run (see shim.js). That is the state of the Chrome reference run that gets
  // a clean integrity token, and it keeps the program away from its frame-timing probes: with a "visible" page it
  // measures requestAnimationFrame cadence, which a timer-driven host fails (measured 2026-12-08: visible = 3+ penalty
  // flags and media servers answer ATTESTATION_PENDING; hidden = 2 flags and they answer OK).
  dset("hidden", !g.__BT_VISIBLE); dset("visibilityState", g.__BT_VISIBLE ? "visible" : "hidden"); dset("webkitHidden", !g.__BT_VISIBLE); dset("webkitVisibilityState", g.__BT_VISIBLE ? "visible" : "hidden");
  def("Document", "createElement", function (tag) { __touch("document.createElement(" + tag + ")"); return P("<" + tag + ">", makeElement(tag)); });
  def("Document", "createElementNS", function (ns, tag) { return doc.createElement(tag); });
  def("Document", "createTextNode", function (t) { return { nodeType: 3, nodeName: "#text", data: String(t), textContent: String(t), parentNode: null, children: [], ownerDocument: doc }; });
  def("Document", "createDocumentFragment", function () { var f = makeElement("div"); setv(f, "Node", "nodeType", 11); setv(f, "Node", "nodeName", "#document-fragment"); return f; });
  def("Document", "createEvent", function (kind) { __touch("document.createEvent(" + kind + ")"); var e = instance(DATA.eventChain); S(e).st.timeStamp = g.performance.now(); return P("Event", e); });
  def("Document", "getElementById", function () { return null; });
  def("Document", "getElementsByTagName", function (t) { return byTag(doc, String(t).toUpperCase(), []); });
  def("Document", "getElementsByClassName", function () { return []; }); def("Document", "getElementsByName", function () { return []; });
  def("Document", "querySelector", function () { return null; }); def("Document", "querySelectorAll", function () { return []; });
  def("Document", "hasFocus", function () { return !!g.__BT_VISIBLE; });
  var htmlEl = makeElement("html"), headEl = makeElement("head"), bodyEl = makeElement("body");
  dset("documentElement", htmlEl); dset("head", headEl); dset("body", bodyEl);
  docKids.push(htmlEl); setv(htmlEl, "Node", "parentNode", doc); setv(htmlEl, "Node", "isConnected", true);
  htmlEl.appendChild(headEl); htmlEl.appendChild(bodyEl);
  dset("location", g.location); dset("defaultView", g); dset("scripts", []); dset("currentScript", null); dset("activeElement", bodyEl);
  g.document = P("document", doc);

  // ---- navigator / window bits ----
  var nav = instance(DATA.navChain);
  // Browser identity. The attestation server compares the snapshot's navigator.userAgent with the User-Agent header of
  // the att/log request: a mismatch downgrades the integrity token (measured 2026-12-08). The host must send this
  // exact string as User-Agent; it can override it by defining __BT_UA before this file is loaded.
  // It must be the Chrome version dom-ifaces.js was taken from: the service checks the interface lists against it.
  var UA = g.__BT_UA || (IF && IF.ua) || "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36";
  // Chrome's fixed PDF plugin list (5 plugins, 2 MIME types since Chrome 94); an empty list is a classic bot marker.
  var plugins = tag([], "PluginArray"), mimeTypes = tag([], "MimeTypeArray");
  ["application/pdf", "text/pdf"].forEach(function (t) { var m = tag({ type: t, suffixes: "pdf", description: "Portable Document Format" }, "MimeType"); mimeTypes.push(m); mimeTypes[t] = m; });
  ["PDF Viewer", "Chrome PDF Viewer", "Chromium PDF Viewer", "Microsoft Edge PDF Viewer", "WebKit built-in PDF"].forEach(function (n) {
    var pl = tag({ name: n, filename: "internal-pdf-viewer", description: "Portable Document Format", length: 2, 0: mimeTypes[0], 1: mimeTypes[1] }, "Plugin"); plugins.push(pl); plugins[n] = pl; });
  mimeTypes.forEach(function (m) { m.enabledPlugin = plugins[0]; });
  plugins.item = function (i) { return this[i] || null; }; plugins.namedItem = function (n) { return this[n] || null; }; plugins.refresh = function () {};
  mimeTypes.item = function (i) { return this[i] || null; }; mimeTypes.namedItem = function (n) { return this[n] || null; };
  // PluginArray and MimeTypeArray are list objects, not Arrays (the program tells the two apart)
  function unArray(a, name) { var o = tag({}, name); Object.keys(a).forEach(function (k) { o[k] = a[k]; }); Object.defineProperty(o, "length", { value: a.length, writable: false, enumerable: false, configurable: true }); return o; }
  plugins = unArray(plugins, "PluginArray"); mimeTypes = unArray(mimeTypes, "MimeTypeArray");
  var navExtra = { userAgent: UA, appVersion: UA.replace(/^Mozilla./, ""), platform: "Win32", vendor: "Google Inc.", webdriver: false, maxTouchPoints: 0,
    doNotTrack: null, deviceMemory: 8, hardwareConcurrency: 8, pdfViewerEnabled: true, languages: ["en-US", "en"], language: "en-US", plugins: plugins, mimeTypes: mimeTypes };
  Object.keys(navExtra).forEach(function (k) { defAttr(protos.Navigator, "Navigator", k, navExtra[k]); });
  // Chromium-only attribute the program reads straight off the prototype, expecting the accessor to throw.
  defAttr(protoFor(DATA.tags.A), "HTMLAnchorElement", "hrefTranslate", "");
  // navigator.permissions: the program calls query() in a way that throws in Chrome too; mirror the browser's error.
  var perms = Object.create({ query: function () { __touch("permissions.query"); throw new TypeError("Failed to execute 'query' on 'Permissions': Illegal invocation"); } });
  defAttr(protos.Navigator, "Navigator", "permissions", perms);
  g.navigator = P("navigator", nav);
  Object.keys(DATA.tags).forEach(function (t) { protoFor(DATA.tags[t]); });      // every interface exists up front (iframe window copies them)
  g.Image = function Image() { __touch("new Image"); return makeElement("img"); }; g.Image.prototype = protos.HTMLImageElement;
  g.IntersectionObserver = function IntersectionObserver(cb, opts) { __touch("new IntersectionObserver"); this.root = null; this.rootMargin = "0px 0px 0px 0px"; this.thresholds = [0]; };
  g.IntersectionObserver.prototype = { constructor: g.IntersectionObserver, observe: function () { __touch("IntersectionObserver.observe"); }, unobserve: function () {}, disconnect: function () {}, takeRecords: function () { return []; } };
  // Media queries of a desktop with a mouse (Chrome 158 on Windows: any-pointer:fine true, any-pointer:coarse false).
  var MEDIA = { "any-pointer": "fine", "pointer": "fine", "hover": "hover", "any-hover": "hover", "prefers-color-scheme": "light", "prefers-reduced-motion": "no-preference", "display-mode": "browser", "orientation": "landscape", "color-gamut": "srgb", "forced-colors": "none", "prefers-contrast": "no-preference" };
  g.matchMedia = nat(function (q) {
    __touch("matchMedia(" + q + ")");
    var m = /^\s*\(\s*([a-z-]+)\s*:\s*([a-z-]+)\s*\)\s*$/.exec(String(q)), hit = !!m && MEDIA[m[1]] === m[2];
    return tag({ matches: hit, media: String(q), onchange: null, addListener: function () {}, removeListener: function () {}, addEventListener: function () {}, removeEventListener: function () {}, dispatchEvent: function () { return true; } }, "MediaQueryList");
  }, "matchMedia");
  g.addEventListener = function (type) { __touch("window.addEventListener(" + type + ")"); };
  g.removeEventListener = function () {};
  g.dispatchEvent = function () { return true; };
  g.getComputedStyle = function (el) { __touch("getComputedStyle"); return el.style; };
  g.innerWidth = 1024; g.innerHeight = 768; g.outerWidth = 1024; g.outerHeight = 768; g.devicePixelRatio = 1;
  g.screen = { width: 1024, height: 768, availWidth: 1024, availHeight: 768, colorDepth: 24, pixelDepth: 24 };
  g.parent = g; g.top = g; g.frames = g; g.length = 0; g.name = "";
  // window.chrome: the program calls chrome.csi() and checks pageT (an integer in Chrome 158). Its absence alone
  // costs a 3-byte flag in the integrity token (measured in Chrome with window.chrome removed, 2026-12-08).
  // chrome.csi()/loadTimes() are consistent with the performance clock: startE is the navigation start
  // (performance.timeOrigin) and pageT the time since then (performance.now()).
  var navStart = Math.floor(g.performance && g.performance.timeOrigin || Date.now());
  g.chrome = {
    loadTimes: nat(function () { var t = navStart / 1000; return { requestTime: t, startLoadTime: t, commitLoadTime: t + 0.35, finishDocumentLoadTime: t + 0.9, finishLoadTime: t + 1.2, firstPaintTime: t + 0.6, firstPaintAfterLoadTime: 0, navigationType: "Other", wasFetchedViaSpdy: true, wasNpnNegotiated: true, npnNegotiatedProtocol: "h2", wasAlternateProtocolAvailable: false, connectionInfo: "h2" }; }, ""),
    csi: nat(function () { return { startE: navStart, onloadT: navStart + Math.min(1200, Math.floor(g.performance.now())), pageT: Math.round(g.performance.now() * 1000) / 1000 + 0.0004, tran: 15 }; }, ""),
    app: { isInstalled: false, InstallState: { DISABLED: "disabled", INSTALLED: "installed", NOT_INSTALLED: "not_installed" }, RunningState: { CANNOT_RUN: "cannot_run", READY_TO_RUN: "ready_to_run", RUNNING: "running" } }
  };
  g.screen.availLeft = 0; g.screen.availTop = 0;
  ["menubar", "toolbar", "locationbar", "statusbar", "personalbar", "scrollbars"].forEach(function (k) { g[k] = tag({ visible: true }, "BarProp"); });
  if (!g.history) g.history = tag({ length: 2, scrollRestoration: "auto", state: null, back: function () {}, forward: function () {}, go: function () {}, pushState: function () {}, replaceState: function () {} }, "History");
  if (g.location && typeof g.location === "object" && !g.location.ancestorOrigins) g.location.ancestorOrigins = tag({ length: 0, item: function () { return null; }, contains: function () { return false; } }, "DOMStringList");
  if (g.performance && typeof g.performance === "object" && !g.performance.memory) g.performance.memory = tag({ jsHeapSizeLimit: 4294705152, totalJSHeapSize: 38500000, usedJSHeapSize: 31200000 }, "MemoryInfo");
  defAttr(protos.Navigator, "Navigator", "connection", tag({ effectiveType: "4g", rtt: 50, downlink: 10, saveData: false, onchange: null }, "NetworkInformation"));
  defAttr(protos.Navigator, "Navigator", "userActivation", tag({ hasBeenActive: false, isActive: false }, "UserActivation"));
  g.isSecureContext = true; g.opener = null;
  ["InputEvent", "KeyboardEvent", "WheelEvent", "TouchEvent", "FocusEvent"].forEach(function (n) { protoFor([n, "UIEvent", "Event"]); });
  // every script function standing in for a window/document built-in prints as native
  ["createElement", "createElementNS", "createTextNode", "createDocumentFragment", "createEvent", "getElementById", "getElementsByTagName", "getElementsByClassName", "getElementsByName", "querySelector", "querySelectorAll", "hasFocus"].forEach(function (k) { if (typeof doc[k] === "function" && !nativeNames.has(doc[k])) nat(doc[k], k); });
  Object.getOwnPropertyNames(g).forEach(function (k) {
    var v; try { v = g[k]; } catch (e) { return; }
    if (typeof v === "function" && !/^(__|yt|bg_|att_)/.test(k) && !nativeNames.has(v) && !/\[native code\]/.test(Function.prototype.toString.call(v))) nat(v, k);
  });
  // The page the challenge came from. The program reads document.URL and location.hostname/pathname next to
  // yt.config_.EVENT_ID; the host must call this with the watch-page URL it fetched the challenge from.
  g.__bt_set_url = function (url) {
    var m = /^(https?:)\/\/([^\/?#]+)([^?#]*)(\?[^#]*)?(#.*)?$/.exec(String(url)); if (!m) return false;
    var L = g.location; L.href = String(url); L.protocol = m[1]; L.host = m[2]; L.hostname = m[2].replace(/:\d+$/, ""); L.port = ""; L.pathname = m[3] || "/"; L.search = m[4] || ""; L.hash = m[5] || ""; L.origin = m[1] + "//" + m[2];
    g.origin = L.origin; dset("URL", L.href); dset("documentURI", L.href); dset("baseURI", L.href); dset("domain", L.hostname); dset("referrer", L.origin + "/");
    return true;
  };
  tag(g.screen, "Screen"); tag(styleProto, "CSSStyleDeclaration"); tag(perms, "Permissions"); tag(g.IntersectionObserver.prototype, "IntersectionObserver");
  if (g.location && typeof g.location === "object") tag(g.location, "Location");
  if (g.performance && typeof g.performance === "object") tag(g.performance, "Performance");
  try { tag(g, "Window"); } catch (e) {}

  // last: nothing above may read a global by name after this without building the interface behind it
  if (IF && !g.__BT_NO_IFACES_TOP) ifTop();
})(globalThis);
