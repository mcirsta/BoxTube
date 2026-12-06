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
    return new Proxy(o, { get: function (t, k) { if (typeof k === "string" && !(k in t)) __touch("MISSING " + name + "." + k); return t[k]; } });
  }
  function noop(name) { return function () { __touch("noop " + name); return null; }; }
  function protoFor(chain) {       // chain: most-derived first, e.g. [HTMLImageElement, HTMLElement, Element, Node, EventTarget]
    var parent = Object.prototype;
    for (var i = chain.length - 1; i >= 0; i--) {
      var cls = chain[i];
      if (!protos[cls]) {
        var p = Object.create(parent), defs = DATA.classes[cls] || {};
        for (var k in defs) p[k] = defs[k] === "f" ? noop(cls + "." + k) : defs[k];
        var C = function () { throw new TypeError("Illegal constructor"); };
        C.prototype = p; p.constructor = C; g[cls] = g[cls] || C; protos[cls] = p;
      }
      parent = protos[cls];
    }
    return parent;
  }
  function def(cls, k, fn) { protos[cls][k] = fn; }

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
    var el = Object.create(protoFor(chain));
    el.tagName = T; el.nodeName = T; el.localName = T.toLowerCase(); el.nodeType = 1;
    el.namespaceURI = "http://www.w3.org/1999/xhtml"; el.ownerDocument = doc; el.isConnected = false;
    el.parentNode = null; el.parentElement = null; el.children = []; el.childNodes = el.children; el._attrs = {};
    el.style = P(T + ".style", Object.create(styleProto));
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
        try { cw.window = cw; cw.self = cw; cw.parent = g; cw.top = g; cw.document = doc; } catch (e) {}
        n.contentWindow = P("iframe.contentWindow", cw); n.contentDocument = doc;
      } else if (!on) { n.contentWindow = null; n.contentDocument = null; }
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
  def("Element", "setAttribute", function (k, v) { this._attrs[k] = String(v); });
  def("Element", "getAttribute", function (k) { return k in this._attrs ? this._attrs[k] : null; });
  def("Element", "hasAttribute", function (k) { return k in this._attrs; });
  def("Element", "hasAttributes", function () { return Object.keys(this._attrs).length > 0; });
  def("Element", "removeAttribute", function (k) { delete this._attrs[k]; });
  def("Element", "getAttributeNames", function () { return Object.keys(this._attrs); });
  def("Element", "getAttributeNode", function (k) { return k in this._attrs ? { name: k, value: this._attrs[k], specified: true, ownerElement: this } : null; });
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
  var listeners = [];
  def("EventTarget", "addEventListener", function (type) { __touch("addEventListener(" + type + ")"); listeners.push(type); });
  def("EventTarget", "removeEventListener", function () {});
  def("EventTarget", "dispatchEvent", function () { __touch("dispatchEvent"); return true; });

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
  var doc = Object.create(protoFor(DATA.documentChain));
  doc.nodeType = 9; doc.nodeName = "#document"; doc.children = []; doc.childNodes = doc.children; doc.parentNode = null;
  doc.ownerDocument = null; doc.isConnected = true; doc.readyState = "complete";
  doc.createElement = function (tag) { __touch("document.createElement(" + tag + ")"); return P("<" + tag + ">", makeElement(tag)); };
  doc.createElementNS = function (ns, tag) { return doc.createElement(tag); };
  doc.createTextNode = function (t) { return { nodeType: 3, nodeName: "#text", data: String(t), textContent: String(t), parentNode: null, children: [], ownerDocument: doc }; };
  doc.createDocumentFragment = function () { var f = makeElement("div"); f.nodeType = 11; f.nodeName = "#document-fragment"; return f; };
  doc.createEvent = function (kind) { __touch("document.createEvent(" + kind + ")"); var e = Object.create(evProto); e.timeStamp = g.performance.now(); return P("Event", e); };
  doc.getElementById = function () { return null; };
  doc.getElementsByTagName = function (t) { return byTag(doc, String(t).toUpperCase(), []); };
  doc.getElementsByClassName = function () { return []; }; doc.getElementsByName = function () { return []; };
  doc.querySelector = function () { return null; }; doc.querySelectorAll = function () { return []; };
  doc.hasFocus = function () { return true; };
  doc.documentElement = makeElement("html"); doc.head = makeElement("head"); doc.body = makeElement("body");
  doc.children.push(doc.documentElement); doc.documentElement.parentNode = doc; doc.documentElement.isConnected = true;
  doc.documentElement.appendChild(doc.head); doc.documentElement.appendChild(doc.body);
  doc.location = g.location; doc.defaultView = g; doc.scripts = []; doc.currentScript = null; doc.activeElement = doc.body;
  g.document = P("document", doc);

  // ---- navigator / window bits ----
  var nav = Object.create(protoFor(DATA.navChain));
  nav.languages = ["en-US", "en"]; nav.plugins = []; nav.mimeTypes = [];
  nav.javaEnabled = function () { return false; };
  g.navigator = P("navigator", nav);
  g.addEventListener = function (type) { __touch("window.addEventListener(" + type + ")"); };
  g.removeEventListener = function () {};
  g.dispatchEvent = function () { return true; };
  g.getComputedStyle = function (el) { __touch("getComputedStyle"); return el.style; };
  g.innerWidth = 1024; g.innerHeight = 768; g.outerWidth = 1024; g.outerHeight = 768; g.devicePixelRatio = 1;
  g.screen = { width: 1024, height: 768, availWidth: 1024, availHeight: 768, colorDepth: 24, pixelDepth: 24 };
  g.parent = g; g.top = g; g.frames = g; g.length = 0; g.name = "";
})(globalThis);
