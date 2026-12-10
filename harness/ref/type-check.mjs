// Offline self-test of the shim's "type probes" against real Chrome. Per challenge the BotGuard program evaluates a
// few expressions (an <img>, a <div>'s style, a mouse event, window, screen, history, ...), reads one property of each
// and folds the typeof of the value ("null" for null) into the key that decrypts its bytecode; one wrong type and the
// program stops before its checks (no integrity token). This compares, for every expression in the Chrome capture's
// truth table, the type of EVERY property in the shim with Chrome's.
// Input: build/work/chrome-interfaces.json (chrome-oracle.mjs --eval harness/js/experiments/oracle/dump-interfaces.js).
// Usage: node harness/ref/type-check.mjs [--all] [--expr "document.createElement('img')"]     (env BT_NO_REALM=1 for the no-realm path)
//   exit code 1 when a property Chrome has answers with another type in the shim
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "./net.mjs";
import { makeRuntime } from "./node-ref.mjs";
const args = process.argv.slice(2), only = args.includes("--expr") ? args[args.indexOf("--expr") + 1] : null;
const j = JSON.parse(readFileSync(join(ROOT, "build/work/chrome-interfaces.json"), "utf8"));
const rt = makeRuntime(["dom-data.js", "dom-ifaces.js", "dom.js"]);
rt.ev(`__bt_set_url("https://www.youtube.com/watch?v=aqz-KE-bpKQ")`);
const NAME = { 0: "null", a: "array", s: "string", n: "number", b: "boolean", f: "function", o: "object", u: "undefined", X: "throws", y: "symbol", i: "bigint" };
let wrong = 0, extra = 0, checked = 0;
for (const [expr, truth] of Object.entries(j.truth)) {
  if (only && only !== expr) continue;
  const shim = JSON.parse(rt.ev(`(function () { var o; try { o = (0, eval)(${JSON.stringify(expr)}); } catch (e) { return JSON.stringify({ "!": String(e) }); }
    function code(v) { return v === null ? "0" : Array.isArray(v) ? "a" : ({ string: "s", number: "n", boolean: "b", "function": "f", object: "o", undefined: "u", symbol: "y", bigint: "i" })[typeof v]; }
    var m = {}, names = ${JSON.stringify(Object.keys(truth))};
    for (var q = o; q; q = Object.getPrototypeOf(q)) Object.getOwnPropertyNames(q).forEach(function (n) { if (names.indexOf(n) < 0) names.push(n); });
    names.forEach(function (n) { try { m[n] = code(o[n]); } catch (e) { m[n] = "X"; } });
    return JSON.stringify(m); })()`));
  if (shim["!"]) { console.log(`${expr}: cannot evaluate in the shim: ${shim["!"]}`); wrong++; continue; }
  const bad = [], more = [];
  for (const n of Object.keys(shim)) {
    const c = truth[n] === undefined ? "u" : truth[n], s = shim[n];
    if (truth[n] !== undefined) checked++;
    if (c === s) continue;
    // a name Chrome does not have at all is only asked as a decoy for another object; report it separately
    (truth[n] === undefined ? more : bad).push(`${n}: ${NAME[s]} (Chrome: ${NAME[c]})`);
  }
  wrong += bad.length; extra += more.length;
  console.log(`${expr}: ${Object.keys(truth).length} properties in Chrome, ${bad.length} with another type in the shim, ${more.length} shim-only`);
  if (bad.length) console.log("   wrong: " + (args.includes("--all") ? bad : bad.slice(0, 40)).join(", ") + (bad.length > 40 && !args.includes("--all") ? ", ..." : ""));
  if (more.length && args.includes("--all")) console.log("   shim-only: " + more.join(", "));
}
console.log(JSON.stringify({ checked, wrong, shimOnly: extra }));
process.exit(wrong ? 1 : 0);
