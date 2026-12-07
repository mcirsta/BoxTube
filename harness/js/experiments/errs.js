// The seven engine-fingerprint snippets the BotGuard program evaluates (it records each error message).
// Run with:  bt-<engine>.exe js harness/js/experiments/errs.js --root .   (or: node -e "..." for V8)
var out = [], S = ["var z9p3;z9p3.y", "null.x", "new Array(-1)", "z8p1.p8='x'", "(1).toString(0)", "Function.prototype.toString.call(null)", "x='"];
for (var i = 0; i < S.length; i++) { try { (function (W) { return eval(W); })(S[i]); out.push("no error"); } catch (e) { out.push(e.name + ": " + e.message); } }
return out.join("\n");
