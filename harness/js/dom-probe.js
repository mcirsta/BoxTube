// Recording DOM stand-in used only to inventory what the scripts touch. Every property read on
// document/navigator/screen/etc. is logged via __touch and answered with `undefined` unless listed.
(function (g) {
  function probe(name, base) {
    return new Proxy(base || {}, {
      get: function (t, k) { if (typeof k === "string") __touch(name + "." + k + (k in t ? "" : " (missing)")); return t[k]; },
      has: function (t, k) { if (typeof k === "string") __touch(name + " has " + k); return k in t; },
      set: function (t, k, v) { if (typeof k === "string") __touch(name + "." + k + " ="); t[k] = v; return true; }
    });
  }
  g.document = probe("document");
  g.navigator = probe("navigator");
  g.screen = probe("screen");
  g.history = probe("history");
  g.localStorage = probe("localStorage");
  g.sessionStorage = probe("sessionStorage");
})(globalThis);
