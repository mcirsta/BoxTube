// Describes the globals the BotGuard program was seen reading, so two engines running the same shim can be diffed.
// Native:  bt-<engine>.exe js harness/js/experiments/globals-probe.js --root .
var N = ["Object", "Math", "Set", "Date", "Number", "Function", "AsyncDisposableStack", "DataTransferItemList", "InputDeviceCapabilities", "URLSearchParams",
  "RTCPeerConnection", "Storage", "InputEvent", "PointerEvent", "IntersectionObserver", "navigator", "Navigator", "parent", "screen", "location", "devicePixelRatio",
  "history", "menubar", "performance", "chrome", "requestIdleCallback", "Permissions", "requestAnimationFrame", "isSecureContext", "SpeechSynthesisEvent",
  "NetworkInformation", "HTMLElement", "doNotTrack", "SpeechSynthesis", "Notification", "HTMLVideoElement", "webdriver", "opener", "matchMedia", "trustedTypes",
  "HTMLMediaElement", "HTMLAnchorElement", "document", "yt", "outerWidth", "outerHeight", "innerWidth", "innerHeight",
  "Intl", "WebAssembly", "SharedArrayBuffer", "Atomics", "WeakRef", "FinalizationRegistry", "Reflect", "Proxy", "Symbol", "BigInt", "Promise", "Error", "JSON", "Array", "String", "RegExp", "Map", "WeakMap", "globalThis", "eval", "escape", "Iterator", "structuredClone", "queueMicrotask"];
var o = [], ws = /[ \n\r\t]+/g;
function fts(v) { try { return Function.prototype.toString.call(v).replace(ws, " ").slice(0, 70); } catch (e) { return "ERR " + e.message; } }
for (var i = 0; i < N.length; i++) {
  var v; try { v = globalThis[N[i]]; } catch (e) { v = "THROW"; }
  var d = typeof v;
  if (d === "function") d += " | " + fts(v) + " | len=" + v.length + " name=" + v.name + " protoKeys=" + (v.prototype ? Object.getOwnPropertyNames(v.prototype).length : "-") + " ownKeys=" + Object.getOwnPropertyNames(v).join(",").slice(0, 300);
  else if (d === "object" && v) d += " " + Object.prototype.toString.call(v) + " keys=" + Object.getOwnPropertyNames(v).join(",").slice(0, 200);
  o.push(N[i] + ": " + d);
}
o.push("Math.max: " + fts(Math.max));
o.push("raw Math.max: " + JSON.stringify(String(Math.max)));
o.push("bound: " + fts(function () {}.bind(null)));
o.push("class: " + fts(class A { m() {} }));
o.push("arrow: " + fts((a) => a));
o.push("getter: " + fts(Object.getOwnPropertyDescriptor(Navigator.prototype, "plugins").get));
o.push("stack: " + JSON.stringify((function () { try { null.x; } catch (e) { return String(e.stack).slice(0, 200); } })()));
o.push("errKeys: " + Object.getOwnPropertyNames(new Error("x")).join(",") + " | proto " + Object.getOwnPropertyNames(Error.prototype).join(",") + " | Error " + Object.getOwnPropertyNames(Error).join(","));
o.push("date: " + String(new Date(0)) + " | " + new Date(0).toLocaleString() + " | tz " + new Date(0).getTimezoneOffset());
o.push("num: " + (0.1 + 0.2) + " " + (1e21) + " " + (123.456).toFixed(10) + " " + Math.tan(-1e300) + " " + Math.pow(Math.PI, -100) + " " + (1234.5678).toLocaleString());
o.push("fnProtoKeys: " + Object.getOwnPropertyNames(Function.prototype).join(","));
o.push("objKeys: " + Object.getOwnPropertyNames(Object).join(","));
o.push("windowKeys: " + Object.getOwnPropertyNames(globalThis).length);
return o.join("\n");
