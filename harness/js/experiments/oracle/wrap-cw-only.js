(function () { var d = Object.getOwnPropertyDescriptor(HTMLIFrameElement.prototype, "contentWindow"), g = d.get;
  Object.defineProperty(HTMLIFrameElement.prototype, "contentWindow", { get: new Proxy(function () { return g.call(this); }, {}), configurable: true, enumerable: true }); })();
