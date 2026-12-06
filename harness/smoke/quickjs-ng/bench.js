// Tiny indicative micro-benchmark (all work inside functions so locals are used, not globals).
(function () {
  function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
  function time(f) { var t = Date.now(); f(); return Date.now() - t; }
  var a = time(() => fib(32));
  var b = time(() => { var s = 0, o = {}; for (var i = 0; i < 3e6; i++) { o["k" + (i & 1023)] = i; s += o["k" + ((i * 7) & 1023)] | 0; } });
  var c = time(() => { var arr = new Uint32Array(1 << 16), h = 0; for (var r = 0; r < 200; r++) for (var i = 0; i < arr.length; i++) { h = Math.imul(h ^ i, 0x9E3779B1) >>> 0; arr[i] = h; } });
  var d = time(() => { var str = ""; for (var i = 0; i < 200000; i++) str += String.fromCharCode(65 + i % 26); var m = 0; for (var i = 0; i < 200; i++) m += str.replace(/[AEIOU]/g, "").length; });
  var e = time(() => { var x = 0.5, n = 0n; for (var i = 0; i < 2e6; i++) { x = Math.sin(x) * 1e3 % 7.5 + i / 3; } for (var i = 0; i < 2e5; i++) n = (n * 31n + BigInt(i)) % 18446744073709551557n; });
  console.log("fib32=" + a + "ms props=" + b + "ms typed/imul=" + c + "ms string/regex=" + d + "ms double/bigint=" + e + "ms total=" + (a + b + c + d + e) + "ms");
})();
