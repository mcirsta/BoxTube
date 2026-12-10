// Offline check: own property names of every interface prototype in the shim against the Chrome capture
// (build/work/chrome-interfaces.json). Usage: node harness/ref/iface-check.mjs [--exe harness] [experiment.js ...]
//   --exe  run the probe inside a native engine harness ("wsl:armv7" = the ARM build under QEMU) instead of the V8
//          reference: other engines order the members of language built-ins differently, and bring a few classes of
//          their own (QuickJS-NG: DOMException), which the shim has to bring into Chrome's order (dom.js, ifAlignBuiltin)
import { readFileSync } from "node:fs";
import { makeRuntime } from "./node-ref.mjs";
const j = JSON.parse(readFileSync("build/work/chrome-interfaces.json", "utf8"));
const ax = process.argv.indexOf("--exe"), exe = ax > 0 ? process.argv[ax + 1] : null;
const PROBE = `(function(){var f=document.createElement("iframe");document.body.appendChild(f);var w=f.contentWindow,o={names:Object.getOwnPropertyNames(w),i:{}};o.names.forEach(function(k){var v;try{v=w[k]}catch(e){o.i[k]={err:String(e)};return}if(typeof v!=="function"||!v.prototype||!/^[A-Z]/.test(k))return;var P=v.prototype;o.i[k]={p:Object.getOwnPropertyNames(P),s:Object.getOwnPropertyNames(v).filter(function(n){return !/^(length|name|prototype|arguments|caller)$/.test(n)}),t:Object.prototype.toString.call(P),c:P.constructor===v,cn:P.constructor&&P.constructor.name}});return JSON.stringify(o)})()`;
let shim;
if (exe) {
  const { spawnSync } = await import("node:child_process"), { writeFileSync } = await import("node:fs"), { harnessCmd } = await import("./net.mjs");
  writeFileSync("build/work/iface-probe.js", "return " + PROBE);
  const h = harnessCmd(exe), r = spawnSync(h.cmd, [...h.pre, "js", "build/work/iface-probe.js", "--root", h.root], { encoding: "utf8", maxBuffer: 1 << 28 });
  shim = JSON.parse(r.stdout.trim().split(/\r?\n/).pop());
} else {
  const rt = makeRuntime(["dom-data.js", "dom-ifaces.js", "dom.js"]);
  for (const f of process.argv.slice(2)) rt.ev(readFileSync(f, "utf8"));
  shim = JSON.parse(rt.ev(PROBE));
}
const nm = (m) => { const q = m.indexOf("="); return q < 0 ? m.slice(1) : m.slice(1, q); };
let same = 0; const out = [];
for (const k of Object.keys(j.ifaces)) { const a = j.ifaces[k], b = shim.i[k]; if (!b || b.err) { out.push(k + " ABSENT " + (b && b.err)); continue; }
  const A = a.p.map(nm), B = b.p; const notes = [];
  if (A.join() !== B.join()) { const sa = new Set(A), sb = new Set(B); notes.push("names +[" + B.filter(x => !sa.has(x)).slice(0, 6) + "] -[" + A.filter(x => !sb.has(x)).slice(0, 6) + "]" + (A.length === B.length && B.every(x => sa.has(x)) ? " ORDER" : "")); }
  if (a.s.map(nm).join() !== b.s.join()) { const sa = new Set(a.s.map(nm)), sb = new Set(b.s); notes.push("statics +[" + b.s.filter(x => !sa.has(x)).slice(0, 5) + "] -[" + [...sa].filter(x => !sb.has(x)).slice(0, 5) + "]" + (sa.size === sb.size && b.s.every(x => sa.has(x)) ? " ORDER" : "")); }
  const tag = a.t === 1 ? k : a.t; if (b.t !== "[object " + (tag || "Object") + "]") notes.push("tag " + b.t + " want " + tag);
  if (!b.c) notes.push("ctor!=" + b.cn);
  if (notes.length) out.push(k + " " + notes.join("; ")); else same++; }
console.log("same", same, "different", out.length); console.log(out.join("\n"));
