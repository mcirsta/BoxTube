// Offline check of the shim's inline-span layout (offsetLeft/Top/Width/Height, clientWidth, scrollWidth) against
// real Chrome. Chrome side: node harness/ref/chrome-oracle.mjs --headful --no-trace --eval
// harness/js/experiments/oracle/measure-spans.js > build/work/spans-chrome.txt   (first line is the result)
// Usage: node harness/ref/layout-check.mjs [build/work/spans-chrome.txt]      exit code 1 on a difference
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "./net.mjs";
import { makeRuntime } from "./node-ref.mjs";
let want = JSON.parse(readFileSync(join(ROOT, process.argv[2] || "build/work/spans-chrome.txt"), "utf8").split("\n")[0]); if (typeof want === "string") want = JSON.parse(want);
const rt = makeRuntime(["dom-data.js", "dom-ifaces.js", "dom.js"]);
const src = readFileSync(join(ROOT, "harness/js/experiments/oracle/measure-spans.js"), "utf8").replace(/getComputedStyle\(document\.body\)/, "({})").replace(/s\.getBoundingClientRect\(\)\.left \+ "," \+ s\.getBoundingClientRect\(\)\.width/, '""');
const got = JSON.parse(rt.ev(src, "measure-spans.js"));
let bad = 0, n = 0;
for (const k of Object.keys(want.res)) want.res[k].forEach((w, i) => { const g = got.res[k][i] || {}; for (const p of ["path", "l", "t", "w", "h", "cl", "sw"]) { n++; if (g[p] !== w[p]) { bad++; console.log(`${k} ${w.path} ${p}: shim ${g[p]}, Chrome ${w[p]}`); } } });
for (const p of ["l", "t", "w", "h"]) { n++; if (got.detached[p] !== want.detached[p]) { bad++; console.log(`detached ${p}: shim ${got.detached[p]}, Chrome ${want.detached[p]}`); } }
console.log(JSON.stringify({ checked: n, different: bad }));
process.exit(bad ? 1 : 0);
