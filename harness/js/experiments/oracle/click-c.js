HTMLElement.prototype.click = new Proxy(function click() { this.dispatchEvent(new MouseEvent("click", { bubbles: true, cancelable: true, view: window })); }, {});
