// Known-good control: the BgUtils recipe (jsdom + Node globals). Confirms the live pipeline and
// request key work today, independent of our minimal shim.
import { JSDOM } from "jsdom";
import { fetchChallenge, generateIT, UA } from "./net.mjs";
const dom = new JSDOM('<!DOCTYPE html><html lang="en"><head><title></title></head><body></body></html>', { url: "https://www.youtube.com/", referrer: "https://www.youtube.com/", userAgent: UA });
Object.assign(globalThis, { window: dom.window, document: dom.window.document, location: dom.window.location, origin: dom.window.origin });
if (!Reflect.has(globalThis, "navigator")) Object.defineProperty(globalThis, "navigator", { value: dom.window.navigator });
const ch = await fetchChallenge("build/work/live-jsdom");
new Function(ch.js)();
const vm = globalThis[ch.globalName];
let fns; const ready = new Promise((res) => { fns = res; });
const sync = await vm.a(ch.program, (a, b, c, d) => fns({ a, b, c, d }), true, undefined, () => {}, [[], []], undefined, false, [() => {}, () => {}, () => {}, () => {}, () => {}]);
const f = await ready;
const webPo = [];
const resp = await new Promise((res) => f.a((r) => res(r), [undefined, undefined, webPo, undefined]));
const it = await generateIT(resp);
console.log(JSON.stringify({ respChars: resp.length, status: it.status, integrityChars: it.integrityToken?.length ?? 0, ttl: it.ttl, refresh: it.refresh, fallback: !!it.fallback }));
if (it.integrityToken) {
  const u8 = Uint8Array.from(atob(it.integrityToken.replace(/-/g, "+").replace(/_/g, "/").replace(/\./g, "=")), (c) => c.charCodeAt(0));
  const minter = await webPo[0](u8);
  const tok = await minter(new TextEncoder().encode("dQw4w9WgXcQ"));
  console.log("token bytes:", tok.length);
}
process.exit(0);
