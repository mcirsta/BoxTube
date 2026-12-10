// Offline check: own property names of every interface prototype in the shim against the Chrome capture
// (build/work/chrome-interfaces.json). Usage: node harness/ref/iface-check.mjs [experiment.js ...]
import { readFileSync } from "node:fs";
import { makeRuntime } from "./node-ref.mjs";
const j = JSON.parse(readFileSync("build/work/chrome-interfaces.json", "utf8"));
const rt = makeRuntime(["dom-data.js", "dom-ifaces.js", "dom.js"]);
for (const f of process.argv.slice(2)) rt.ev(readFileSync(f, "utf8"));
const shim = JSON.parse(rt.ev(`(function(){var f=document.createElement("iframe");document.body.appendChild(f);var w=f.contentWindow,o={names:Object.getOwnPropertyNames(w),i:{}};o.names.forEach(function(k){var v;try{v=w[k]}catch(e){o.i[k]={err:String(e)};return}if(typeof v!=="function"||!v.prototype||!/^[A-Z]/.test(k))return;var P=v.prototype;o.i[k]={p:Object.getOwnPropertyNames(P),s:Object.getOwnPropertyNames(v).filter(function(n){return !/^(length|name|prototype|arguments|caller)$/.test(n)}),t:Object.prototype.toString.call(P),c:P.constructor===v,cn:P.constructor&&P.constructor.name}});return JSON.stringify(o)})()`));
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
