// Offline re-runs of saved page challenges, with no request to YouTube. The grade itself cannot be had offline (it is
// the length of the integrity token att/log returns), but two things can:
//  - whether the program runs to the end or stops early. A program that stops early gets no integrity token; this
//    repeats per challenge and the same saved challenge can be replayed in real Chrome
//    (chrome-oracle.mjs --replay <dir> --optrace --regtrace) to compare traces of the very same program;
//  - the "type probes" (--probes): which expression.property pairs the program asked the type of.
// Runs in the V8 reference with the non-pausing op tracer (optrace-common.mjs).
// Usage:
//   node harness/ref/att-offline.mjs --capture 20 [--store build/work/challenges] [--video ID]   (1 page fetch each)
//   node harness/ref/att-offline.mjs [--store dir] [--only c003,c007] [--extra file.js ...] [--ifaces file] [--random 0.3]
//                                    [--probes] [--logs dir] [--out file.jsonl]
//   --probes   also trace register writes and list the type probes of each challenge
//   --random   fix Math.random (it only chooses the one interface that is not judged)
import inspector from "node:inspector";
import { appendFileSync, existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "./net.mjs";
import { makeRuntime } from "./node-ref.mjs";
import { HELPER, breakpointsFor, writeBreakpoint } from "./optrace-common.mjs";
const args = process.argv.slice(2);
const arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const flag = (k) => args.includes("--" + k);
const store = arg("store", "build/work/challenges"), video = arg("video", "aqz-KE-bpKQ"), out = arg("out");
mkdirSync(join(ROOT, store), { recursive: true });

if (arg("capture")) {
  const { watchPage, attPrepare, UA_WEB } = await import("./att.mjs");
  let n = readdirSync(join(ROOT, store)).filter((d) => /^c\d+$/.test(d)).length;
  for (let i = 0; i < +arg("capture"); i++) {
    const pg = await watchPage(video);
    if (!pg.att) { console.log("no page challenge"); continue; }
    const dir = `${store}/c${String(++n).padStart(3, "0")}`;
    await attPrepare({ video, pg, dir });
    writeFileSync(join(ROOT, dir, "meta.json"), JSON.stringify({ video, eventId: pg.cfg.EVENT_ID || "", challenge: pg.att.challenge, ua: UA_WEB, at: new Date().toISOString() }));
    console.log("saved", dir);
  }
  process.exit(0);
}

const session = new inspector.Session(); session.connect();
session.on("Debugger.scriptParsed", ({ params }) => {
  session.post("Debugger.getScriptSource", { scriptId: params.scriptId }, (e, r) => {
    if (e) return;
    const wb = flag("probes") && writeBreakpoint(r.scriptSource);
    if (wb) session.post("Debugger.setBreakpoint", { location: { scriptId: params.scriptId, lineNumber: wb.lineNumber, columnNumber: wb.columnNumber }, condition: wb.condition }, () => {});
    if (params.url) return;
    for (const bp of breakpointsFor(r.scriptSource)) session.post("Debugger.setBreakpoint", { location: { scriptId: params.scriptId, lineNumber: 0, columnNumber: bp.column }, condition: bp.condition }, () => {});
  });
});
session.on("Debugger.paused", () => session.post("Debugger.resume"));
session.post("Debugger.enable");
const hf = join(ROOT, "build", "work", "optrace-helper.js"); writeFileSync(hf, HELPER);
const extras = args.flatMap((a, i) => (a === "--extra" ? [args[i + 1]] : []));
const dom = ["dom-data.js", arg("ifaces") ? "../../" + arg("ifaces") : "dom-ifaces.js", "dom.js"];

/** The "type probes" of a run (needs --probes): the program evaluates an expression such as document.createElement('img'),
 *  reads one property and folds the typeof of the value ("null" for null) into the key that decrypts its bytecode.
 *  A wrong type derails the program: it stops before its checks and no integrity token is issued. */
function probesOf(log) {
  const w = log.filter((x) => x.startsWith("mix")).map((x) => /-> r(\d+) = (\w+) (.*)$/.exec(x)).filter(Boolean), out = [];
  let expr = null;
  for (let i = 2; i < w.length; i++) {
    const str = (m) => (m[2] === "string" ? JSON.parse(m[3]) : null), t = str(w[i]);
    const e = str(w[i]); if (e && /^(window|document|navigator|screen|location|history|performance)\b|^new |\(/.test(e) && e.length < 120) expr = e;
    if (t && /^(string|number|boolean|function|object|undefined|null|symbol|bigint)$/.test(t) && str(w[i - 2]) && expr) out.push({ expr, prop: str(w[i - 2]), type: t });
  }
  return out;
}

/** One offline run of a saved challenge. Returns { grade, sampled, log }. */
export async function runSaved(dir, { extraJs = [], files = extras } = {}) {
  const meta = JSON.parse(readFileSync(join(ROOT, dir, "meta.json"), "utf8"));
  const rt = makeRuntime(dom);
  rt.ev(`globalThis.yt = globalThis.yt || {}; yt.config_ = Object.assign(yt.config_ || {}, { EVENT_ID: ${JSON.stringify(meta.eventId)} });`, "page-globals.js");
  rt.ev(`__bt_set_url(${JSON.stringify("https://www.youtube.com/watch?v=" + meta.video)})`, "page-url.js");
  if (arg("random")) rt.ev(`(function () { var f = function random() { return ${+arg("random")}; }; Math.random = __bt_native(f, "random"); })();`, "random.js");
  for (const f of files) rt.ev(readFileSync(f, "utf8"), f);
  for (const js of extraJs) rt.ev(js, "extra.js");
  rt.ev(HELPER, "optrace-helper.js");
  const ch = JSON.stringify(JSON.stringify({ e: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", c: meta.challenge }));
  await rt.run(`bg_load("${dir}/botguard-interpreter.js")`);
  rt.ev(`globalThis.__ATT_EARLY = ${ch};`, "att-early.js");
  await rt.run(`att_init("${dir}/botguard-challenge.json", 0)`);
  const snap = (await rt.run(`att_snapshot(${ch})`)).value;
  const log = JSON.parse(rt.ev("__TRLOG()"));
  const grade = 0;
  return { grade, snapshotChars: snap ? snap.length : 0, events: log.filter((x) => !x.startsWith("mix")).length, log, probes: probesOf(log),
    sampled: log.filter((x) => /fn:getOwnPropertyNames \[/.test(x)).map((x) => x.replace(/^.*fn:getOwnPropertyNames \[<?(proto )?|>?\]( ::.*)?$/g, "")) };
}

const dirs = readdirSync(join(ROOT, store)).filter((d) => /^c\d+$/.test(d) && existsSync(join(ROOT, store, d, "meta.json")) && (!arg("only") || arg("only").split(",").includes(d))).sort();
const tally = {};
for (const d of dirs) {
  const row = { challenge: d, extras, ifaces: arg("ifaces") || "default" };
  try {
    const r = await runSaved(`${store}/${d}`);
    row.complete = r.events > 100; row.events = r.events; row.sampled = r.sampled; if (flag("probes")) row.probes = r.probes.map((q) => `${q.expr} . ${q.prop} : ${q.type}`);
    if (arg("logs")) { mkdirSync(join(ROOT, arg("logs")), { recursive: true }); writeFileSync(join(ROOT, arg("logs"), `${d}.json`), JSON.stringify(r.log)); }
  } catch (e) { row.error = String(e.message).slice(0, 160); }
  const key = row.error ? "error" : row.complete ? "complete" : "stopped early"; tally[key] = (tally[key] || 0) + 1;
  console.log(JSON.stringify(row));
  if (out) appendFileSync(join(ROOT, out), JSON.stringify(row) + "\n");
}
console.log(JSON.stringify({ challenges: dirs.length, ...tally }));
process.exit(0);
