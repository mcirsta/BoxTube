// Control for att.mjs: the same integrity flow with jsdom as the DOM (BotGuard evaluated inside the jsdom window).
// Usage: node att-jsdom.mjs [--video ID] [--visual]
import { JSDOM } from "jsdom";
import { watchPage, UA_WEB } from "./att.mjs";
const args = process.argv.slice(2), video = args.includes("--video") ? args[args.indexOf("--video") + 1] : "aqz-KE-bpKQ";
const pg = await watchPage(video);
const ch = pg.att.bgChallenge, iu = ch.interpreterUrl.privateDoNotAccessOrElseTrustedResourceUrlWrappedValue;
const interp = await (await fetch(iu.startsWith("//") ? "https:" + iu : iu, { headers: { "user-agent": UA_WEB } })).text();
const dom = new JSDOM('<!DOCTYPE html><html lang="en"><head><title>x</title></head><body></body></html>', { url: `https://www.youtube.com/watch?v=${video}`, referrer: "https://www.youtube.com/", userAgent: UA_WEB, runScripts: "outside-only", pretendToBeVisual: args.includes("--visual") });
const w = dom.window;
w.yt = { config_: { EVENT_ID: pg.cfg.EVENT_ID } };
w.eval(interp);
const vm = w[ch.globalName], webPo = [];
const snap = await new Promise((res, rej) => { setTimeout(() => rej(new Error("timeout")), 20000);
  vm.a(ch.program, (a) => a((r) => res(r), [{ e: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", c: pg.att.challenge }, undefined, webPo, undefined]), true, undefined, () => {}, [[], []], "", false, [() => {}, () => {}, () => {}, () => {}], undefined); });
const r = await fetch("https://www.youtube.com/youtubei/v1/att/log?prettyPrint=false", { method: "POST",
  body: JSON.stringify({ context: pg.cfg.INNERTUBE_CONTEXT, challenge: pg.att.challenge, engagementType: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", webResponse: snap, returnIntegrityToken: true }),
  headers: { "content-type": "application/json", "user-agent": UA_WEB, origin: "https://www.youtube.com", "x-youtube-client-name": "1", "x-youtube-client-version": pg.cfg.INNERTUBE_CLIENT_VERSION, "x-goog-eom-visitor-id": pg.cfg.VISITOR_DATA, "x-youtube-bootstrap-logged-in": "false", cookie: pg.cookie } });
const it = (await r.json()).integrityToken?.integrityToken;
console.log(JSON.stringify({ dom: "jsdom", visual: args.includes("--visual"), snapshotChars: snap.length, snapshotIsError: !snap.startsWith("$"), http: r.status, integrityChars: it ? it.length : 0, itBytes: it ? Buffer.from(it.replace(/-/g, "+").replace(/_/g, "/").replace(/[.]/g, "="), "base64").length : 0 }));
process.exit(0);
