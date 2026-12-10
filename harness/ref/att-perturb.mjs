// Which sampled interface does the service dislike? One page challenge, graded repeatedly in the V8 reference:
// first as is (recording the interfaces the program samples), then once per sampled interface with that interface's
// property order perturbed (first own name moved to the end). Math.random is fixed so the one randomly chosen
// interface is the same in every run. A perturbed interface that costs a byte was judged correct before; one that
// costs nothing was already judged wrong (or is not judged).
// Usage: node harness/ref/att-perturb.mjs [--n pages] [--video ID] [--random 0.3] [--only A,B] [--pairs] [--kinds k1,k2] [--out file.jsonl]
//   --kinds  instead: perturb all nine judged interfaces at once, one run per kind of change: first|last|add|drop (names),
//            length|name|statics (constructor), enum|tag|proto (prototype), top (removed from the top window)
//   --only   perturb just these interfaces (default: every sampled one);  --pairs  also perturb the first two together
import inspector from "node:inspector";
import { appendFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "./net.mjs";
import { watchPage, attMint } from "./att.mjs";
import { HELPER, breakpointsFor } from "./optrace-common.mjs";
const args = process.argv.slice(2);
const arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const video = arg("video", "aqz-KE-bpKQ"), out = arg("out"), rc = +arg("random", "0.3");
const session = new inspector.Session(); session.connect();
session.on("Debugger.scriptParsed", ({ params }) => {
  if (params.url) return;
  session.post("Debugger.getScriptSource", { scriptId: params.scriptId }, (e, r) => {
    if (e) return;
    for (const bp of breakpointsFor(r.scriptSource)) session.post("Debugger.setBreakpoint", { location: { scriptId: params.scriptId, lineNumber: 0, columnNumber: bp.column }, condition: bp.condition }, () => {});
  });
});
session.on("Debugger.paused", () => session.post("Debugger.resume"));
session.post("Debugger.enable");
const hf = join(ROOT, "build", "work", "optrace-helper.js"); writeFileSync(hf, HELPER);
const xf = join(ROOT, "build", "work", "att-perturb-x.js");
const experiment = (names, kind = "first") => `(function () {
  var kind = ${JSON.stringify(kind)};
  var f = function random() { return ${rc}; }; Math.random = __bt_native(f, "random");
  var names = ${JSON.stringify(names)}, P = HTMLIFrameElement.prototype, d = Object.getOwnPropertyDescriptor(P, "contentWindow"), g = d.get, done = [];
  Object.defineProperty(P, "contentWindow", { configurable: true, enumerable: d.enumerable, get: __bt_native(function () { var w = g.call(this);
    if (w && done.indexOf(w) < 0) { done.push(w); names.forEach(function (n) { try { var C = w[n], Q = C && C.prototype; if (!Q) return;
      var all = Object.getOwnPropertyNames(Q).filter(function (x) { return x !== "constructor"; });
      function move(o, k) { var dd = Object.getOwnPropertyDescriptor(o, k); if (!dd || !dd.configurable) { __host_log("perturb: cannot move " + n + "." + k); return; } delete o[k]; Object.defineProperty(o, k, dd); }
      if (kind === "first") move(Q, all[0]);
      else if (kind === "last") { if (all.length > 1) { var l = all[all.length - 1], dl = Object.getOwnPropertyDescriptor(Q, l); delete Q[l]; var rest = Object.getOwnPropertyNames(Q).map(function (x) { return [x, Object.getOwnPropertyDescriptor(Q, x)]; }); rest.forEach(function (r) { if (r[1].configurable) delete Q[r[0]]; }); Object.defineProperty(Q, l, dl); rest.forEach(function (r) { if (r[1].configurable) Object.defineProperty(Q, r[0], r[1]); }); } }
      else if (kind === "add") Object.defineProperty(Q, "zzExtra", { value: 1, configurable: true, enumerable: true, writable: true });
      else if (kind === "drop") delete Q[all[all.length - 1]];
      else if (kind === "length") Object.defineProperty(C, "length", { value: C.length + 1, configurable: true });
      else if (kind === "name") Object.defineProperty(C, "name", { value: n + "X", configurable: true });
      else if (kind === "statics") Object.defineProperty(C, "zzStatic", { value: 1, configurable: true, enumerable: true, writable: true });
      else if (kind === "enum") all.forEach(function (x) { var dd = Object.getOwnPropertyDescriptor(Q, x); if (dd.configurable) { dd.enumerable = !dd.enumerable; Object.defineProperty(Q, x, dd); } });
      else if (kind === "tag") Object.defineProperty(Q, Symbol.toStringTag, { value: n + "X", configurable: true });
      else if (kind === "proto") Object.setPrototypeOf(Q, Object.prototype);
      else if (kind === "top") { /* handled below */ }
      } catch (e) { __host_log("perturb " + n + ": " + e); } }); }
    return w; }, "get contentWindow") });
  if (kind === "top") names.forEach(function (n) { try { delete globalThis[n]; } catch (e) {} });
})();`;
async function grade(pg, names, kind) {
  writeFileSync(xf, experiment(names, kind));
  const { info, rt } = await attMint({ video, pg, dir: "build/work/att-perturb", extraFiles: [xf, hf] });
  const log = JSON.parse(rt.ev("__TRLOG()"));
  return { grade: info.itBytes, sampled: log.filter((x) => /fn:getOwnPropertyNames \[/.test(x)).map((x) => x.replace(/^.*fn:getOwnPropertyNames \[<?(proto )?|>?\]$/g, "")) };
}
for (let p = 0; p < +arg("n", "1"); p++) {
  const row = { page: p, random: rc };
  try {
    const pg = await watchPage(video);
    if (!pg.att) throw new Error("no page challenge");
    const base = await grade(pg, []);
    row.base = base.grade; row.sampled = base.sampled; row.again = (await grade(pg, [])).grade; row.perturbed = {};
    const list = (arg("only") ? arg("only").split(",") : [...new Set(base.sampled)]).filter((n) => n !== "Window" && /^[A-Z]\w+$/.test(n));
    if (arg("kinds")) { // every judged interface (the nine after the random one) perturbed in one way per run
      const nine = [...new Set(base.sampled.slice(2, -4))].filter((n) => /^[A-Z]\w+$/.test(n)); row.kinds = {};
      for (const k of arg("kinds").split(",")) row.kinds[k] = (await grade(pg, nine, k)).grade;
    } else
    for (const n of list) row.perturbed[n] = (await grade(pg, [n])).grade;
    if (args.includes("--pairs") && list.length > 1) row.pair = { names: list.slice(0, 2), grade: (await grade(pg, list.slice(0, 2))).grade };
  } catch (e) { row.error = String(e.message).slice(0, 160); }
  console.log(JSON.stringify(row));
  if (out) appendFileSync(join(ROOT, out), JSON.stringify(row) + "\n");
}
process.exit(0);
