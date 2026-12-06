// Inventory: same control as bg-jsdom.mjs, but window/document/navigator are wrapped in recording
// proxies so we learn exactly which DOM/host APIs the BotGuard VM touches when it SUCCEEDS.
import { JSDOM } from "jsdom";
import { fetchChallenge, generateIT, UA } from "./net.mjs";
const dom = new JSDOM('<!DOCTYPE html><html lang="en"><head><title></title></head><body></body></html>', { url: "https://www.youtube.com/", referrer: "https://www.youtube.com/", userAgent: UA });
const seen = new Map();
const wrapped = new WeakMap();
function rec(name, target, depth = 0) {
  if (target === null || (typeof target !== "object" && typeof target !== "function")) return target;
  if (wrapped.has(target)) return wrapped.get(target);
  const p = new Proxy(target, {
    get(t, k) {
      const v = Reflect.get(t, k, t);
      if (typeof k === "string") {
        const key = `${name}.${k}`;
        seen.set(key, `${typeof v}${v === undefined ? "" : v === null ? ":null" : typeof v === "object" ? ":" + (v.constructor?.name ?? "?") : typeof v === "function" ? "" : ":" + String(v).slice(0, 60)}`);
        if (typeof v === "function") {
          return function (...a) {
            const r = v.apply(t, a.map((x) => (x && unwrap.get(x)) || x));
            seen.set(`${key}()`, a.map((x) => (typeof x === "string" ? JSON.stringify(x.slice(0, 40)) : typeof x)).join(","));
            return depth < 3 ? rec(`${key}()`, r, depth + 1) : r;
          };
        }
        if (depth < 3 && v && typeof v === "object") return rec(key, v, depth + 1);
      }
      return v;
    },
    has(t, k) { if (typeof k === "string") seen.set(`${name} has ${k}`, String(k in t)); return k in t; },
    set(t, k, v) { if (typeof k === "string") seen.set(`${name}.${k} =`, typeof v); return Reflect.set(t, k, v, t); },
  });
  wrapped.set(target, p); unwrap.set(p, target);
  return p;
}
const unwrap = new WeakMap();
Object.assign(globalThis, { window: rec("window", dom.window), document: rec("document", dom.window.document), location: rec("location", dom.window.location), origin: dom.window.origin });
Object.defineProperty(globalThis, "navigator", { value: rec("navigator", dom.window.navigator), configurable: true });
// Also record which *global* names are looked up but missing/present on the Node global.
const ch = await fetchChallenge("build/work/live-jsdom");
new Function(ch.js)();
const vm = globalThis[ch.globalName];
let fns; const ready = new Promise((res) => { fns = res; });
await vm.a(ch.program, (a, b, c, d) => fns({ a, b, c, d }), true, undefined, () => {}, [[], []], undefined, false, [() => {}, () => {}, () => {}, () => {}, () => {}]);
const f = await ready;
const webPo = [];
const resp = await new Promise((res) => f.a((r) => res(r), [undefined, undefined, webPo, undefined]));
const it = await generateIT(resp);
console.log(JSON.stringify({ respChars: resp.length, integrityChars: it.integrityToken?.length ?? 0 }));
for (const [k, v] of [...seen].sort()) console.log(k.padEnd(60), v);
process.exit(0);
