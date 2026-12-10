// Runs a JS file (function body, like the native harness "js" scenario) in the Node reference sandbox with the DOM shim.
// Usage: node harness/ref/run-js.mjs <file.js>
import { makeRuntime } from "./node-ref.mjs";
import { readFileSync } from "node:fs";
const rt = makeRuntime(["dom-data.js", "dom-ifaces.js", "dom.js"]);
console.log(rt.ev("(function(){" + readFileSync(process.argv[2], "utf8") + "\n})()", "run-js"));
