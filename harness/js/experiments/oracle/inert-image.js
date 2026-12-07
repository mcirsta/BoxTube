window.Image = new Proxy(function Image() { return document.createElement("div"); }, {});
