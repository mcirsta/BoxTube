// Host environment shim shared by every engine (and by the Node reference, inside a bare vm context).
// It assumes ONLY ECMAScript built-ins plus these native host functions:
//   __host_log(string)            write a line to the harness log
//   __host_now()                  monotonic milliseconds (number)
//   __host_random()               optional; uniform [0,1) from the OS; falls back to Math.random
// Everything else a browser would provide (timers, base64, text codecs, DOM stubs) is defined here in
// plain JS so behaviour is identical across engines. Timers are driven by the native loop calling
// __timers_run(), which runs due callbacks and returns ms until the next timer (-1 if none).
(function (g) {
  "use strict";
  g.window = g;
  g.self = g;
  g.globalThis = g;

  // ---- access log (inventory of host APIs the scripts touch) ----
  var touched = Object.create(null);
  g.__touch = function (name) { touched[name] = (touched[name] || 0) + 1; };
  g.__touched = function () { return JSON.stringify(touched); };

  // ---- console ----
  function fmt(args) {
    var out = [];
    for (var i = 0; i < args.length; i++) {
      var a = args[i];
      try { out.push(typeof a === "string" ? a : a instanceof Error ? a.name + ": " + a.message + "\n" + a.stack : JSON.stringify(a)); }
      catch (e) { out.push(String(a)); }
    }
    return out.join(" ");
  }
  var con = {};
  ["log", "info", "warn", "error", "debug", "trace"].forEach(function (k) {
    con[k] = function () { __host_log("[" + k + "] " + fmt(arguments)); };
  });
  g.console = con;

  // ---- timers ----
  var timers = [], nextId = 1;
  function addTimer(fn, ms, repeat, args) {
    g.__touch(repeat ? "setInterval" : "setTimeout");
    if (typeof fn !== "function") { var src = String(fn); fn = function () { (0, eval)(src); }; }
    var id = nextId++;
    ms = +ms || 0; if (ms < 0) ms = 0;
    timers.push({ id: id, at: __host_now() + ms, fn: fn, every: repeat ? Math.max(ms, 1) : 0, args: args });
    return id;
  }
  function delTimer(id) {
    for (var i = 0; i < timers.length; i++) if (timers[i].id === id) { timers.splice(i, 1); return; }
  }
  g.setTimeout = function (fn, ms) { return addTimer(fn, ms, false, Array.prototype.slice.call(arguments, 2)); };
  g.setInterval = function (fn, ms) { return addTimer(fn, ms, true, Array.prototype.slice.call(arguments, 2)); };
  g.clearTimeout = g.clearInterval = delTimer;
  g.setImmediate = function (fn) { return addTimer(fn, 0, false, Array.prototype.slice.call(arguments, 1)); };
  // A hidden page (document.hidden, the default of dom.js) gets no animation frames, as in a browser's background tab.
  var rafSeq = 0;
  g.requestAnimationFrame = function (fn) { g.__touch("requestAnimationFrame"); if (g.document && g.document.hidden) return ++rafSeq + 1000000; return addTimer(function () { fn(g.performance.now()); }, 16, false, []); };
  g.cancelAnimationFrame = delTimer;
  g.requestIdleCallback = function (fn) { g.__touch("requestIdleCallback"); return addTimer(function () { fn({ didTimeout: false, timeRemaining: function () { return 10; } }); }, 1, false, []); };
  g.queueMicrotask = g.queueMicrotask || function (fn) { Promise.resolve().then(fn); };
  g.__timers_run = function () {
    var now = __host_now(), ran = 0;
    for (;;) {
      var best = -1;
      for (var i = 0; i < timers.length; i++)
        if (timers[i].at <= now && (best < 0 || timers[i].at < timers[best].at)) best = i;
      if (best < 0 || ran > 1000) break;
      var t = timers[best];
      if (t.every) t.at = now + t.every; else timers.splice(best, 1);
      ran++;
      try { t.fn.apply(g, t.args); } catch (e) { __host_log("[timer error] " + (e && e.stack || e)); }
    }
    if (!timers.length) return -1;
    var next = Infinity;
    for (var j = 0; j < timers.length; j++) if (timers[j].at < next) next = timers[j].at;
    return Math.max(0, next - __host_now());
  };
  g.__timers_pending = function () { return timers.length; };
  g.__timers_clear = function () { timers.length = 0; };

  // ---- time ----
  var t0 = __host_now();
  g.performance = {
    now: function () { return __host_now() - t0; },
    timeOrigin: Date.now(),
    mark: function () {}, measure: function () {},
    getEntriesByType: function () { return []; }, getEntriesByName: function () { return []; },
    timing: { navigationStart: Date.now() }
  };

  // ---- base64 ----
  var B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  var B64R = {}; for (var bi = 0; bi < 64; bi++) B64R[B64.charAt(bi)] = bi;
  g.btoa = function (s) {
    s = String(s); var o = "", i = 0, n = s.length;
    while (i < n) {
      var a = s.charCodeAt(i++), b = i < n ? s.charCodeAt(i++) : NaN, c = i < n ? s.charCodeAt(i++) : NaN;
      if (a > 255 || b > 255 || c > 255) throw new Error("InvalidCharacterError");
      o += B64.charAt(a >> 2) + B64.charAt(((a & 3) << 4) | (b >> 4 || 0)) +
        (isNaN(b) ? "=" : B64.charAt(((b & 15) << 2) | (c >> 6 || 0))) + (isNaN(c) ? "=" : B64.charAt(c & 63));
    }
    return o;
  };
  g.atob = function (s) {
    s = String(s).replace(/[\t\n\f\r ]/g, "");
    if (s.length % 4 === 0) s = s.replace(/==?$/, "");
    if (s.length % 4 === 1 || /[^A-Za-z0-9+/]/.test(s)) throw new Error("InvalidCharacterError");
    var o = "", buf = 0, bits = 0;
    for (var i = 0; i < s.length; i++) {
      buf = (buf << 6) | B64R[s.charAt(i)]; bits += 6;
      if (bits >= 8) { bits -= 8; o += String.fromCharCode((buf >> bits) & 255); }
    }
    return o;
  };

  // ---- text codecs (UTF-8 only) ----
  if (typeof g.TextEncoder === "undefined") {
    g.TextEncoder = function TextEncoder() { this.encoding = "utf-8"; };
    g.TextEncoder.prototype.encode = function (s) {
      s = s === undefined ? "" : String(s); var out = [], i = 0;
      while (i < s.length) {
        var c = s.charCodeAt(i++);
        if (c >= 0xd800 && c < 0xdc00 && i < s.length) {
          var d = s.charCodeAt(i);
          if (d >= 0xdc00 && d < 0xe000) { c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00); i++; } else c = 0xfffd;
        } else if (c >= 0xd800 && c < 0xe000) c = 0xfffd;
        if (c < 0x80) out.push(c);
        else if (c < 0x800) out.push(0xc0 | (c >> 6), 0x80 | (c & 63));
        else if (c < 0x10000) out.push(0xe0 | (c >> 12), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
        else out.push(0xf0 | (c >> 18), 0x80 | ((c >> 12) & 63), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
      }
      return new Uint8Array(out);
    };
  }
  if (typeof g.TextDecoder === "undefined") {
    g.TextDecoder = function TextDecoder(label) { this.encoding = (label || "utf-8").toLowerCase(); };
    g.TextDecoder.prototype.decode = function (input) {
      if (input === undefined) return "";
      var b = input instanceof Uint8Array ? input : new Uint8Array(input.buffer || input, input.byteOffset || 0, input.byteLength);
      var s = "", i = 0, n = b.length, chunk = [];
      while (i < n) {
        var c = b[i++], cp;
        if (c < 0x80) cp = c;
        else if (c >= 0xc2 && c < 0xe0 && i < n) cp = ((c & 31) << 6) | (b[i++] & 63);
        else if (c >= 0xe0 && c < 0xf0 && i + 1 < n) { cp = ((c & 15) << 12) | ((b[i] & 63) << 6) | (b[i + 1] & 63); i += 2; }
        else if (c >= 0xf0 && c < 0xf5 && i + 2 < n) { cp = ((c & 7) << 18) | ((b[i] & 63) << 12) | ((b[i + 1] & 63) << 6) | (b[i + 2] & 63); i += 3; }
        else cp = 0xfffd;
        if (cp >= 0x10000) { cp -= 0x10000; chunk.push(0xd800 + (cp >> 10), 0xdc00 + (cp & 1023)); } else chunk.push(cp);
        if (chunk.length > 4096) { s += String.fromCharCode.apply(null, chunk); chunk = []; }
      }
      return s + String.fromCharCode.apply(null, chunk);
    };
  }

  // ---- crypto (randomness only) ----
  var rnd = typeof __host_random === "function" ? __host_random : Math.random;
  g.crypto = {
    getRandomValues: function (arr) {
      g.__touch("crypto.getRandomValues");
      var bytes = new Uint8Array(arr.buffer, arr.byteOffset, arr.byteLength);
      for (var i = 0; i < bytes.length; i++) bytes[i] = (rnd() * 256) | 0;
      return arr;
    }
  };

  // ---- structuredClone (plain data only; the solver's parser uses it to copy AST nodes) ----
  if (typeof g.structuredClone === "undefined") {
    g.structuredClone = function structuredClone(v) {
      g.__touch("structuredClone");
      if (v === null || typeof v !== "object") return v;
      if (Array.isArray(v)) { var a = new Array(v.length); for (var i = 0; i < v.length; i++) a[i] = structuredClone(v[i]); return a; }
      if (v instanceof Date) return new Date(v.getTime());
      if (v instanceof RegExp) return new RegExp(v.source, v.flags);
      var o = {}, ks = Object.keys(v);
      for (var j = 0; j < ks.length; j++) o[ks[j]] = structuredClone(v[ks[j]]);
      return o;
    };
  }

  // ---- location / navigator / document: minimal stubs; see harness/js/dom.js for the DOM variants ----
  g.location = {
    hash: "", host: "www.youtube.com", hostname: "www.youtube.com", href: "https://www.youtube.com/",
    origin: "https://www.youtube.com", pathname: "/", port: "", protocol: "https:", search: "",
    toString: function () { return this.href; }
  };
  g.origin = g.location.origin;
})(typeof globalThis !== "undefined" ? globalThis : this);
