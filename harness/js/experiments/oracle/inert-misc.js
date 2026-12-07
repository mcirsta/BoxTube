window.matchMedia = new Proxy(function matchMedia(q) { return { matches: false, media: String(q), onchange: null, addListener: function () {}, removeListener: function () {}, addEventListener: function () {}, removeEventListener: function () {} }; }, {});
window.Image = new Proxy(function Image() { return document.createElement("div"); }, {});
