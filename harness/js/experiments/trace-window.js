// Tracing only: route `window` / `self` / `top` / `parent` through a Proxy that records every property read.
(function (g) {
  var px = new Proxy(g, {
    get: function (t, k) { if (typeof k === "string") __touch((k in t ? "WINGET " : "WINMISSING ") + k); var v = t[k]; return v === g ? px : v; },
    has: function (t, k) { if (typeof k === "string") __touch("WININ " + k + (k in t ? "" : " (absent)")); return k in t; },
    getOwnPropertyDescriptor: function (t, k) { if (typeof k === "string") __touch("WINDESC " + k); return Object.getOwnPropertyDescriptor(t, k); },
    ownKeys: function (t) { __touch("WINKEYS"); return Reflect.ownKeys(t); }
  });
  g.window = px; g.self = px; g.top = px; g.parent = px; g.frames = px;
  ["screen", "performance", "location", "history", "localStorage", "sessionStorage", "crypto", "console"].forEach(function (n) {
    var o = g[n]; if (!o || typeof o !== "object") { return; }
    try { g[n] = new Proxy(o, { get: function (t, k) { if (typeof k === "string") __touch((k in t ? "GET " : "MISSING ") + n + "." + k); var v = t[k]; return typeof v === "function" ? v.bind(t) : v; } }); } catch (e) {}
  });
})(globalThis);
