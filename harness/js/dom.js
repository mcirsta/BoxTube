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
  function defAttr(p, cls, k, dflt) {
    Object.defineProperty(p, k, { enumerable: true, configurable: true,
      get: nat(function () { var r = S(this); if (!r || r.b[cls] !== true) throw illegal(); return k in r.st ? r.st[k] : dflt; }, "get " + k),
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
  DATA.css.forEach(function (k) { styleProto[k] = ""; });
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
  function connect(n, on) {
    n.isConnected = on;
    if (n.tagName === "IFRAME") {
      if (on && !n.contentWindow) {
        // A real iframe exposes a second global with pristine built-ins. Use a real second realm when
        // the host offers one (__host_new_realm), otherwise an object carrying this realm's built-ins.
        var cw = typeof g.__host_new_realm === "function" ? g.__host_new_realm() : {};
        if (typeof g.__host_new_realm !== "function") Object.getOwnPropertyNames(g).forEach(function (k) {
          if (/^[A-Z]/.test(k) || /^(parseInt|parseFloat|isNaN|isFinite|escape|unescape|eval|decodeURI|decodeURIComponent|encodeURI|encodeURIComponent|atob|btoa|setTimeout|clearTimeout|setInterval|clearInterval)$/.test(k)) { try { cw[k] = g[k]; } catch (e) {} }
        });
        // DOM interfaces are shared with the top window (their prototypes carry the accessors the program fetches)
        if (typeof g.__host_new_realm === "function") Object.getOwnPropertyNames(g).forEach(function (k) {
          if (/^[A-Z]/.test(k) && !(k in cw) && typeof g[k] === "function") { try { Object.defineProperty(cw, k, { value: g[k], writable: true, configurable: true, enumerable: false }); } catch (e) {} }
        });
        try { cw.window = cw; cw.self = cw; cw.parent = g; cw.top = g; cw.document = doc; cw.navigator = g.navigator; tag(cw, "Window"); if (cw.Function !== Function) applyNativeToString(cw.Function); if (cw.Date !== Date) patchDate(cw.Date); } catch (e) {}
        setv(n, "HTMLIFrameElement", "contentWindow", P("iframe.contentWindow", cw)); setv(n, "HTMLIFrameElement", "contentDocument", doc);
      } else if (!on) { setv(n, "HTMLIFrameElement", "contentWindow", null); setv(n, "HTMLIFrameElement", "contentDocument", null); }
    }
    for (var i = 0; i < n.children.length; i++) connect(n.children[i], on);
  }
  def("Node", "appendChild", function (c) {
    __touch("Node.appendChild"); if (c.parentNode) c.parentNode.removeChild(c);
    this.children.push(c); c.parentNode = this; c.parentElement = this.nodeType === 1 ? this : null; connect(c, this.isConnected || this === doc); return c;
  });
  def("Node", "removeChild", function (c) {
    __touch("Node.removeChild"); var i = this.children.indexOf(c); if (i < 0) throw new Error("NotFoundError");
    this.children.splice(i, 1); c.parentNode = null; c.parentElement = null; connect(c, false); return c;
  });
  def("Node", "insertBefore", function (c) { return this.appendChild(c); });
  def("Node", "contains", function (c) { for (; c; c = c.parentNode) if (c === this) return true; return false; });
  def("Node", "hasChildNodes", function () { return this.children.length > 0; });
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
  function byTag(root, T, out) { for (var i = 0; i < root.children.length; i++) { var c = root.children[i]; if (T === "*" || c.tagName === T) out.push(c); byTag(c, T, out); } return out; }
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
  ["offsetHeight", "clientHeight", "scrollHeight"].forEach(function (k) { Object.defineProperty(protos.HTMLElement, k, { get: nat(function () { if (!branded(this, "HTMLElement")) throw illegal(); return boxHeight(this); }, "get " + k), enumerable: true, configurable: true }); });
  ["offsetWidth", "clientWidth", "scrollWidth"].forEach(function (k) { Object.defineProperty(protos.HTMLElement, k, { get: nat(function () { if (!branded(this, "HTMLElement")) throw illegal(); return boxWidth(this); }, "get " + k), enumerable: true, configurable: true }); });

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
  var UA = g.__BT_UA || "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";
  // Chrome's fixed PDF plugin list (5 plugins, 2 MIME types since Chrome 94); an empty list is a classic bot marker.
  var plugins = tag([], "PluginArray"), mimeTypes = tag([], "MimeTypeArray");
  ["application/pdf", "text/pdf"].forEach(function (t) { var m = tag({ type: t, suffixes: "pdf", description: "Portable Document Format" }, "MimeType"); mimeTypes.push(m); mimeTypes[t] = m; });
  ["PDF Viewer", "Chrome PDF Viewer", "Chromium PDF Viewer", "Microsoft Edge PDF Viewer", "WebKit built-in PDF"].forEach(function (n) {
    var pl = tag({ name: n, filename: "internal-pdf-viewer", description: "Portable Document Format", length: 2, 0: mimeTypes[0], 1: mimeTypes[1] }, "Plugin"); plugins.push(pl); plugins[n] = pl; });
  mimeTypes.forEach(function (m) { m.enabledPlugin = plugins[0]; });
  plugins.item = function (i) { return this[i] || null; }; plugins.namedItem = function (n) { return this[n] || null; }; plugins.refresh = function () {};
  mimeTypes.item = function (i) { return this[i] || null; }; mimeTypes.namedItem = function (n) { return this[n] || null; };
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

})(globalThis);
