(function () { var F = function IntersectionObserver(cb, o) { this.root = null; this.rootMargin = "0px 0px 0px 0px"; this.thresholds = [0]; };
  F.prototype = { constructor: F, observe: function () {}, unobserve: function () {}, disconnect: function () {}, takeRecords: function () { return []; } };
  window.IntersectionObserver = new Proxy(F, {}); })();
