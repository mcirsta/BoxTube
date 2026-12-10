// Chrome oracle --eval script: the BotGuard layout test's kind of tree (inline spans, margin 8px, one "X" each),
// built from a fixed recipe, with every span's offset* values. Used to model offsetLeft in the shim (dom.js).
(function () {
  var S = "display:inline !important;visibility:hidden !important;float:none !important;clear:none !important;border:0 !important;margin:8px !important;padding:0 !important;position:static !important;";
  function span(t) { var s = document.createElement("span"); s.setAttribute("style", S); if (t !== null) s.appendChild(document.createTextNode(t)); return s; }
  function build(recipe) {            // recipe: [text, child...] nested; a string child is a text node
    var s = span(null);
    recipe.forEach(function (c) { if (typeof c === "string") s.appendChild(document.createTextNode(c)); else s.appendChild(build(c)); });
    return s;
  }
  function dump(s, path, out) {
    out.push({ path: path, l: s.offsetLeft, t: s.offsetTop, w: s.offsetWidth, h: s.offsetHeight, cl: s.clientWidth, sw: s.scrollWidth, r: s.getBoundingClientRect().left + "," + s.getBoundingClientRect().width, op: s.offsetParent && s.offsetParent.nodeName });
    var i = 0; Array.prototype.forEach.call(s.children, function (c) { dump(c, path + "." + i++, out); });
    return out;
  }
  var recipes = { one: ["X"], empty: [], nest: ["X", ["X", ["X"]], ["X"]], mix: [["X"], "X", [["X", ["X"]], "X"], ["X"], "X"], long: ["XXXXXXXXXX", ["X"]], other: ["Wi", ["m"], "X"] };
  var res = {}, cs = getComputedStyle(document.body);
  for (var k in recipes) { var r = build(recipes[k]); document.body.insertBefore(r, document.body.firstChild); res[k] = dump(r, "r", []); document.body.removeChild(r); }
  var e = document.createElement("span"); e.setAttribute("style", S); document.body.appendChild(e); var last = { l: e.offsetLeft, t: e.offsetTop }; document.body.removeChild(e);
  var d = document.createElement("span"); var detached = { l: d.offsetLeft, t: d.offsetTop, w: d.offsetWidth, h: d.offsetHeight, op: d.offsetParent };
  return JSON.stringify({ font: cs.fontFamily + " / " + cs.fontSize, bodyMargin: cs.marginLeft, bodyW: document.body.offsetWidth, bodyFirst: document.body.firstChild && document.body.firstChild.nodeName, html: [document.documentElement.offsetWidth, document.documentElement.clientWidth], res: res, appendedLast: last, detached: detached });
})()
