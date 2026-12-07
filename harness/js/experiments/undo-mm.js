(function (g) { var o = g.matchMedia; g.matchMedia = function (q) { var r = o(q); r.matches = false; return r; }; })(globalThis);
