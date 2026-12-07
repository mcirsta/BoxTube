// Hypothesis test (Node reference only): make V8 look like a small engine in the ways QuickJS-NG differs, to see which
// of them costs a flag. Select parts with globalThis.__H = "intl,wasm,ts,date,stack,errctor" (default: all).
(function (g) {
  var H = (g.__H || "intl,wasm,ts,date,stack,errctor").split(",");
  function on(k) { return H.indexOf(k) >= 0; }
  function each(fn) { fn(g); var mk = g.__host_new_realm; if (typeof mk === "function") g.__host_new_realm = function () { var cw = mk(); fn(cw); return cw; }; }
  each(function (w) {
    if (on("intl")) { try { delete w.Intl; } catch (e) {} }
    if (on("wasm")) { try { delete w.WebAssembly; } catch (e) {} }
    if (on("errctor")) { try { delete w.Error.captureStackTrace; delete w.Error.stackTraceLimit; } catch (e) {} }
    if (on("date")) {
      var D = w.Date.prototype, ts = D.toString;
      // registered as native: a plain wrapper is itself detected and would confound the result
      var o = { toString() { return ts.call(this).replace(/ \(.*\)$/, ""); } };
      Object.defineProperty(D, "toString", { value: g.__bt_native ? g.__bt_native(o.toString, "toString") : o.toString, writable: true, configurable: true, enumerable: false });
    }
    if (on("stack")) { try { w.Error.prepareStackTrace = function (e, cs) { return "    at <anonymous> (task:1:1)\n"; }; } catch (e) {} }
  });
})(globalThis);
