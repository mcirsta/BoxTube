// experiment: behave like a background tab (the configuration that passes in the Chrome oracle)
(function (g) {
  var d = Object.getOwnPropertyDescriptor(Document.prototype, "hidden"), v = Object.getOwnPropertyDescriptor(Document.prototype, "visibilityState");
  d.set.call(document, true); v.set.call(document, "hidden");
  ["webkitHidden", "webkitVisibilityState"].forEach(function (k, i) { var x = Object.getOwnPropertyDescriptor(Document.prototype, k); if (x && x.set) x.set.call(document, i ? "hidden" : true); });
  var raf = g.requestAnimationFrame; g.requestAnimationFrame = function requestAnimationFrame(fn) { __touch("requestAnimationFrame(hidden)"); return 1; };
  var hf = Document.prototype.hasFocus; Object.defineProperty(Document.prototype, "hasFocus", { value: function hasFocus() { return false; }, configurable: true, writable: true });
})(globalThis);
