// experiment: idle callbacks and animation frames arrive late, as in a busy/background browser tab
(function (g) {
  var D = typeof g.__EXP_IDLE_MS === "number" ? g.__EXP_IDLE_MS : 500;
  g.requestIdleCallback = function (fn) { __touch("requestIdleCallback"); return setTimeout(function () { fn({ didTimeout: false, timeRemaining: function () { return 10; } }); }, D); };
  g.requestAnimationFrame = function (fn) { __touch("requestAnimationFrame"); return setTimeout(function () { fn(__host_now()); }, D); };
})(globalThis);
