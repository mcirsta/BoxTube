// Hypothesis: the order of built-in prototype property names in the iframe realm is part of the grade.
// Reverses the own-property order of every built-in prototype in each new realm (as a non-V8 engine would differ).
(function (g) {
  var mk = g.__host_new_realm;
  if (typeof mk !== "function") return;
  g.__host_new_realm = function () {
    var cw = mk();
    Object.getOwnPropertyNames(cw).forEach(function (k) {
      var v; try { v = cw[k]; } catch (e) { return; }
      if (typeof v !== "function" || !v.prototype) return;
      var p = v.prototype, names = Object.getOwnPropertyNames(p), ds = {};
      for (var i = 0; i < names.length; i++) { ds[names[i]] = Object.getOwnPropertyDescriptor(p, names[i]); if (!ds[names[i]].configurable) return; }
      for (i = 0; i < names.length; i++) delete p[names[i]];
      for (i = names.length - 1; i >= 0; i--) Object.defineProperty(p, names[i], ds[names[i]]);
    });
    return cw;
  };
})(globalThis);
