// Bisection tool: bare V8 context + shared shim/driver, but with selected objects taken from jsdom.
// Usage: node bg-hybrid.mjs <comma list of: document,navigator,window-props>   (empty = pure dom-min.js)
import { JSDOM } from "jsdom";
import vm from "node:vm";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { performance } from "node:perf_hooks";
import { fetchChallenge, generateIT, UA, ROOT } from "./net.mjs";
const use = new Set((process.argv[2] || "").split(",").filter(Boolean));
const dom = new JSDOM('<!DOCTYPE html><html lang="en"><head><title></title></head><body></body></html>', { url: "https://www.youtube.com/", referrer: "https://www.youtube.com/", userAgent: UA });
const sandbox = {
  __host_log: (s) => console.log(s), __host_now: () => performance.now(), __host_random: () => Math.random(),
  __host_read: (p) => readFileSync(join(ROOT, p), "utf8"), __host_write: () => {},
};
if (use.has("realm")) sandbox.__host_new_realm = () => vm.runInNewContext("globalThis");
const ctx = vm.createContext(sandbox, { microtaskMode: "afterEvaluate" });
const ev = (s, n = "eval") => vm.runInContext(s, ctx, { filename: n });
const JS = join(ROOT, "harness", "js");
for (const f of ["shim.js", "dom-data.js", "dom-ifaces.js", "dom.js", "driver.js"]) ev(readFileSync(join(JS, f), "utf8"), f);
if (use.has("document")) sandbox.document = dom.window.document;
if (use.has("navigator")) sandbox.navigator = dom.window.navigator;
if (use.has("window-props")) for (const k of Object.getOwnPropertyNames(dom.window)) if (!(k in sandbox) && !/^(window|self|globalThis|top|parent|frames)$/.test(k)) { try { sandbox[k] = dom.window[k]; } catch {} }
for (const a of process.argv.slice(3)) ev(a, "argv");
const trace = [];
if (use.has("trace")) {
  // Passive instrumentation of jsdom prototypes (no proxies): wrap accessors and methods so each use is logged in order.
  const W = dom.window;
  const short = (v) => v === null ? "null" : typeof v === "string" ? JSON.stringify(v.slice(0, 50)) : typeof v === "object" ? "[" + (v.constructor?.name ?? "obj") + "]" : typeof v === "function" ? "fn" : String(v);
  for (const cls of ["EventTarget", "Node", "Element", "HTMLElement", "HTMLDivElement", "HTMLImageElement", "HTMLIFrameElement", "HTMLBodyElement", "Document", "HTMLDocument", "CSSStyleDeclaration", "Event", "UIEvent", "MouseEvent", "Navigator"]) {
    const proto = W[cls]?.prototype; if (!proto) continue;
    for (const k of Object.getOwnPropertyNames(proto)) {
      if (k === "constructor") continue;
      const d = Object.getOwnPropertyDescriptor(proto, k);
      if (!d.configurable) continue;
      if (d.get) { const og = d.get; d.get = function () { const v = og.call(this); trace.push(`get ${cls}.${k} -> ${short(v)}`); return v; }; }
      if (d.set) { const os = d.set; d.set = function (v) { trace.push(`set ${cls}.${k} = ${short(v)}`); return os.call(this, v); }; }
      if (typeof d.value === "function") { const of = d.value; d.value = function (...a) { const r = of.apply(this, a); trace.push(`call ${cls}.${k}(${a.map(short).join(",")}) -> ${short(r)}`); return r; }; }
      Object.defineProperty(proto, k, d);
    }
  }
}
const dir = "build/work/live-hybrid";
await fetchChallenge(dir);
async function run(expr) {
  ev(`__run(function(){ return ${expr}; })`);
  for (let i = 0; i < 2000; i++) {
    ev("__timers_run()"); const st = ev("__op_state()");
    if (st[0] === "V") return st.slice(1); if (st[0] === "E") throw new Error(st.slice(1));
    await new Promise((r) => setTimeout(r, 5));
  }
  throw new Error("timeout");
}
await run(`bg_load("${dir}/botguard-interpreter.js")`);
await run(`bg_init("${dir}/botguard-challenge.json")`);
const resp = await run("bg_snapshot()");
const it = await generateIT(resp);
console.log(JSON.stringify({ use: [...use], extra: process.argv.slice(3), respChars: resp.length, integrityChars: it.integrityToken?.length ?? 0, touched: JSON.parse(ev("__touched()")) }));
if (trace.length) console.log(trace.join(String.fromCharCode(10)));
process.exit(0);
