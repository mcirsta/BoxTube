(async function () {
  var out = {};
  var a = document.createElement("a"), got = null;
  a.onclick = function (e) { got = e; }; a.click();
  out.click = got ? { ctor: got.constructor.name, tag: Object.prototype.toString.call(got), type: got.type, isTrusted: got.isTrusted, bubbles: got.bubbles, cancelable: got.cancelable, detail: got.detail, pointerType: got.pointerType, pointerId: got.pointerId,
    button: got.button, buttons: got.buttons, clientX: got.clientX, clientY: got.clientY, screenX: got.screenX, target: got.target === a, currentTarget: got.currentTarget === a, eventPhase: got.eventPhase, timeStampType: typeof got.timeStamp, composed: got.composed, which: got.which, view: got.view === window, defaultPrevented: got.defaultPrevented, srcElement: got.srcElement === a } : null;
  function h(hy) { var d = document.createElement("div"), s = d.style; s.position = "absolute"; s.visibility = "hidden"; s.fontFamily = "monospace"; s.fontSize = "16px"; s.lineHeight = "20px"; s.width = "5ch"; s.wordBreak = "normal"; s.wordWrap = "normal"; s.overflowWrap = "normal"; s.hyphens = hy; s.webkitHyphens = hy; d.textContent = "monospace"; document.body.appendChild(d); var r = [d.offsetHeight, d.offsetWidth, d.clientHeight, d.scrollWidth]; document.body.removeChild(d); return r; }
  out.hyphAuto = h("auto"); out.hyphNone = h("none");
  var d2 = document.createElement("div"); d2.style.position = "absolute"; d2.style.visibility = "hidden"; d2.style.width = "100px"; document.body.appendChild(d2); out.div100 = [d2.offsetHeight, d2.offsetWidth]; document.body.removeChild(d2);
  out.mm = {}; ["(any-pointer:fine)", "(any-pointer:coarse)", "(pointer:fine)", "(hover:hover)", "(any-hover:hover)"].forEach(function (q) { out.mm[q] = matchMedia(q).matches; });
  var ev = document.createEvent("MouseEvents"); out.createEvent = { ctor: ev.constructor.name, cancelable: ev.cancelable, type: ev.type, isTrusted: ev.isTrusted };
  out.nav = { maxTouchPoints: navigator.maxTouchPoints, plugins: navigator.plugins.length, mimeTypes: navigator.mimeTypes.length, hc: navigator.hardwareConcurrency, dm: navigator.deviceMemory, dnt: navigator.doNotTrack, langs: navigator.languages, platform: navigator.platform };
  out.screen = { w: screen.width, h: screen.height, aw: screen.availWidth, ah: screen.availHeight, al: screen.availLeft, cd: screen.colorDepth, iw: innerWidth, ih: innerHeight, ow: outerWidth, oh: outerHeight, dpr: devicePixelRatio };
  out.doc = { hidden: document.hidden, vs: document.visibilityState, focus: document.hasFocus(), URL: document.URL.slice(0, 50), readyState: document.readyState };
  out.io = await new Promise(function (res) { var t = setTimeout(function () { res("no callback in 1s"); }, 1000); var d = document.createElement("div"); document.body.appendChild(d); new IntersectionObserver(function (es) { clearTimeout(t); res({ n: es.length, isIntersecting: es[0].isIntersecting, ratio: es[0].intersectionRatio }); }).observe(d); });
  return out;
})()
