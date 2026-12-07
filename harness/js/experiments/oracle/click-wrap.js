(function () { var o = HTMLElement.prototype.click; HTMLElement.prototype.click = new Proxy(function click() { return o.apply(this, arguments); }, {}); })();
