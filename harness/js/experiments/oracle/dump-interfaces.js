// chrome-oracle.mjs --eval: the interface surface of a fresh iframe window on the watch page, as the BotGuard program
// can sample it: for every own property of the window that is a function with a prototype, the prototype's own
// property names in order, each with a kind letter (f method, g getter only, a getter+setter, v other value, with
// "=value" for primitive constants), the constructor's own static members in the same form, and the name of the
// parent interface. Input of harness/ref/gen-dom-ifaces.mjs.
(function () {
  var f = document.createElement("iframe"); f.style.display = "none"; document.body.appendChild(f);
  var w = f.contentWindow, out = { ua: navigator.userAgent, platform: navigator.platform, windowNames: Object.getOwnPropertyNames(w), ifaces: {} };
  out.windowNames.forEach(function (k) {
    var v; try { v = w[k]; } catch (e) { return; }
    if (typeof v !== "function" || !v.prototype || !/^[A-Z]/.test(k)) return;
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
  return out;
})()
