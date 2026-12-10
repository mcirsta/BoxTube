// Grades fresh page challenges in the V8 reference and records, for each, which interfaces the BotGuard program
// sampled (the objects it passed to Object.getOwnPropertyNames) and what it read, so grades can be correlated with
// the sample. Uses the non-pausing op tracer (optrace-common.mjs); the op source is not modified.
// Usage: node harness/ref/att-sample.mjs [--n pages] [--video ID] [--ifaces file] [--extra file.js ...] [--out file.jsonl] [--logs dir]
//   --logs    keep each challenge's full op trace in this directory, named g<grade>-<time>.json
//   --random  comma-separated constants in [0,1): each page challenge is graded once per constant with Math.random
//             fixed to it, which fixes the sample (same challenge, different sample: is the grade the sample's doing?)
//   --ifaces  interface data to load instead of harness/js/dom-ifaces.js (path relative to the repository root);
//             set env BT_UA to the matching User-Agent
import inspector from "node:inspector";
import { appendFileSync, mkdirSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "./net.mjs";
import { watchPage, attMint, UA_WEB } from "./att.mjs";
import { HELPER, breakpointsFor } from "./optrace-common.mjs";
const args = process.argv.slice(2);
const arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const extras = args.flatMap((a, i) => (a === "--extra" ? [args[i + 1]] : []));
const video = arg("video", "aqz-KE-bpKQ"), out = arg("out"), ifaces = arg("ifaces");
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
const dom = ["dom-data.js", ifaces ? "../../" + ifaces : "dom-ifaces.js", "dom.js"];
const randoms = arg("random") ? arg("random").split(",") : [null];
const rf = join(ROOT, "build", "work", "att-sample-random.js");
for (let p = 0; p < +arg("n", "4"); p++) {
 let pg = null;
 for (const rc of randoms) {
  const row = { page: p, ua: /Chrome\/(\d+)/.exec(UA_WEB)[1], ifaces: ifaces || "default", extras, ...(rc === null ? {} : { random: +rc }) };
  try {
    if (!pg) pg = await watchPage(video);
    if (!pg.att) throw new Error("no page challenge");
    if (rc !== null) writeFileSync(rf, `(function () { var f = function random() { return ${+rc}; }; Math.random = typeof __bt_native === "function" ? __bt_native(f, "random") : f; })();`);
    const { info, rt } = await attMint({ video, pg, dir: "build/work/att-sample" + (arg("tag") || ""), dom, extraFiles: [...extras, ...(rc === null ? [] : [rf]), hf] });
    const log = JSON.parse(rt.ev("__TRLOG()"));
    row.grade = info.itBytes;
    if (arg("logs")) { mkdirSync(join(ROOT, arg("logs")), { recursive: true }); writeFileSync(join(ROOT, arg("logs"), `g${info.itBytes}-${Date.now()}.json`), JSON.stringify(log)); }
    row.sampled = log.filter((x) => /fn:getOwnPropertyNames \[/.test(x)).map((x) => x.replace(/^.*fn:getOwnPropertyNames \[<?(proto )?|>?\]$/g, ""));
    row.randoms = log.filter((x) => /fn:random \[/.test(x)).length;
    row.events = log.length;
    row.reads = log.filter((x) => /^(get|in) /.test(x)).map((x) => x.replace(/^(get|in) <\w+> \["?|"?\] => .*$/g, ""));
    row.stubs = JSON.parse(rt.ev("JSON.stringify(Object.keys(JSON.parse(__touched())).filter(function (k) { return /^stub /.test(k); }))"));
  } catch (e) { row.error = String(e.message).slice(0, 120); }
  console.log(JSON.stringify(row));
  if (out) appendFileSync(join(ROOT, out), JSON.stringify(row) + "\n");
 }
}
process.exit(0);
