HTMLElement.prototype.click = new Proxy(function click() { return undefined; }, {});
