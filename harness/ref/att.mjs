// PO-token integrity flow of the current WEB app, run in the bare-V8 reference with our DOM shim:
//   page challenge (window.ytAtN) -> BotGuard snapshot bound to {e: INTEGRITY_GENERATION, c: challenge}
//   -> Innertube att/log (returnIntegrityToken) -> minter.
// The server grades the snapshot: a real browser gets an 80-character integrity token, whose minted tokens the
// media servers accept; lower-grade environments get 84+ characters (accepted by timedtext only).
// Usage: node att.mjs [--video ID] [--trace] [--no-event-id] [--extra file.js ...] [--wait ms] [--n runs] [--dom none]
//   --trace   log every exception raised while BotGuard runs (V8 inspector, pause on all exceptions)
//   --extra   extra script(s) evaluated after dom.js and before the interpreter (shim experiments)
import inspector from "node:inspector";
import { spawnSync } from "node:child_process";
import { writeFileSync, mkdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "./net.mjs";
import { makeRuntime } from "./node-ref.mjs";

const args = process.argv.slice(2);
const arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const flag = (k) => args.includes("--" + k);
const extras = args.flatMap((a, i) => (a === "--extra" ? [args[i + 1]] : []));
const video = arg("video", "aqz-KE-bpKQ"), waitMs = +arg("wait", "0"), runs = +arg("n", "1");
export const UA_WEB = process.env.BT_UA || "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36";

export function parsePage(page) {
  const cfg = {};
  for (const m of page.matchAll(/ytcfg\.set\s*\(\s*(\{.+?\})\s*\)\s*;/g)) { try { Object.assign(cfg, JSON.parse(m[1])); } catch {} }
  const m = page.match(/window\.ytAtN\(\s*\{\s*'R'\s*:\s*'((?:[^'\\]|\\.)*)'/);
  const esc = { n: "\n", r: "\r", t: "\t", b: "\b", f: "\f", v: "\v", 0: "\0" };
  const att = m ? JSON.parse(m[1].replace(/\\x([0-9a-fA-F]{2})|\\u([0-9a-fA-F]{4})|\\(.)/g, (_, h, u, c) => (h || u ? String.fromCharCode(parseInt(h || u, 16)) : esc[c] ?? c))) : null;
  return { cfg, att };
}
export async function watchPage(vid) {
  const jar = new Map([["SOCS", "CAI"]]);
  const res = await fetch(`https://www.youtube.com/watch?v=${vid}&bpctr=9999999999&has_verified=1`, { headers: { "user-agent": UA_WEB, "accept-language": "en-US,en;q=0.9", cookie: "SOCS=CAI" } });
  for (const sc of res.headers.getSetCookie()) { const m = sc.match(/^([^=]+)=([^;]*)/); if (m) jar.set(m[1], m[2]); }
  return { ...parsePage(await res.text()), cookie: [...jar].map(([k, v]) => `${k}=${v}`).join("; ") };
}
// The att_* glue lives in harness/js/driver.js (shared with the native harness).

/** att/log request for a snapshot: headers and the JSON body split around the snapshot string. */
export function attRequest(pg) {
  const MARK = "@@SNAPSHOT@@";
  const body = JSON.stringify({ context: pg.cfg.INNERTUBE_CONTEXT, challenge: pg.att.challenge, engagementType: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", webResponse: MARK, returnIntegrityToken: true });
  const i = body.indexOf(JSON.stringify(MARK));
  return {
    pre: body.slice(0, i), post: body.slice(i + MARK.length + 2),
    headers: { "content-type": "application/json", origin: "https://www.youtube.com", "x-youtube-client-name": "1", "x-youtube-client-version": pg.cfg.INNERTUBE_CLIENT_VERSION, "x-goog-eom-visitor-id": pg.cfg.VISITOR_DATA, "x-youtube-bootstrap-logged-in": "false", cookie: pg.cookie },
  };
}

/** Writes everything a harness needs for the flow into <dir> (also the input of the native "att" scenario). */
export async function attPrepare({ video, pg, dir, eventId = true }) {
  mkdirSync(join(ROOT, dir), { recursive: true });
  const ch = pg.att.bgChallenge, iu = ch.interpreterUrl.privateDoNotAccessOrElseTrustedResourceUrlWrappedValue;
  writeFileSync(join(ROOT, dir, "botguard-interpreter.js"), await (await fetch(iu.startsWith("//") ? "https:" + iu : iu, { headers: { "user-agent": UA_WEB } })).text());
  writeFileSync(join(ROOT, dir, "botguard-challenge.json"), JSON.stringify({ interpreterHash: ch.interpreterHash, globalName: ch.globalName, program: ch.program }));
  const rq = attRequest(pg);
  writeFileSync(join(ROOT, dir, "att-page.json"), JSON.stringify({ url: "https://www.youtube.com/watch?v=" + video, eventId: eventId ? pg.cfg.EVENT_ID || "" : "", binding: { e: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", c: pg.att.challenge } }));
  writeFileSync(join(ROOT, dir, "att-headers.txt"), Object.entries(rq.headers).filter(([, v]) => v).map(([k, v]) => k + ": " + v + "\r\n").join(""));
  writeFileSync(join(ROOT, dir, "att-body-pre.txt"), rq.pre);
  writeFileSync(join(ROOT, dir, "att-body-post.txt"), rq.post);
  return rq;
}

/** Runs the whole flow once. Returns { info, token }. */
export async function attMint({ video, pg, dir, dom = ["dom-data.js", "dom-ifaces.js", "dom.js"], extraFiles = [], eventId = true, waitMs = 0, trace = null }) {
  const rq = await attPrepare({ video, pg, dir, eventId });
  const rt = makeRuntime(dom);
  if (eventId) rt.ev(`globalThis.yt = globalThis.yt || {}; yt.config_ = Object.assign(yt.config_ || {}, { EVENT_ID: ${JSON.stringify(pg.cfg.EVENT_ID || "")} });`, "page-globals.js");
  if (dom.length && !process.env.BT_NO_PAGE_URL) rt.ev(`__bt_set_url(${JSON.stringify("https://www.youtube.com/watch?v=" + video)})`, "page-url.js");
  for (const f of extraFiles) rt.ev(readFileSync(f, "utf8"), f);
  if (trace) trace.start();
  await rt.run(`bg_load("${dir}/botguard-interpreter.js")`);
  if (!process.env.BT_LATE_SNAPSHOT) rt.ev(`globalThis.__ATT_EARLY = ${JSON.stringify(JSON.stringify({ e: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", c: pg.att.challenge }))};`, "att-early.js");
  await rt.run(`att_init("${dir}/botguard-challenge.json", ${waitMs})`);
  const snap = (await rt.run(`att_snapshot(${JSON.stringify(JSON.stringify({ e: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", c: pg.att.challenge }))})`)).value;
  if (trace) trace.stop();
  const r = await fetch("https://www.youtube.com/youtubei/v1/att/log?prettyPrint=false", { method: "POST", body: rq.pre + JSON.stringify(snap) + rq.post, headers: { ...rq.headers, "user-agent": UA_WEB } });
  const ij = (await r.json()).integrityToken || {}, it = ij.integrityToken;
  const info = { ttlSecs: ij.estimatedTtlSecs ?? null, mintRefreshThreshold: ij.mintRefreshThreshold ?? null, itBytes: it ? Buffer.from(it.replace(/-/g, "+").replace(/_/g, "/").replace(/[.]/g, "="), "base64").length : 0, eventId, snapshotChars: snap.length, snapshotIsError: !snap.startsWith("$"), http: r.status, integrityChars: it ? it.length : 0, browserGrade: !!it && it.length === 80 };
  if (!it) return { info, token: null, rt };
  await rt.run(`att_minter(${JSON.stringify(it)})`);
  const token = (await rt.run(`att_mint(${JSON.stringify(video)})`)).value;
  return { info: { ...info, potChars: token.length }, token, rt, it };
}

/** Exception tracer: every throw (caught or not) while active, with the three innermost frames. */
export function makeTracer() {
  const session = new inspector.Session(); session.connect();
  const seen = new Map(); let on = false;
  session.on("Debugger.paused", ({ params }) => {
    if (on && params.reason === "exception" || params.reason === "promiseRejection") {
      const d = params.data || {}, fr = params.callFrames.slice(0, 3).map((f) => `${f.functionName || "?"}@${(f.url || "").split(/[\\/]/).pop().slice(0, 40)}:${f.location.lineNumber + 1}:${f.location.columnNumber}`).join(" < ");
      let locals = "";
      if (/^(TypeError|SyntaxError)/.test(String(d.description))) {
        // locals of the throwing frame: tells us which property / constructor name the program was after
        const sc = (params.callFrames[0].scopeChain || []).find((x) => x.type === "local");
        if (sc) session.post("Runtime.getProperties", { objectId: sc.object.objectId, ownProperties: true }, (e, r) => {
          if (!e) locals = r.result.map((p) => p.name + "=" + (p.value ? (p.value.type === "string" ? JSON.stringify(String(p.value.value).slice(0, 60)) : p.value.description ? String(p.value.description).split("\n")[0].slice(0, 60) : String(p.value.value)) : "?")).join(", ").slice(0, 700);
        });
      }
      if (/reading 'apply'|requires that 'this' be a Function/.test(String(d.description))) {
        // which object was the program holding? (frame 0 or 1 has it as `a`)
        for (const cf of params.callFrames.slice(0, 2)) session.post("Debugger.evaluateOnCallFrame", { callFrameId: cf.callFrameId, returnByValue: true,
          expression: "(function(){try{var o=a;var c=o&&o.constructor&&o.constructor.name;var own=o?Object.getOwnPropertyNames(o).slice(0,14).join(','):'';var pk=[];for(var k in o){pk.push(k);if(pk.length>14)break;}return 'a:'+Object.prototype.toString.call(o)+' ctor='+c+' own=['+own+'] in=['+pk.join(',')+'] isNav='+(typeof navigator!=='undefined'&&(o===navigator||o===Object.getPrototypeOf(navigator)))+' isDoc='+(typeof document!=='undefined'&&o===document)+' isGlobal='+(o===globalThis)+' LAST='+(globalThis.__lastGets||[]).join(' > ');}catch(e){return 'ERR '+e}})()" },
          (e, r) => { if (!e && r.result && typeof r.result.value === "string" && !/^ERR/.test(r.result.value)) locals += "\n        " + r.result.value.slice(0, 500); });
      }
      if (/reading 'apply'|is not a constructor|SyntaxError|reading '[xy]'|array length|z8p1|radix/.test(String(d.description))) {
        const cf = params.callFrames[0];
        session.post("Debugger.getScriptSource", { scriptId: cf.location.scriptId }, (e, r) => { if (!e) locals += " || SRC(" + r.scriptSource.length + ")@" + cf.location.columnNumber + ": " + r.scriptSource.slice(0, 700); });
        session.post("Debugger.evaluateOnCallFrame", { callFrameId: cf.callFrameId, returnByValue: true,
          expression: "(function(){try{var o=a;if(!o||typeof o!=='object')return 'a='+String(o);var out=[];for(var k in o){var v=o[k];var d=typeof v==='function'?('fn:'+Function.prototype.toString.call(v).slice(0,200)):Array.isArray(v)?('arr['+v.length+']:'+v.map(function(x){return typeof x==='object'&&x?Object.prototype.toString.call(x)+'/'+(x.constructor&&x.constructor.name)+'/keys='+Object.keys(x).slice(0,8):typeof x==='function'?'fn '+x.name:String(x)}).join('|')):(typeof v==='object'&&v?Object.prototype.toString.call(v)+'/'+(v.constructor&&v.constructor.name)+'/keys='+Object.keys(v).slice(0,12)+(v===globalThis?' GLOBAL':'')+(v===globalThis.navigator?' NAV':'')+(v===globalThis.document?' DOC':'')+' INKEYS='+(function(){var r=[];for(var q in v){r.push(q);if(r.length>25)break;}return r.join(',')})()+' tag='+v.tagName:String(v));out.push(k+'='+d);}return 'DETAIL '+out.join(' ;; ');}catch(e){return 'ERR '+e}})()" },
          (e, r) => { if (!e && r.result && typeof r.result.value === "string") locals += " || " + r.result.value.slice(0, 1500); });
      }
      const key = String(d.description || d.value || d.type).split("\n")[0].slice(0, 160) + "  [" + fr + "]" + (locals ? "\n        locals: " + locals : "");
      seen.set(key, (seen.get(key) || 0) + 1);
    }
    session.post("Debugger.resume");
  });
  session.post("Debugger.enable");
  return { start() { on = true; session.post("Debugger.setPauseOnExceptions", { state: "all" }); }, stop() { on = false; session.post("Debugger.setPauseOnExceptions", { state: "none" }); }, seen };
}

if (process.argv[1] && process.argv[1].replace(/\\/g, "/").endsWith("harness/ref/att.mjs")) {
  for (let i = 0; i < runs; i++) {
    const pg = await watchPage(video);
    if (!pg.att) { console.log(JSON.stringify({ error: "no page challenge" })); continue; }
    if (arg("exe")) {   // native engine harness: same files, its "att" scenario does snapshot + att/log + mint
      const dir = "build/work/att-native";
      await attPrepare({ video, pg, dir, eventId: !flag("no-event-id") });
      const r = spawnSync(arg("exe"), ["att", dir, "--bind", video, "--tokens", dir + "/tokens.txt", "--root", ROOT], { encoding: "utf8", maxBuffer: 1 << 26 });
      const st = r.stdout.trim().split(/\r?\n/).map((l) => { try { return JSON.parse(l); } catch { return { raw: l }; } });
      const it = st.find((s) => s.stage === "integrity_token"), bad = st.find((s) => s.ok === false);
      console.log(JSON.stringify({ engine: st[0]?.engine, arch: st[0]?.arch, itBytes: it?.integrity_bytes || 0, integrityChars: it?.integrity_chars || 0, snapshotChars: it?.snapshot_chars || 0, failed: bad ? bad.stage + ": " + bad.value : undefined,
        peakPrivateKb: Math.max(...st.map((s) => s.peak_private_kb || 0)), stages: st.map((s) => s.stage + ":" + Math.round(s.wall_ms)).join(" "), token: st.find((s) => s.stage === "mint_first")?.value }));
      if (flag("logs")) console.log(r.stderr.slice(0, 6000), st.find((s) => s.stage === "after_gc")?.value);
      continue;
    }
    const trace = flag("trace") ? makeTracer() : null;
    const { info, token, rt } = await attMint({ video, pg, dir: "build/work/att", dom: arg("dom") === "none" ? [] : undefined, extraFiles: extras, eventId: !flag("no-event-id"), waitMs, trace });
    console.log(JSON.stringify({ ...info, token }));
    if (trace) { const rows = [...trace.seen].sort((a, b) => b[1] - a[1]); console.log(`-- ${rows.length} distinct exceptions`); for (const [k, n] of rows) console.log(String(n).padStart(4), k); }
    if (flag("logs")) { console.log("missing globals:", JSON.stringify(Object.fromEntries(rt.missing))); console.log(rt.logs.slice(0, 150).join("\n")); const t = JSON.parse(rt.ev("__touched()")); for (const k of Object.keys(t)) if (!k.startsWith("GET document.hidden")) console.log(String(t[k]).padStart(6), k.slice(0, 200)); }
  }
}
