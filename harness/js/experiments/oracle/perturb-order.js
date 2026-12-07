(function () { var d = Object.getOwnPropertyDescriptor(HTMLIFrameElement.prototype, "contentWindow"), g = d.get;
  Object.defineProperty(HTMLIFrameElement.prototype, "contentWindow", { get: new Proxy(function () { var w = g.call(this);
    try { if (w && !w.__p) { var P = w.HTMLElement.prototype, k = Object.getOwnPropertyNames(P)[0], dd = Object.getOwnPropertyDescriptor(P, k); delete P[k]; Object.defineProperty(P, k, dd); Object.defineProperty(w, "__p", { value: 1 }); } } catch (e) {}
    return w; }, {}), configurable: true, enumerable: true }); })();
