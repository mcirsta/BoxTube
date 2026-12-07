(function () { var o = window.matchMedia; window.matchMedia = new Proxy(function matchMedia(q) { return o.call(window, "(max-width:1px)"); }, {}); })();
