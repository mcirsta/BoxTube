// Real-browser oracle for the PO-token integrity flow: drives a local headless Chrome over the DevTools pipe
// (no listening port), loads a logged-out watch page with its own scripts disabled, runs OUR glue (att.mjs GLUE
// call shape) against the page challenge, posts att/log from the page and reports the grade, the snapshot size and
// every exception thrown inside the BotGuard VM. Compare with `node att.mjs --trace` to see what our shim does
// differently from a browser.
// Usage: node chrome-oracle.mjs [--video ID] [--pre file.js] [--chrome path] [--headful] [--no-trace]
//   --replay dir   run a challenge saved by att-offline.mjs --capture instead of the page's own (with --optrace: compare
//           build/work/optrace-chrome.json with the shim's trace of the same program); nothing is sent to att/log
//   --regtrace  with --optrace: also log every VM register write ("mix ... -> r<reg> = value") into the op trace
//   --pctrace   with --optrace: also log every VM instruction as pc:opcode to build/work/pctrace-chrome.txt
//   --save dir  write the page's challenge, ytcfg and cookies to <dir>/page.json (input of att-pair.mjs)
//   --pre   script evaluated in the page before the interpreter is loaded (degrade the browser toward the shim)
import { spawn } from "node:child_process";
import { readFileSync, mkdirSync, rmSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "./net.mjs";
import { writeFileSync } from "node:fs";
import { HELPER, breakpointsFor, pcBreakpoint, writeBreakpoint } from "./optrace-common.mjs";

const args = process.argv.slice(2);
const arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const flag = (k) => args.includes("--" + k);
const video = arg("video", "aqz-KE-bpKQ");
const chromePath = arg("chrome", "C:/Program Files/Google/Chrome/Application/chrome.exe");
const pres = args.flatMap((a, i) => (a === "--pre" ? [readFileSync(args[i + 1], "utf8")] : []));
const profile = join(ROOT, "build", "work", "chrome-oracle-profile");
rmSync(profile, { recursive: true, force: true }); mkdirSync(profile, { recursive: true });

const child = spawn(chromePath, [flag("headful") ? "--window-position=-2400,-2400" : "--headless=new", "--remote-debugging-pipe", "--no-first-run", "--no-default-browser-check",
  "--disable-extensions", "--disable-blink-features=AutomationControlled", "--disable-sync", "--mute-audio", "--window-size=1280,800", `--user-data-dir=${profile}`, "about:blank"], { stdio: ["ignore", "ignore", "ignore", "pipe", "pipe"] });
let nextId = 1, buf = Buffer.alloc(0); const pending = new Map(), handlers = [];
child.stdio[4].on("data", (d) => {
  buf = Buffer.concat([buf, d]);
  for (let i; (i = buf.indexOf(0)) >= 0;) {
    const msg = JSON.parse(buf.subarray(0, i).toString("utf8")); buf = buf.subarray(i + 1);
    if (msg.id && pending.has(msg.id)) { const { res, rej } = pending.get(msg.id); pending.delete(msg.id); msg.error ? rej(new Error(msg.error.message)) : res(msg.result); }
    else for (const h of handlers) h(msg);
  }
});
const send = (method, params = {}, sessionId) => new Promise((res, rej) => { const id = nextId++; pending.set(id, { res, rej }); child.stdio[3].write(JSON.stringify({ id, method, params, sessionId }) + "\0"); });
const DETAIL = "(function(){try{" +
  "var d=function(v){try{return typeof v==='function'?'fn<'+Function.prototype.toString.call(v).split('{')[0].slice(0,70)+'>':typeof v==='string'?JSON.stringify(v.slice(0,80)):Array.isArray(v)?'['+v.map(d).join(',')+']':v&&typeof v==='object'?Object.prototype.toString.call(v)+(v===globalThis?'=GLOBAL':'')+'{'+Object.keys(v).slice(0,6)+'}':String(v)}catch(e){return '?'+e}};" +
  "var o=typeof a==='object'&&a&&('rQ' in a||'EZ' in a)?a:typeof X==='object'&&X&&('rQ' in X||'EZ' in X)?X:null;" +
  "if(!o)return 'locals a='+d(typeof a==='undefined'?undefined:a)+' b='+d(typeof b==='undefined'?undefined:b)+' I='+d(typeof I==='undefined'?undefined:I)+' W='+d(typeof W==='undefined'?undefined:W);" +
  "return 'recv='+d(o.EZ)+' fn='+d(o.rQ)+' args='+d(o.Y);}catch(e){return 'ERR '+e}})()";
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const done = (code) => { try { child.kill(); } catch {} setTimeout(() => process.exit(code), 300); };

try {
  const { targetInfos } = await send("Target.getTargets");
  const page = targetInfos.find((t) => t.type === "page");
  const { sessionId: S } = await send("Target.attachToTarget", { targetId: page.targetId, flatten: true });
  const P = (m, p) => send(m, p, S);
  const ev = async (expression, awaitPromise = false) => {
    const r = await P("Runtime.evaluate", { expression, awaitPromise, returnByValue: true });
    if (r.exceptionDetails) throw new Error("page: " + (r.exceptionDetails.exception?.description || r.exceptionDetails.text));
    return r.result.value;
  };
  await P("Page.enable"); await P("Runtime.enable"); await P("Network.enable");
  const { product, userAgent } = await send("Browser.getVersion");
  const ua = userAgent.replace("HeadlessChrome", "Chrome");
  await P("Emulation.setUserAgentOverride", { userAgent: ua });
  await P("Network.setCookie", { name: "SOCS", value: "CAI", domain: ".youtube.com", path: "/", secure: true });
  await P("Emulation.setScriptExecutionDisabled", { value: true });      // the page's own scripts never run
  const loaded = new Promise((r) => handlers.push((m) => { if (m.method === "Page.loadEventFired") r(); }));
  await P("Page.navigate", { url: `https://www.youtube.com/watch?v=${video}&bpctr=9999999999&has_verified=1` });
  await Promise.race([loaded, sleep(30000)]);
  await P("Emulation.setScriptExecutionDisabled", { value: false });

  const parsed = await ev(`(function () {
    var html = Array.prototype.map.call(document.scripts, function (s) { return s.textContent; }).join("\\n;\\n"), cfg = {}, re = /ytcfg\\.set\\s*\\(\\s*(\\{.+?\\})\\s*\\)\\s*;/g, x;
    while ((x = re.exec(html))) { try { Object.assign(cfg, JSON.parse(x[1])); } catch (e) {} }
    var m = html.match(/window\\.ytAtN\\(\\s*\\{\\s*'R'\\s*:\\s*'((?:[^'\\\\]|\\\\.)*)'/), esc = { n: "\\n", r: "\\r", t: "\\t", b: "\\b", f: "\\f", v: "\\v", 0: "\\0" };
    var att = m ? JSON.parse(m[1].replace(/\\\\x([0-9a-fA-F]{2})|\\\\u([0-9a-fA-F]{4})|\\\\(.)/g, function (_, h, u, c) { return h || u ? String.fromCharCode(parseInt(h || u, 16)) : (c in esc ? esc[c] : c); })) : null;
    window.__o = { cfg: cfg, att: att };
    return { href: location.href, hasAtt: !!att, eventId: cfg.EVENT_ID, ver: cfg.INNERTUBE_CLIENT_VERSION, globalName: att && att.bgChallenge.globalName,
             iu: att && att.bgChallenge.interpreterUrl.privateDoNotAccessOrElseTrustedResourceUrlWrappedValue, webdriver: navigator.webdriver, hidden: document.hidden };
  })()`);
  if (!parsed.hasAtt) throw new Error("no page challenge: " + JSON.stringify(parsed));
  if (arg("save")) {   // the page's challenge and session, so the shim can be graded on the very same challenge (att-pair.mjs)
    const ck = (await P("Network.getCookies", { urls: ["https://www.youtube.com/"] })).cookies.map((c) => c.name + "=" + c.value).join("; ");
    mkdirSync(join(ROOT, arg("save")), { recursive: true });
    writeFileSync(join(ROOT, arg("save"), "page.json"), JSON.stringify({ ...JSON.parse(await ev("JSON.stringify(__o)")), cookie: ck, ua }));
  }
  const iu = parsed.iu.startsWith("//") ? "https:" + parsed.iu : parsed.iu;
  let interp;
  if (arg("replay")) {   // a challenge saved by att-offline.mjs --capture: same program as the shim ran, no att/log afterwards
    const rd = join(ROOT, arg("replay")), sc = JSON.parse(readFileSync(join(rd, "botguard-challenge.json"), "utf8")), sm = JSON.parse(readFileSync(join(rd, "meta.json"), "utf8"));
    interp = readFileSync(join(rd, "botguard-interpreter.js"), "utf8");
    await ev(`__o.att = { bgChallenge: { program: ${JSON.stringify(sc.program)}, globalName: ${JSON.stringify(sc.globalName)} }, challenge: ${JSON.stringify(sm.challenge)} }; true`);
  } else interp = await (await fetch(iu, { headers: { "user-agent": ua } })).text();
  await ev(`window.yt = window.yt || {}; yt.config_ = Object.assign(yt.config_ || {}, { EVENT_ID: ${flag("no-event-id") ? '""' : "__o.cfg.EVENT_ID"} }); true`);
  for (const p of pres) await ev(p + "\n;true");
  if (arg("eval")) { console.log(JSON.stringify(await ev(readFileSync(arg("eval"), "utf8"), true))); done(0); await sleep(5000); }

  const seen = new Map(), extra = []; let tracing = false;
  if (!flag("no-trace")) {
    await P("Debugger.enable");
    handlers.push((m) => {
      if (m.method !== "Debugger.paused" || m.sessionId !== S) return;
      const p = m.params;
      if (tracing && (p.reason === "exception" || p.reason === "promiseRejection")) {
        const d = p.data || {}, fr = p.callFrames.slice(0, 3).map((f) => `${f.functionName || "?"}@:${f.location.lineNumber + 1}:${f.location.columnNumber}`).join(" < ");
        const key = String(d.description || d.value || d.type).split("\n")[0].slice(0, 160) + "  [" + fr + "]";
        if (/^(TypeError|SyntaxError)/.test(String(d.description))) {
          P("Debugger.evaluateOnCallFrame", { callFrameId: p.callFrames[0].callFrameId, returnByValue: true, expression: DETAIL }).then(async (r) => {
            if (/:1:63 /.test(fr + " ") && !globalThis.__once) { globalThis.__once = 1; const cf = p.callFrames[0];
              const src = await P("Debugger.getScriptSource", { scriptId: cf.location.scriptId }); extra.push("SRC " + src.scriptSource.slice(0, 600));
              const sc = cf.scopeChain.find((x) => x.type === "local"); const props = await P("Runtime.getProperties", { objectId: sc.object.objectId, ownProperties: true });
              for (const q of props.result) { let dsc = q.value ? (q.value.description || String(q.value.value)) : "?";
                if (q.value && q.value.objectId) { const rr = await P("Runtime.callFunctionOn", { objectId: q.value.objectId, returnByValue: true, functionDeclaration: "function(){try{var c=this.constructor&&this.constructor.name;return Object.prototype.toString.call(this)+' ctor='+c+' own='+Object.getOwnPropertyNames(this).slice(0,12)+(this===document?' DOC':'')+(this===window?' WIN':'')+(typeof HTMLAnchorElement!=='undefined'&&this===HTMLAnchorElement.prototype?' ANCHORPROTO':'')}catch(e){return 'E'+e}}" }); dsc += " :: " + (rr.result && rr.result.value); }
                extra.push("LOCAL " + q.name + " = " + String(dsc).slice(0, 300)); } }
            const k2 = key + (r.result && typeof r.result.value === "string" ? " || " + r.result.value : " ?? " + JSON.stringify(r).slice(0, 300));
            seen.set(k2, (seen.get(k2) || 0) + 1);
          }).catch((e) => { const k3 = key + " !! " + e.message; seen.set(k3, (seen.get(k3) || 0) + 1); }).then(() => P("Debugger.resume").catch(() => {}));
          return;
        }
        seen.set(key, (seen.get(key) || 0) + 1);
      }
      P("Debugger.resume").catch(() => {});
    });
    await P("Debugger.setPauseOnExceptions", { state: "all" });
  }
  let nBp = 0;
  if (flag("optrace")) {      // op-level trace (see optrace-common.mjs); implies no exception trace
    await ev(HELPER + ";true");
    await P("Debugger.enable");
    handlers.push((m) => {
      if (m.method !== "Debugger.paused" || m.sessionId !== S) return;
      (async () => {
        try {
          const sid = m.params.data && m.params.data.scriptId;
          if (m.params.reason === "instrumentation" && sid && (!m.params.data.url || flag("pctrace") || flag("regtrace"))) {
            const r = await P("Debugger.getScriptSource", { scriptId: sid });
            if (flag("regtrace")) { const wb = writeBreakpoint(r.scriptSource); if (wb) { try { await P("Debugger.setBreakpoint", { location: { scriptId: sid, lineNumber: wb.lineNumber, columnNumber: wb.columnNumber }, condition: wb.condition }); nBp++; } catch (e) {} } }
            if (flag("pctrace")) { const pb = pcBreakpoint(r.scriptSource, flag("pckey")); if (pb) { try { await P("Debugger.setBreakpoint", { location: { scriptId: sid, lineNumber: pb.lineNumber, columnNumber: pb.columnNumber }, condition: pb.condition }); nBp++; } catch (e) {} } }
            for (const bp of breakpointsFor(r.scriptSource)) { try { await P("Debugger.setBreakpoint", { location: { scriptId: sid, lineNumber: 0, columnNumber: bp.column }, condition: bp.condition }); nBp++; } catch (e) {} }
          }
        } catch (e) {}
        P("Debugger.resume").catch(() => {});
      })();
    });
    await P("Debugger.setInstrumentationBreakpoint", { instrumentation: "beforeScriptExecution" });
  }
  tracing = true;
  await P("Runtime.evaluate", { expression: interp + "\n;true" });
  await ev(`window.__res = null; (function () {
    var ch = __o.att.bgChallenge, vm = window[ch.globalName], wp = []; window.__wp = wp;
    vm.a(ch.program, function (a, b, c, d) { a(function (r) { window.__res = r; }, [{ e: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", c: __o.att.challenge }, undefined, wp, undefined]); },
      true, undefined, function (a, b, c, d) {}, [[], []], "", false, [function (a, b) {}, function (a) {}, function (a) {}, function (a, b) {}], undefined);
  })(); true`);
  let snap = null; for (let i = 0; i < (flag("optrace") ? 600 : 100) && !snap; i++) { await sleep(100); snap = await ev("window.__res"); }
  tracing = false;
  if (!flag("no-trace")) await P("Debugger.setPauseOnExceptions", { state: "none" });
  if (!snap) throw new Error("no snapshot");
  if (flag("optrace")) { const log = JSON.parse(await ev("__TRLOG()")); writeFileSync(join(ROOT, "build", "work", "optrace-chrome.json"), JSON.stringify(log)); console.log(JSON.stringify({ optrace: log.length, breakpoints: nBp })); await P("Debugger.disable"); }
  if (flag("pctrace")) writeFileSync(join(ROOT, "build", "work", "pctrace-chrome.txt"), await ev("__TRPCLOG()"));
  if (arg("replay")) { console.log(JSON.stringify({ replay: arg("replay"), snapshotChars: snap.length })); done(0); await sleep(5000); }
  const out = await ev(`(async function () {
    var c = __o.cfg, r = await fetch("/youtubei/v1/att/log?prettyPrint=false", { method: "POST", credentials: "same-origin",
      headers: { "content-type": "application/json", "x-youtube-client-name": "1", "x-youtube-client-version": c.INNERTUBE_CLIENT_VERSION, "x-goog-eom-visitor-id": c.VISITOR_DATA, "x-youtube-bootstrap-logged-in": "false" },
      body: JSON.stringify({ context: c.INNERTUBE_CONTEXT, challenge: __o.att.challenge, engagementType: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", webResponse: window.__res, returnIntegrityToken: true }) });
    var j = await r.json(), it = j.integrityToken && j.integrityToken.integrityToken, tok = null;
    if (it) { try {
      var bin = atob(it.replace(/-/g, "+").replace(/_/g, "/").replace(/[.]/g, "=")), u = new Uint8Array(bin.length); for (var i = 0; i < bin.length; i++) u[i] = bin.charCodeAt(i);
      var minter = await window.__wp[0](u), res = await minter(new TextEncoder().encode(${JSON.stringify(video)})), s = ""; for (i = 0; i < res.length; i++) s += String.fromCharCode(res[i]);
      tok = btoa(s).replace(/[+]/g, "-").replace(/[/]/g, "_"); } catch (e) { tok = "ERR " + e; } }
    return { http: r.status, integrityChars: it ? it.length : 0, token: tok, it: it, raw: it ? undefined : JSON.stringify(j).slice(0, 300) };
  })()`, true);
  console.log(JSON.stringify({ browser: product, ua, pre: pres.length, webdriver: parsed.webdriver, hidden: parsed.hidden, snapshotChars: snap.length, snapshotIsError: !snap.startsWith("$"), itBytes: out.it ? Buffer.from(out.it.replace(/-/g, "+").replace(/_/g, "/").replace(/[.]/g, "="), "base64").length : 0, ...out, it: undefined, browserGrade: out.integrityChars === 80 }));
  if (!flag("no-trace")) { const rows = [...seen].sort((a, b) => b[1] - a[1]); console.log(`-- ${rows.length} distinct exceptions`); for (const [k, n] of rows) console.log(String(n).padStart(4), k); for (const e of extra) console.log(e); }
  done(0);
} catch (e) { console.error("oracle failed:", e.message); done(1); }
