// Op trace of the BotGuard program in the Node reference (our shim). Writes build/work/optrace-node.json.
import inspector from "node:inspector";
import { writeFileSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "./net.mjs";
import { watchPage, attMint } from "./att.mjs";
import { HELPER, breakpointsFor } from "./optrace-common.mjs";
const session = new inspector.Session(); session.connect();
let nBp = 0, nScripts = 0;
session.on("Debugger.scriptParsed", ({ params }) => {
  if (params.url) return; nScripts++;
  session.post("Debugger.getScriptSource", { scriptId: params.scriptId }, (e, r) => {
    if (e) return;
    for (const bp of breakpointsFor(r.scriptSource)) session.post("Debugger.setBreakpoint", { location: { scriptId: params.scriptId, lineNumber: 0, columnNumber: bp.column }, condition: bp.condition }, (e2) => { if (!e2) nBp++; });
  });
});
session.on("Debugger.paused", () => session.post("Debugger.resume"));
session.post("Debugger.enable");
const pg = await watchPage("aqz-KE-bpKQ");
const hf = join(ROOT, "build", "work", "optrace-helper.js"); writeFileSync(hf, HELPER);
const { info, rt } = await attMint({ video: "aqz-KE-bpKQ", pg, dir: "build/work/att", extraFiles: [...process.argv.flatMap((a, i, v) => (a === "--extra" ? [v[i + 1]] : [])), hf] });
const log = JSON.parse(rt.ev("__TRLOG()"));
writeFileSync(join(ROOT, "build", "work", "optrace-node.json"), JSON.stringify(log, null, 0));
console.log(JSON.stringify({ itBytes: info.itBytes, scripts: nScripts, breakpoints: nBp, events: log.length,
  sampled: log.filter((x) => /fn:getOwnPropertyNames \[/.test(x)).map((x) => x.replace(/^.*fn:getOwnPropertyNames \[<?|>?\]$/g, "")),
  reads: log.filter((x) => /^(get|in) /.test(x) || /fn:(getOwnPropertyDescriptor|enumerateDevices|query|getLayoutMap|requestAdapter|getContext|getExtension|getParameter)/.test(x)).map((x) => x.replace(/^call /, "").slice(0, 70)) }));
