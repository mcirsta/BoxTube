// (also: the type of every accessor's value on a fresh instance, the top window's and a style object's names; see below)
// chrome-oracle.mjs --eval: the interface surface of a fresh iframe window on the watch page, as the BotGuard program
// can sample it: for every own property of the window that is a function with a prototype, the prototype's own
// property names in order, each with a kind letter (f method, g getter only, a getter+setter, v other value, with
// "=value" for primitive constants), the constructor's own static members in the same form, and the name of the
// parent interface. Input of harness/ref/gen-dom-ifaces.mjs.
(function () {
  var f = document.createElement("iframe"); f.style.display = "none"; document.body.appendChild(f);
  var w = f.contentWindow, out = { ua: navigator.userAgent, platform: navigator.platform, windowNames: Object.getOwnPropertyNames(w), ifaces: {}, aliases: {} };
  out.windowNames.forEach(function (k) {
    var v; try { v = w[k]; } catch (e) { return; }
    if (typeof v !== "function" || !v.prototype) return;
    // a second name for the same constructor (webkitURL is URL): the program can be told to sample it too
    if (v.name && v.name !== k && w[v.name] === v) { out.aliases[k] = v.name; return; }
    var P = v.prototype;
    function list(o, skip) {
      var r = [];
      Object.getOwnPropertyNames(o).forEach(function (n) {
        if (skip && skip.test(n)) return;
        var d = Object.getOwnPropertyDescriptor(o, n), val = d.value;
        r.push(d.get || d.set ? (d.set ? "a" : "g") + n : typeof val === "function" ? "f" + n : "v" + n + (typeof val === "number" || typeof val === "boolean" || typeof val === "string" ? "=" + JSON.stringify(val) : ""));
      });
      return r;
    }
    var props = list(P);
    var par = Object.getPrototypeOf(P), pn = par && par.constructor && par !== w.Object.prototype ? par.constructor.name : "";
    var tag = ""; try { tag = P[Symbol.toStringTag] || ""; } catch (e) {}
    out.ifaces[k] = { p: props, s: list(v, /^(length|name|prototype|arguments|caller)$/), x: pn, t: tag === k ? 1 : tag };
  });
  document.body.removeChild(f);
  // ---- value types on fresh instances ----
  // Per challenge the program evaluates a few expressions (document.createElement('img'), window, a <div>'s style,
  // document.createEvent('MouseEvents'), screen, history, ...), reads one property of each and uses the typeof of the
  // value ("null" for null). So for every interface an instance can be had for: the type of each accessor's value.
  function code(v) { return v === null ? "0" : Array.isArray(v) ? "a" : ({ string: "s", number: "n", boolean: "b", "function": "f", object: "o", undefined: "u", symbol: "y", bigint: "i" })[typeof v]; }
  out.types = Object.create(null);
  function learn(o) {
    for (var P = Object.getPrototypeOf(o); P && P !== Object.prototype; P = Object.getPrototypeOf(P)) {
      var N = Object.prototype.hasOwnProperty.call(P, "constructor") && P.constructor && P.constructor.name; if (!N) continue;
      var t = out.types[N] || (out.types[N] = Object.create(null));
      Object.getOwnPropertyNames(P).forEach(function (n) {
        if (n in t) return; var d = Object.getOwnPropertyDescriptor(P, n); if (!d.get) return;
        try { t[n] = code(o[n]); } catch (e) {}
      });
    }
  }
  ("a abbr address area article aside audio b base bdi bdo blockquote body br button canvas caption cite code col colgroup data datalist dd del details dfn dialog div dl dt em embed fieldset figcaption figure footer form h1 head header hgroup hr html i iframe img input ins kbd label legend li link main map mark menu meta meter nav noscript object ol optgroup option output p picture pre progress q rp rt ruby s samp script search section select slot small source span strong style sub summary sup table tbody td template textarea tfoot th thead time title tr track u ul var video wbr marquee font frame frameset dir xyz")
    .split(" ").forEach(function (tag) { try { learn(document.createElement(tag)); } catch (e) {} });
  try { learn(document.createEvent("MouseEvents")); } catch (e) {}
  out.windowNames.forEach(function (k) { if (!/Event$/.test(k)) return; try { learn(new window[k]("x")); } catch (e) {} });
  Object.getOwnPropertyNames(window).forEach(function (k) { var v; try { v = window[k]; } catch (e) { return; } if (v && typeof v === "object" && v !== window) { try { learn(v); } catch (e) {} } });
  try { learn(document.createElement("div").style); learn(document.createTextNode("")); learn(document.createComment("")); learn(document.createDocumentFragment()); learn(document.createRange()); } catch (e) {}
  // the top window's own properties and a fresh element's style: name -> type
  out.win = Object.create(null); Object.getOwnPropertyNames(window).forEach(function (k) { try { out.win[k] = code(window[k]); } catch (e) { out.win[k] = "X"; } });
  var st = document.createElement("div").style; out.css = Object.create(null); Object.getOwnPropertyNames(st).forEach(function (k) { out.css[k] = code(st[k]); });
  // complete truth for the expressions seen so far (harness/ref/type-check.mjs compares the shim against it)
  out.truth = Object.create(null);
  ["document.createElement('div').style", "window", "document.createEvent('MouseEvents')", "document.createElement('img')", "screen", "history", "navigator", "document", "location", "performance",
   "document.createElement('canvas')", "document.createElement('a')", "document.createElement('iframe')", "document.createElement('video')", "document.createElement('div')", "document.body", "document.documentElement"].forEach(function (e) {
    var o; try { o = (0, eval)(e); } catch (x) { return; } var m = out.truth[e] = Object.create(null);
    for (var q = o; q; q = Object.getPrototypeOf(q)) Object.getOwnPropertyNames(q).forEach(function (n) { if (n in m) return; try { m[n] = code(o[n]); } catch (x) { m[n] = "X"; } });
  });
  return out;
})()
