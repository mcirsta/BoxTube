// Stage 7: live acceptance. Uses an engine harness binary (or the Node reference) to produce the
// signature/n transforms and content-bound PO tokens, then checks whether Google's servers actually
// serve the stream / honour the token. Networking for Innertube/GVS is done here (it is engine
// independent); the BotGuard integrity request is made natively by the harness itself.
//
// What is exercised (see report/notes-acceptance.md for what each proves):
//   gvs_*   plain HTTPS range requests on a format URL of --client (proves sig + n; shows whether `pot` is enforced there)
//   subs_*  WEB timedtext (subtitle) requests: empty body without a valid video-bound PO token, content with one
//   sabr_*  a few SABR/UMP requests on a WEB serverAbrStreamingUrl. The StreamProtectionStatus part is the media
//           server's explicit verdict on the PO token: 1 OK, 2 ATTESTATION_PENDING, 3 ATTESTATION_REQUIRED
//
// Usage: node accept.mjs --exe <bt-engine.exe|node> [--client mweb|web|tv|tv_simply|tv_downgraded|tv_samsung|web_embedded|android_vr]
//                        [--variant main|tcl|tv]       player build to solve with instead of the client's default
//                        [--player ID]                 player version to use instead of the one the page names
//                        [--cache DIR] [--break-player] solve through the harness' player cache (last-good fallback); see step 2b
//                        [--video ID] [--mb 6] [--itag N] [--out results.jsonl]
//                        [--pot-video ID]              video for the subs/SABR token checks (default aqz-KE-bpKQ; PO enforcement is per video)
//                        [--sabr-client web|same|none] client whose session is used for the subs/SABR checks (default web)
import { execFileSync } from "node:child_process";
import { writeFileSync, readFileSync, mkdirSync, appendFileSync, existsSync } from "node:fs";
import { join } from "node:path";
import { createHash } from "node:crypto";
import { ROOT, fetchChallenge, generateIT, harnessCmd } from "./net.mjs";
import { makeRuntime } from "./node-ref.mjs";
import { sabrProbe, sabrRebuild, SPS } from "./sabr.mjs";
import { attMint, attPrepare } from "./att.mjs";

const arg = (k, d) => { const i = process.argv.indexOf("--" + k); return i > 0 ? process.argv[i + 1] : d; };
const exe = arg("exe", "node"), clientKey = arg("client", "mweb"), videoId = arg("video", "dQw4w9WgXcQ"), wantMb = +arg("mb", "6");
const HX = harnessCmd(exe), EXE_PRE = HX.pre, EXE_ROOT = HX.root;      // --exe wsl:armv7 = the ARM build under QEMU
const saveMedia = arg("save-media", "");
const wantItag = +arg("itag", "0"), sabrClientArg = arg("sabr-client", "web"), potVideo = arg("pot-video", "aqz-KE-bpKQ");
const tag = (exe === "node" ? "node-ref" : exe.replace(/^.*[\\/]bt-/, "").replace(/\.exe$/, "")).replace(/^wsl:/, "quickjs-ng-linux-");
const work = `build/work/accept-${tag}-${clientKey}${arg("variant") ? "-" + arg("variant") : ""}`;
mkdirSync(join(ROOT, work), { recursive: true });

// Client definitions follow yt-dlp's INNERTUBE_CLIENTS (yt_dlp/extractor/youtube/_base.py, master fetched 2026-12-06).
//   boot    page used for cookies + ytcfg ("watch" = desktop watch page with the WEB user agent)
//   variant player JS used for sts + solving. yt-dlp forces the 8-digit-STS "tcl" build for tv / tv_downgraded /
//           tv_simply (FORCE_STS_V8). Sending the 5-digit sts of tv-player-ias.js with the current TVHTML5 7.x
//           client is what produced UNPLAYABLE "The page needs to be reloaded."
//   useCfg  send the page's whole INNERTUBE_CONTEXT (as yt-dlp does when it downloads a client config)
const UA_WEB = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36";
const UA_COBALT = "Mozilla/5.0 (ChromiumStylePlatform) Cobalt/25.lts.30.1034943-gold (unlike Gecko), Unknown_TV_Unknown_0/Unknown (Unknown, Unknown)";
const UA_SAFARI = "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/15.5 Safari/605.1.15,gzip(gfe)";
const CLIENTS = {
  mweb: { name: "MWEB", id: 2, version: "2.20260708.05.00", ua: "Mozilla/5.0 (iPad; CPU OS 16_7_10 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/16.6 Mobile/15E148 Safari/604.1,gzip(gfe)", boot: "watch", variant: "main" },
  web: { name: "WEB", id: 1, version: "2.20260708.00.00", ua: UA_WEB, boot: "watch", variant: "main" },
  tv: { name: "TVHTML5", id: 7, version: "7.20260707.07.00", ua: UA_COBALT, boot: "tv", variant: "tcl", useCfg: true },
  tv_downgraded: { name: "TVHTML5", id: 7, version: "5.20260707", ua: "Mozilla/5.0 (ChromiumStylePlatform) Cobalt/Version", boot: "tv", variant: "tcl" },
  tv_samsung: { name: "TVHTML5", id: 7, version: "5.20260707", ua: "Mozilla/5.0 (SMART-TV; Linux; Tizen 2.4.0) AppleWebKit/538.1 (KHTML, like Gecko) Version/2.4.0 TV Safari/538.1", boot: "tv", variant: "tv", extra: { deviceMake: "Samsung", deviceModel: "UKS9800", osName: "Tizen", osVersion: "2.4.0" } },
  tv_simply: { name: "TVHTML5_SIMPLY", id: 75, version: "1.0", ua: UA_COBALT, boot: "watch", variant: "tcl" },
  web_embedded: { name: "WEB_EMBEDDED_PLAYER", id: 56, version: "2.20260708.00.00", ua: UA_SAFARI, boot: "embed", variant: "tcl", useCfg: true, embedded: true },
  android_vr: { name: "ANDROID_VR", id: 28, version: "1.65.10", ua: "com.google.android.apps.youtube.vr.oculus/1.65.10 (Linux; U; Android 12L; eureka-user Build/SQ3A.220605.009.A1) gzip", boot: "watch", variant: null, extra: { deviceMake: "Oculus", deviceModel: "Quest 3", androidSdkVersion: 32, osName: "Android", osVersion: "12L" } },
};
const VARIANTS = { main: "player_ias.vflset/en_US/base.js", tcl: "player_ias_tcl.vflset/en_US/base.js", tv: "tv-player-ias.vflset/tv-player-ias.js" };
const cacheDir = arg("cache", null);
const cacheRun = (more) => { let txt; try { txt = execFileSync(HX.cmd, [...EXE_PRE, "player-cache", cacheDir, ...more, ...(process.argv.includes("--cache-retry") ? ["--retry"] : []), "--root", EXE_ROOT], { encoding: "utf8", maxBuffer: 1 << 26 }); } catch (e) { txt = String(e.stdout || ""); }
  return txt.split("\n").filter((l) => l.startsWith("{")).map((l) => JSON.parse(l)); };
const C = CLIENTS[clientKey];
if (arg("variant")) C.variant = arg("variant");   // solve with (and send the sts of) another player build than the client's default
const result = { when: new Date().toISOString(), engine: tag, client: clientKey, videoId, steps: {} };
const step = (k, v) => { result.steps[k] = v; console.log(k.padEnd(22), JSON.stringify(v)); };

// ---- small helpers -------------------------------------------------------------------------------
function ytcfgOf(page) {
  const out = {};
  for (const m of page.matchAll(/ytcfg\.set\s*\(\s*(\{.+?\})\s*\)\s*;/g)) { try { Object.assign(out, JSON.parse(m[1])); } catch {} }
  return out;
}
/** The attestation challenge the WEB page embeds as window.ytAtN({'R': '<GetAttestationChallenge response>', ...}). */
function attChallengeOf(page) {
  const m = page.match(/window\.ytAtN\(\s*\{\s*'R'\s*:\s*'((?:[^'\\]|\\.)*)'/);
  if (!m) return null;
  const esc = { n: "\n", r: "\r", t: "\t", b: "\b", f: "\f", v: "\v", 0: "\0" };
  const raw = m[1].replace(/\\x([0-9a-fA-F]{2})|\\u([0-9a-fA-F]{4})|\\(.)/g, (_, h, u, c) => (h || u ? String.fromCharCode(parseInt(h || u, 16)) : esc[c] ?? c));
  try { const j = JSON.parse(raw); return j.bgChallenge && j.challenge ? j : null; } catch { return null; }
}
/** One guest session: cookie jar + ytcfg from a bootstrap page. */
async function bootstrap(kind, ua, vid) {
  const jar = new Map([["SOCS", "CAI"]]);
  const cookieHeader = () => [...jar].map(([k, v]) => `${k}=${v}`).join("; ");
  const url = { tv: "https://www.youtube.com/tv", embed: `https://www.youtube.com/embed/${vid}?html5=1`, watch: `https://www.youtube.com/watch?v=${vid}&bpctr=9999999999&has_verified=1` }[kind];
  const headers = { "user-agent": kind === "watch" ? UA_WEB : ua, "accept-language": "en-US,en;q=0.9", cookie: cookieHeader() };
  if (kind === "embed") headers.referer = "https://www.reddit.com/";
  const res = await fetch(url, { headers });
  for (const sc of res.headers.getSetCookie()) { const m = sc.match(/^([^=]+)=([^;]*)/); if (m) jar.set(m[1], m[2]); }
  const page = await res.text();
  const cfg = ytcfgOf(page);
  // visitorData is ~550 characters today (base64 of a ~415 byte protobuf: 11-char visitor id, timestamp and a
  // large rollout blob). That is what Google sends; it is not a parsing artefact.
  const visitorData = cfg.VISITOR_DATA || cfg.INNERTUBE_CONTEXT?.client?.visitorData || (page.match(/"VISITOR_DATA":"([^"]+)"/) || page.match(/"visitorData":"([^"]+)"/) || [])[1];
  const playerId = (page.match(/\/s\/player\/([0-9a-f]{8})\//) || [])[1];
  let initialPr = null;
  if (kind === "watch") { const m = page.match(/ytInitialPlayerResponse\s*=\s*(\{.+?\})\s*;\s*(?:var\s|<\/script)/s); if (m) { try { initialPr = JSON.parse(m[1]); } catch {} } }
  return { url, jar, cookieHeader, cfg, visitorData, playerId, pagePlayer: [...new Set([...page.matchAll(/\/s\/player\/[0-9a-f]{8}\/([\w.-]+\/(?:[\w-]+\/)?[\w-]+\.js)/g)].map((m) => m[1]))], initialPr, att: kind === "watch" ? attChallengeOf(page) : null, pageVersion: cfg.INNERTUBE_CLIENT_VERSION || cfg.INNERTUBE_CONTEXT?.client?.clientVersion };
}
async function playerJs(playerId, variant) {
  const rel = `${work}/player-${playerId}-${variant}.js`;
  if (!existsSync(join(ROOT, rel))) {
    const r = await fetch(`https://www.youtube.com/s/player/${playerId}/${VARIANTS[variant]}`);
    if (!r.ok) throw new Error(`player JS ${variant} HTTP ${r.status}`);
    writeFileSync(join(ROOT, rel), Buffer.from(await r.arrayBuffer()));
  }
  const src = readFileSync(join(ROOT, rel), "utf8");
  return { rel, src, sts: +(src.match(/(?:signatureTimestamp|sts)\s*:\s*(\d{5,8})/) || [])[1] };
}
async function innertubePlayer(cl, sess, sts, vid) {
  let client;
  if (cl.useCfg && sess.cfg.INNERTUBE_CONTEXT?.client?.clientName === cl.name) {
    client = structuredClone(sess.cfg.INNERTUBE_CONTEXT.client);
    if (client.configInfo) delete client.configInfo.appInstallData;      // yt-dlp #12563 workaround (logged-out tv DRM experiment)
  } else client = { clientName: cl.name, clientVersion: cl.version, userAgent: cl.ua, ...(cl.extra || {}), visitorData: sess.visitorData };
  Object.assign(client, { hl: "en", timeZone: "UTC", utcOffsetMinutes: 0 });
  const context = { client };
  const cpc = { html5Preference: "HTML5_PREF_WANTS" };
  if (sts) cpc.signatureTimestamp = sts;
  if (cl.embedded) {
    context.thirdParty = { embedUrl: "https://www.reddit.com/" };
    const ehf = sess.cfg.WEB_PLAYER_CONTEXT_CONFIGS?.WEB_PLAYER_CONTEXT_CONFIG_ID_EMBEDDED_PLAYER?.encryptedHostFlags;
    if (ehf) cpc.encryptedHostFlags = ehf;
  }
  const body = { context, videoId: vid, playbackContext: { contentPlaybackContext: cpc }, contentCheckOk: true, racyCheckOk: true };
  const pr = await (await fetch("https://www.youtube.com/youtubei/v1/player?prettyPrint=false", {
    method: "POST", body: JSON.stringify(body),
    headers: { "content-type": "application/json", "user-agent": client.userAgent || cl.ua, origin: "https://www.youtube.com", "x-youtube-client-name": String(cl.id), "x-youtube-client-version": client.clientVersion, "x-goog-visitor-id": sess.visitorData, cookie: sess.cookieHeader() },
  })).json();
  const sd = pr.streamingData || {};
  const fmts = (sd.adaptiveFormats || []).concat(sd.formats || []);
  return { pr, sd, fmts, clientVersion: client.clientVersion, client,
    summary: { playability: pr.playabilityStatus?.status, reason: pr.playabilityStatus?.reason, formats: fmts.length, withUrl: fmts.filter((f) => f.url).length, withCipher: fmts.filter((f) => f.signatureCipher).length, sabrUrl: !!sd.serverAbrStreamingUrl, hls: !!sd.hlsManifestUrl, dash: !!sd.dashManifestUrl,
      drm: !!(sd.licenseInfos || sd.drmParams) || fmts.some((f) => f.drmFamilies), drmFormats: fmts.filter((f) => f.drmFamilies).length, captionTracks: pr.captions?.playerCaptionsTracklistRenderer?.captionTracks?.length || 0, clientVersion: client.clientVersion, sts: sts || null } };
}
const flipAt = (s, i) => s.slice(0, i) + (s[i] === "A" ? "B" : "A") + s.slice(i + 1);
const b64u = (s) => Buffer.from(s.replace(/-/g, "+").replace(/_/g, "/"), "base64");

// The current WEB app does not use jnn GenerateIT any more. It takes the attestation challenge embedded in the page,
// snapshots BotGuard with contentBinding {e: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", c: <challenge string>} and posts
// the result to Innertube att/log with returnIntegrityToken (observed in a logged-out desktop browser, 2026-12-07).
// harness/js/driver.js cannot express that snapshot argument, so the Node reference carries its own copy of the
// BotGuard glue here; a native harness needs the driver change described in report/notes-acceptance.md.
const ATT_GLUE = `(function (g) {
  var X = null;
  g.att_init = function (path) {
    var ch = JSON.parse(__host_read(path)), vm = g[ch.globalName];
    if (!vm || !vm.a) throw new Error("BotGuard VM global missing");
    X = { webPo: [] };
    var ready = new Promise(function (res) { X.setup = function (a, b, c, d) { X.snap = a; res(); }; });
    var nop = function () {};
    var r = vm.a(ch.program, X.setup, true, undefined, nop, [[], []], "", false, [nop, nop, nop, nop], undefined);
    // Give the program's asynchronous collectors a moment: a snapshot taken immediately is sometimes a short
    // (~900 char) one for which att/log returns no integrity token.
    return Promise.resolve(r).then(function () { return ready; }).then(function () { return new Promise(function (res) { setTimeout(res, 400); }); }).then(function () { return "ok"; });
  };
  g.att_snapshot = function (bindingJson) {
    return new Promise(function (res) { X.webPo = []; X.snap(function (r) { res(r); }, [JSON.parse(bindingJson), undefined, X.webPo, undefined]); });
  };
  g.att_minter = function (it) {
    var bin = atob(it.replace(/-/g, "+").replace(/_/g, "/").replace(/[.]/g, "=")), u = new Uint8Array(bin.length);
    for (var i = 0; i < bin.length; i++) u[i] = bin.charCodeAt(i);
    return Promise.resolve(X.webPo[0](u)).then(function (cb) { if (typeof cb !== "function") throw new Error("APF:Failed"); X.minter = cb; return "ok"; });
  };
  g.att_mint = function (binding) {
    return Promise.resolve(X.minter(new TextEncoder().encode(binding))).then(function (res) {
      var s = ""; for (var i = 0; i < res.length; i++) s += String.fromCharCode(res[i]);
      return btoa(s).replace(/[+]/g, "-").replace(/[/]/g, "_");
    });
  };
})(globalThis);`;
// A fresh page challenge for the same guest session (same cookies, so the same visitor): the watch page again.
async function freshChallenge(sess, vid) {
  const res = await fetch(`https://www.youtube.com/watch?v=${vid}&bpctr=9999999999&has_verified=1`, { headers: { "user-agent": UA_WEB, "accept-language": "en-US,en;q=0.9", cookie: sess.cookieHeader() } });
  const page = await res.text(), cfg = ytcfgOf(page), att = attChallengeOf(page);
  return att ? { att, cfg, sameVisitor: (cfg.VISITOR_DATA || "") === (sess.cfg.VISITOR_DATA || "") } : null;
}
async function mintViaAttLog(sess, binding, fresh) {
  // Page challenge -> BotGuard snapshot in the shim -> att/log -> minter. Node: shared with the standalone tool
  // (att.mjs). Engine harness: its "att" scenario runs the same glue and makes the att/log call natively.
  const pg = { att: fresh ? fresh.att : sess.att, cfg: fresh ? fresh.cfg : sess.cfg, cookie: sess.cookieHeader() }, dir = `${work}/bg-att`, eventId = !process.env.BT_NO_EVENT_ID;
  if (exe === "node") { const { info, token } = await attMint({ video: binding, pg, dir, eventId }); return { info, token }; }
  await attPrepare({ video: binding, pg, dir, eventId });
  const tokRel = `${dir}/tokens.txt`; writeFileSync(join(ROOT, tokRel), "");
  let out = "";
  try { out = execFileSync(HX.cmd, [...EXE_PRE, "att", dir, "--bind", binding, "--tokens", tokRel, "--root", EXE_ROOT], { encoding: "utf8", maxBuffer: 1 << 26 }); } catch (e) { out = String(e.stdout || ""); }
  const stages = out.trim().split("\n").map((l) => { try { return JSON.parse(l); } catch { return null; } }).filter(Boolean);
  const itS = stages.find((s) => s.stage === "integrity_token"), bad = stages.find((s) => !s.ok);
  const token = (readFileSync(join(ROOT, tokRel), "utf8").split("\n").find((l) => l.startsWith(binding + "=")) || "").slice(binding.length + 1).trim() || null;
  const info = { itBytes: itS?.integrity_bytes || 0, eventId, snapshotChars: itS?.snapshot_chars || 0, integrityChars: itS?.integrity_chars || 0, potChars: token ? token.length : 0,
    failedStage: bad ? bad.stage + ": " + String(bad.value ?? bad.detail ?? "").slice(0, 160) : undefined,
    stages: stages.map((s) => ({ stage: s.stage, ok: s.ok, wall_ms: s.wall_ms, peak_private_kb: s.peak_private_kb })) };
  return { info, token };
}

try {
  // 1. bootstrap page -> guest session cookies, visitor data, player id.
  //    TV clients use the /tv app page with their own user agent (yt-dlp does the same); web_embedded uses the
  //    embed page; clients without a page of their own use the desktop watch page.
  const sess = await bootstrap(C.boot, C.ua, videoId);
  // --session FILE: use the visitor data and cookies a core session saved (build/btdata/session-<client>.json), so
  // that tokens the core minted for that session can be judged here (--ext-pot core=<token>).
  if (arg("session")) { const j = JSON.parse(readFileSync(arg("session"), "utf8")); sess.visitorData = j.visitorData; for (const [k, v] of Object.entries(j.jar || {})) sess.jar.set(k, v); step("session", { from: arg("session"), visitorDataChars: j.visitorData.length }); }
  const { visitorData } = sess;
  const playerId = arg("player", sess.playerId);   // --player ID: solve with (and send the sts of) an older player version than the page names
  if (C.useCfg && sess.pageVersion) C.version = sess.pageVersion;
  if (!visitorData || !playerId) throw new Error("bootstrap page parse failed (visitorData/playerId)");
  step("bootstrap", { url: sess.url.replace(/\?.*/, ""), playerId, pagePlayer: sess.pagePlayer, visitorDataChars: visitorData.length, cookies: [...sess.jar.keys()], clientVersion: C.version, loggedIn: !!sess.cfg.LOGGED_IN });

  // 2. player JS (variant used for solving) + signature timestamp
  let playerRel = null, sts = null;
  if (C.variant) {
    const pj = await playerJs(playerId, C.variant);
    playerRel = pj.rel; sts = pj.sts;
    step("player_js", { variant: C.variant, bytes: pj.src.length, sha256: createHash("sha256").update(pj.src).digest("hex").slice(0, 16), sts });
  } else step("player_js", { variant: null, note: "client needs no player JS (URLs are pre-signed, no n challenge)" });

  // 2b. --cache DIR: the device flow. The harness' player cache (scenario player-cache) decides which player version
  //     answers: this one if its slim file can be built, else the last good one. Its timestamp is what gets sent.
  //     --break-player hands the cache a copy of the player in which no entry function can be found (test hook).
  let cacheFile = null;
  if (cacheDir && playerRel && exe !== "node") {
    cacheFile = playerRel;
    if (process.argv.includes("--break-player")) {
      cacheFile = playerRel.replace(/\.js$/, "-broken.js");
      writeFileSync(join(ROOT, cacheFile), readFileSync(join(ROOT, playerRel), "utf8").replace(/([\w$]+)\.set\("alr","yes"\)/g, (_, x) => `${x}.set("alx","yes")`));
    }
    const rows = cacheRun([playerId, cacheFile]), iu = rows.find((r) => r.stage === "in_use");
    if (!iu || !iu.ok) throw new Error("player cache: " + (iu ? iu.value : "no in_use stage"));
    const use = JSON.parse(iu.value);
    step("player_cache", { ...use, pageSts: sts, stages: rows.filter((r) => !r.ok).map((r) => r.stage + " failed"), ms: +rows.reduce((t, r) => t + (r.wall_ms || 0), 0).toFixed(0) });
    sts = use.sts;
  }

  // 3. Innertube player request
  const P = await innertubePlayer(C, sess, sts, videoId);
  const tPlayerResponse = Date.now();
  const { sd, fmts } = P;
  step("player_response", P.summary);
  if (P.summary.playability !== "OK") throw new Error(`player response not playable: ${P.summary.playability} ${P.summary.reason || ""}`);

  // 3b. Session for the PO token checks (subs + SABR). PO token enforcement is per video and is applied to the WEB
  //     family, so by default this is a separate WEB guest session on --pot-video. "--sabr-client same" reuses the
  //     main client's player response; "none" skips the token checks.
  let S = null;   // { key, cl, sess, P, playerRel, vid }
  if (sabrClientArg === "same") { if (sd.serverAbrStreamingUrl) S = { key: clientKey, cl: C, sess, P, playerRel, vid: videoId }; }
  else if (sabrClientArg !== "none" && CLIENTS[sabrClientArg]) {
    try {
      const cl = CLIENTS[sabrClientArg], s2 = await bootstrap(cl.boot, cl.ua, potVideo), pj = cl.variant ? await playerJs(s2.playerId, cl.variant) : { rel: null, sts: null }, P2 = await innertubePlayer(cl, s2, pj.sts, potVideo);
      step("pot_player_response", { client: sabrClientArg, videoId: potVideo, ...P2.summary, visitorDataChars: s2.visitorData.length, attChallenge: !!s2.att, pageCaptionTracks: s2.initialPr?.captions?.playerCaptionsTracklistRenderer?.captionTracks?.length || 0 });
      if (P2.summary.playability === "OK") S = { key: sabrClientArg, cl, sess: s2, P: P2, playerRel: pj.rel, vid: potVideo };
      // Token minted the way the current WEB app does it (page challenge + Innertube att/log). Node reference only;
      // done right away while the page challenge is fresh.
      if (S && s2.att && sabrClientArg === "web") {
        // The integrity token's decoded length is the server's grade of the attestation and is visible to the client:
        // media servers honoured tokens minted from <= 64 bytes (two flags) and not from 66+. About one page challenge
        // in five grades worse (the grade is fixed per challenge), so attest again on a fresh challenge; every attempt is recorded.
        try {
          let m = null; const attempts = [];
          for (let i = 0; i < 4; i++) {   // the grade is fixed per challenge, so a retry needs a new one
            const fresh = i ? await freshChallenge(s2, potVideo) : null;
            if (i && !fresh) { attempts.push("no challenge"); continue; }
            const r = await mintViaAttLog(s2, potVideo, fresh); attempts.push(r.info.itBytes + (fresh && !fresh.sameVisitor ? " (visitor changed)" : ""));
            if (r.token && (!m || r.info.itBytes < m.info.itBytes)) m = r;
            if (m && m.info.itBytes <= 64) break;
          }
          if (!m) m = { info: { itBytes: 0 }, token: null };
          S.potAtt = m.token; step("attlog_mint", { ...m.info, attemptBytes: attempts });
        } catch (e) { step("attlog_mint", { error: String(e.message || e).slice(0, 300) }); }
      }
    } catch (e) { step("pot_player_response", { client: sabrClientArg, videoId: potVideo, error: String(e.message || e).slice(0, 200) }); }
  }
  const sabrUrl = S && S.P.sd.serverAbrStreamingUrl;
  const sabrN = sabrUrl ? new URL(sabrUrl).searchParams.get("n") : null;

  // 3c. pick the plain-HTTPS format
  const usable = fmts.filter((f) => f.url || f.signatureCipher);
  // Prefer a reasonably large adaptive H.264 video stream so that "sustained retrieval" means something.
  const fmt = usable.find((f) => f.itag === wantItag) || usable.filter((f) => /avc1/.test(f.mimeType) && f.height <= 720).sort((a, b) => b.contentLength - a.contentLength)[0] || usable.sort((a, b) => (b.contentLength || 0) - (a.contentLength || 0))[0];
  let base = null, sIn = null, sp = "signature", nIn = null;
  if (fmt) {
    if (fmt.url) base = new URL(fmt.url);
    else { const q = new URLSearchParams(fmt.signatureCipher); base = new URL(q.get("url")); sIn = q.get("s"); sp = q.get("sp") || "signature"; }
    nIn = base.searchParams.get("n");
    step("format", { itag: fmt.itag, mime: fmt.mimeType, contentLength: +fmt.contentLength || null, hasN: !!nIn, cipher: !!sIn, adaptive: !(sd.formats || []).includes(fmt), urlClient: base.searchParams.get("c") });
  } else if (!S) throw new Error("no direct format URLs for this client (SABR-only / DRM / blocked): cannot run GVS acceptance with plain HTTPS");
  else step("format", { note: "no direct format URLs for this client (SABR-only / DRM / blocked): plain-HTTPS GVS checks skipped" });

  // 4. engine: solve n/sig + mint content-bound PO tokens (bound to each video id and to each session's visitor data)
  let nOut = null, sOut = null, pot = null, sabrNOut = null;
  const binds = [...new Set([videoId, visitorData, ...(S ? [S.vid, S.sess.visitorData] : [])])], pots = {};
  const chalRel = `${work}/challenges.json`, solRel = `${work}/solutions.json`, tokRel = `${work}/tokens.txt`, bgRel = `${work}/bg`;
  // Player JS differs per client variant, so n/sig for the format URL and n for the SABR URL are solved per player file.
  const jobs = [];
  if (playerRel && (nIn || sIn)) jobs.push({ player: playerRel, chal: { n: nIn ? [nIn] : [], sig: sIn ? [sIn] : [] } });
  if (S && sabrN && S.playerRel) { const j = jobs.find((x) => x.player === S.playerRel); if (j) { if (!j.chal.n.includes(sabrN)) j.chal.n.push(sabrN); } else jobs.push({ player: S.playerRel, chal: { n: [sabrN], sig: [] } }); }
  const t0 = Date.now(); const sol = { n: {}, sig: {} };
  result.engineStages = [];
  const stageLines = (o) => o.trim().split("\n").map((l) => { try { const j = JSON.parse(l); return { scenario: j.scenario, stage: j.stage, ok: j.ok, wall_ms: j.wall_ms, peak_private_kb: j.peak_private_kb }; } catch { return l; } });
  const run = (args) => execFileSync(HX.cmd, [...EXE_PRE, ...args, "--root", EXE_ROOT], { encoding: "utf8", maxBuffer: 1 << 26 });
  for (const [i, job] of jobs.entries()) {
    const cr = i ? chalRel.replace(".json", `-${i}.json`) : chalRel, sr = i ? solRel.replace(".json", `-${i}.json`) : solRel;
    writeFileSync(join(ROOT, cr), JSON.stringify(job.chal));
    if (exe === "node") {
      const rt = makeRuntime(["dom-data.js", "dom-ifaces.js", "dom.js"]);
      await rt.run(`yt_preprocess(${JSON.stringify(job.player)}, ${JSON.stringify(job.player + ".pre.js")})`);
      await rt.run(`yt_load(${JSON.stringify(job.player + ".pre.js")})`);
      await rt.run(`yt_solve_file(${JSON.stringify(cr)}, ${JSON.stringify(sr)})`);
    } else if (cacheFile && job.player === playerRel) result.engineStages.push(...cacheRun([playerId, cacheFile, cr, sr]).map((j) => ({ scenario: j.scenario, stage: j.stage, ok: j.ok, wall_ms: j.wall_ms, peak_private_kb: j.peak_private_kb })));
    else result.engineStages.push(...stageLines(run(["solve", job.player, cr, sr])));
    const s = JSON.parse(readFileSync(join(ROOT, sr), "utf8"));
    Object.assign(sol.n, s.n); Object.assign(sol.sig, s.sig);
  }
  if (!jobs.length) writeFileSync(join(ROOT, solRel), JSON.stringify(sol));
  // BotGuard -> integrity token (jnn GenerateIT) -> minter. The attestation is occasionally refused; retry once with a fresh challenge.
  // The server grades this attestation too, per challenge: a well graded run gives a 116-120 character video-bound
  // token (integrity token <= 64 bytes), a badly graded one 124+ and the media servers ignore it. So: fresh challenge
  // until the grade is good (up to four), keeping the best; every attempt is recorded.
  const potAttempts = []; let bestPots = null;
  for (let attempt = 1; attempt <= 4 && !(bestPots && bestPots[videoId].length <= 120); attempt++) {
    for (const k of Object.keys(pots)) delete pots[k];
    await fetchChallenge(bgRel);
    try {
      if (exe === "node") {
        const rt = makeRuntime(["dom-data.js", "dom-ifaces.js", "dom.js"]);
        await rt.run(`bg_load("${bgRel}/botguard-interpreter.js")`); await rt.run(`bg_init("${bgRel}/botguard-challenge.json")`);
        const it = await generateIT((await rt.run("bg_snapshot()")).value);
        if (!it.integrityToken) throw new Error("integrity token refused");
        await rt.run(`bg_minter(${JSON.stringify(it.integrityToken)})`);
        for (const b of binds) pots[b] = (await rt.run(`bg_mint(${JSON.stringify(b)})`)).value;
      } else {
        result.engineStages.push(...stageLines(run(["bg", bgRel, "--live", "--bind", binds.join(","), "--tokens", tokRel])));
        for (const line of readFileSync(join(ROOT, tokRel), "utf8").split("\n")) for (const b of binds) if (line.startsWith(b + "=")) pots[b] = line.slice(b.length + 1).trim();
      }
      if (pots[videoId]) { potAttempts.push(pots[videoId].length); if (!bestPots || pots[videoId].length < bestPots[videoId].length) bestPots = { ...pots }; } else potAttempts.push("no token");
    } catch (e) { potAttempts.push("failed"); if (attempt === 4 && !bestPots) throw new Error("integrity token refused / BotGuard stage failed: " + String(e.message || e).slice(0, 200)); }
  }
  for (const k of Object.keys(pots)) delete pots[k];
  Object.assign(pots, bestPots || {});
  if (!result.engineStages.length) delete result.engineStages;
  pot = pots[videoId] || null;
  if (nIn) nOut = sol.n[nIn];
  if (sIn) sOut = sol.sig[sIn];
  if (sabrN) sabrNOut = sol.n[sabrN];
  const bindName = (b) => (b === videoId ? "videoId" : S && b === S.vid ? "potVideoId" : "visitorData");
  step("engine", { ms: Date.now() - t0, n: nIn ? `${nIn} -> ${nOut}` : null, sigChars: sOut ? sOut.length : null, potChars: pot ? pot.length : 0, potBindings: binds.map((b) => bindName(b) + ":" + (pots[b] ? pots[b].length : 0)), potAttemptChars: potAttempts, sabrN: sabrN ? `${sabrN} -> ${sabrNOut}` : null });
  if (!pot) throw new Error("no PO token minted");
  if ((nIn && !nOut) || (sIn && !sOut)) throw new Error("engine did not solve the n/sig challenge");
  const junk = Buffer.from(Array.from({ length: 87 }, () => (Math.random() * 256) | 0)).toString("base64url");

  // 5. plain-HTTPS media requests: correct, without pot, with untransformed n / sig, with bad tokens
  if (fmt) {
    const build = ({ n, withPot, potValue }) => { const u = new URL(base); if (n) u.searchParams.set("n", n); if (sOut) u.searchParams.set(sp, sOut); if (withPot) u.searchParams.set("pot", potValue || pot); return u; };
    async function pull(label, u, maxBytes) {
      let got = 0, status = 0, chunks = 0; const h = createHash("sha256"); const t = Date.now();
      const total = +fmt.contentLength || maxBytes;
      while (got < Math.min(maxBytes, total)) {
        const end = Math.min(got + (1 << 20), total) - 1;
        let b = null;
        for (let attempt = 0; attempt < 3 && !b; attempt++) {     // retry transport errors, never HTTP errors
          try {
            const r = await fetch(u, { headers: { "user-agent": C.ua, range: `bytes=${got}-${end}`, origin: "https://www.youtube.com", referer: "https://www.youtube.com/" } });
            status = r.status;
            if (r.status !== 206 && r.status !== 200) { b = Buffer.alloc(0); break; }
            b = Buffer.from(await r.arrayBuffer());
          } catch (e) { status = -1; }
        }
        if (!b || !b.length) break;
        h.update(b); got += b.length; chunks++;
        if (saveMedia && label === "gvs_n+sig+pot" && status === 206) appendFileSync(saveMedia, b);   // --save-media FILE: keep the accepted pull (decoder tests)
      }
      step(label, { status, bytes: got, chunks, ms: Date.now() - t, sha256: got ? h.digest("hex").slice(0, 16) : null });
      return { status, bytes: got };
    }
    // --gvs-delay MS: wait before the first media request (measured from the player response). See notes-player-slicing.md:
    // a format URL used within a few seconds of the player response was answered 403.
    { const d = +arg("gvs-delay", "0") - (Date.now() - tPlayerResponse); if (d > 0) await new Promise((r) => setTimeout(r, d)); step("gvs_start", { msAfterPlayerResponse: Date.now() - tPlayerResponse }); }
    const want = wantMb << 20, ctl =Math.min(2 << 20, +fmt.contentLength || 2 << 20);
    let good = await pull("gvs_n+sig+pot", build({ n: nOut, withPot: true }), want);
    // --gvs-retry MS: if that was refused, wait and ask again with the very same URL (is an early 403 final for the URL?)
    if (good.status === 403 && arg("gvs-retry")) { await new Promise((r) => setTimeout(r, +arg("gvs-retry"))); const first = good; good = await pull("gvs_retry", build({ n: nOut, withPot: true }), want); step("gvs_retry_info", { firstStatus: first.status, msAfterPlayerResponse: Date.now() - tPlayerResponse }); }
    const noPot = await pull("gvs_no_pot", build({ n: nOut, withPot: false }), want);
    // Negative controls for n and sig need a client that has them (android_vr URLs are pre-signed).
    const badN = nIn ? await pull("gvs_untransformed_n", build({ n: nIn, withPot: true }), ctl) : null;
    let badSig = null;
    if (sOut) { const u = build({ n: nOut, withPot: true }); u.searchParams.set(sp, sIn.slice(0, sOut.length)); badSig = await pull("gvs_untransformed_sig", u, ctl); }
    // Controls for the token itself: a corrupted token and a token-shaped random string.
    const badPot = await pull("gvs_corrupted_pot", build({ n: nOut, withPot: true, potValue: flipAt(pot, 40) }), ctl);
    const junkPot = await pull("gvs_random_pot", build({ n: nOut, withPot: true, potValue: junk }), ctl);
    result.potValidatedObserved = badPot.bytes < ctl || junkPot.bytes < ctl;
    result.accepted = good.bytes >= Math.min(want, +fmt.contentLength || want);
    result.potRequiredObserved = noPot.bytes < good.bytes;
    result.nRequiredObserved = badN ? badN.bytes < Math.min(good.bytes, ctl) : null;
    result.sigRequiredObserved = badSig ? badSig.bytes < Math.min(good.bytes, ctl) : null;
  }

  const via = [];
  result.potAcceptedBy = { timedtext: null, gvsSabr: null, gvsSabrAttLogFlow: null };
  // 6. Subtitles: WEB timedtext URLs carrying exp=xpe/xpv return an empty body unless a PO token bound to the video id
  //    is supplied (the player appends potc=1&pot=<token>). Same token the engine minted for GVS.
  //    Only the caption URLs in the watch page's own player response carry that flag today; the ones from an Innertube
  //    player request made with yt-dlp's (older) WEB clientVersion do not and are served without any token.
  const tracksOf = (pr) => pr?.captions?.playerCaptionsTracklistRenderer?.captionTracks || [];
  const gated = (t) => /xp[ev]/.test(new URL(t.baseUrl).searchParams.get("exp") || "");
  const track = S && (tracksOf(S.sess.initialPr).find(gated) || tracksOf(S.P.pr).find(gated) || tracksOf(S.P.pr)[0]);
  const potS = S ? pots[S.vid] : null;
  if (track && potS) {
    const exp = new URL(track.baseUrl).searchParams.get("exp") || "";
    const get = async (label, token) => {
      const u = new URL(track.baseUrl); u.searchParams.set("fmt", "json3"); u.searchParams.set("c", S.cl.name);
      if (token) { u.searchParams.set("potc", "1"); u.searchParams.set("pot", token); }
      const r = await fetch(u, { headers: { "user-agent": S.cl.ua, origin: "https://www.youtube.com", referer: "https://www.youtube.com/" } });
      const b = Buffer.from(await r.arrayBuffer());
      step(label, { status: r.status, bytes: b.length, sha256: b.length ? createHash("sha256").update(b).digest("hex").slice(0, 16) : null });
      return b.length;
    };
    const none = await get("subs_no_pot", null), good = await get("subs_pot", potS);
    const corrupted = await get("subs_corrupted_pot", flipAt(potS, 40)), random = await get("subs_random_pot", junk);
    const wrong = await get("subs_wrong_binding_pot", S.vid !== videoId ? pot : pots[S.sess.visitorData]);
    result.subs = { client: S.key, videoId: S.vid, lang: track.languageCode, exp, enforced: none === 0, potAccepted: good > 0, corruptedPotRejected: corrupted === 0, randomPotRejected: random === 0, wrongBindingRejected: wrong === 0 };
    result.potAcceptedBy.timedtext = result.subs.enforced && result.subs.potAccepted;
    if (result.subs.enforced && result.subs.potAccepted && result.subs.corruptedPotRejected && result.subs.randomPotRejected) via.push("timedtext:" + S.key);
  } else if (S) step("subs", { skipped: "no caption track in the WEB player response for " + S.vid });

  // 7. SABR probe: does the media server accept the minted token, and refuse no/bad tokens?
  if (sabrUrl) {
    const audio = S.P.fmts.find((f) => f.itag === 140) || S.P.fmts.find((f) => /^audio\//.test(f.mimeType));
    const video = S.P.fmts.filter((f) => /^video\/mp4/.test(f.mimeType) && /avc1/.test(f.mimeType)).sort((a, b) => a.height - b.height)[0];
    const ustreamerConfig = b64u(S.P.pr.playerConfig?.mediaCommonConfig?.mediaUstreamerRequestConfig?.videoPlaybackUstreamerConfig || "");
    if (!audio || !ustreamerConfig.length) step("sabr", { skipped: "no audio format or ustreamer config in the SABR player response" });
    else {
      const u = new URL(sabrUrl); if (sabrNOut) u.searchParams.set("n", sabrNOut);
      const fid = (f) => f && { itag: f.itag, lastModified: f.lastModified, xtags: f.xtags, height: f.height, approxDurationMs: f.approxDurationMs };
      const common = { url: u.href, ustreamerConfig, audio: fid(audio), video: fid(video), client: { id: S.cl.id, version: S.P.clientVersion, osName: S.P.client.osName, osVersion: S.P.client.osVersion, deviceMake: S.P.client.deviceMake || undefined, deviceModel: S.P.client.deviceModel || undefined }, ua: S.P.client.userAgent || S.cl.ua };
      const out = {};
      const probe = async (label, token, opts) => {
        try {
          const r = await sabrProbe({ ...common, poToken: token ? b64u(token) : null, ...opts });
          out[label] = r;
          step(label, { client: S.key, http: r.http, sps: r.sps.map((s) => SPS[s] || s), mediaBytes: r.mediaBytes, mediaMs: r.mediaMs, requests: r.requests.length, perRequestMediaBytes: r.requests.map((q) => q.mediaBytes), firstParts: r.requests[0]?.parts, errors: r.errors.length ? r.errors : undefined, redirects: r.redirects || undefined });
        } catch (e) { step(label, { client: S.key, error: String(e.message || e).slice(0, 300) }); }
      };
      const ok = (r) => !!r && r.sps.length > 0 && r.sps.every((s) => s === 1) && r.mediaBytes > 0;
      const refused = (r) => !!r && r.sps.length > 0 && r.sps[r.sps.length - 1] === 3;
      const notOk = (r) => !!r && r.sps.length > 0 && r.sps[0] !== 1;
      await probe("sabr_no_pot", null, { maxRequests: 7 });
      // Token from the engine (integrity token via jnn GenerateIT, bound to the video id).
      await probe("sabr_pot_video_bound", potS, { maxRequests: 7, stopAfterOk: 2 });
      const potAtt = S.potAtt || null;
      if (potAtt) await probe("sabr_pot_attlog_flow", potAtt, { maxRequests: 7, stopAfterOk: 2 });
      // Tokens minted elsewhere (e.g. by our glue inside a real browser): --ext-pot label=token[,label=token...]
      for (const kv of (arg("ext-pot", "") || "").split(",").filter(Boolean)) { const i = kv.indexOf("="); await probe("sabr_ext_" + kv.slice(0, i), kv.slice(i + 1), { maxRequests: 3, stopAfterOk: 2 }); }
      const accepted = ok(out.sabr_pot_video_bound) ? potS : ok(out.sabr_pot_attlog_flow) ? potAtt : null;
      // Controls: only informative beyond the first request when some token was accepted.
      await probe("sabr_corrupted_pot", flipAt(accepted || potS, 40), { maxRequests: accepted ? 7 : 1 });
      await probe("sabr_random_pot", junk, { maxRequests: 1 });
      // TVHTML5 binds the token to the session's visitor data, not to the video (seen 2026-12-08).
      if (pots[S.sess.visitorData]) {
        await probe("sabr_pot_visitor_bound", pots[S.sess.visitorData], { maxRequests: 7 });
        if (ok(out.sabr_pot_visitor_bound)) await probe("sabr_corrupted_visitor_pot", flipAt(pots[S.sess.visitorData], 40), { maxRequests: 3 });
      }
      const enforced = notOk(out.sabr_no_pot);
      result.sabr = {
        client: S.key, videoId: S.vid, itags: [audio.itag, video && video.itag],
        enforced, noPotRefused: refused(out.sabr_no_pot),
        potAccepted: enforced && ok(out.sabr_pot_video_bound),
        attLogFlowPotAccepted: out.sabr_pot_attlog_flow ? enforced && ok(out.sabr_pot_attlog_flow) : null,
        visitorBoundPotAccepted: out.sabr_pot_visitor_bound ? enforced && ok(out.sabr_pot_visitor_bound) : null,
        corruptedVisitorPotRejected: out.sabr_corrupted_visitor_pot ? notOk(out.sabr_corrupted_visitor_pot) : null,
        corruptedPotRejected: enforced && notOk(out.sabr_corrupted_pot), randomPotRejected: enforced && notOk(out.sabr_random_pot),
      };
      result.potAcceptedBy.gvsSabr = result.sabr.potAccepted;
      result.potAcceptedBy.gvsSabrAttLogFlow = result.sabr.attLogFlowPotAccepted;
      if ((result.sabr.potAccepted || result.sabr.attLogFlowPotAccepted) && result.sabr.corruptedPotRejected && result.sabr.randomPotRejected) via.push("sabr:" + S.key);

      // --sabr-rebuild FILE (plan-sabr.md step 0): the format of the plain download (--itag) rebuilt over SABR into
      // FILE.<itag>, compared byte for byte with --save-media; then a seek (nothing buffered, start at --seek-pct of
      // the length). Needs --sabr-client same, so both come from one player response.
      const rebuildTo = arg("sabr-rebuild", "");
      if (rebuildTo && fmt && S.key === clientKey) {
        const okTok = (r) => r && r.sps.length && r.sps.every((x) => x === 1);
        const token = okTok(out.sabr_pot_visitor_bound) ? pots[S.sess.visitorData] : okTok(out.sabr_pot_video_bound) ? potS : okTok(out.sabr_no_pot) ? null : pots[S.sess.visitorData] || potS;
        const full = (f) => f && { ...fid(f), contentLength: f.contentLength, initRange: f.initRange, indexRange: f.indexRange, mime: f.mimeType };
        const isAudio = /^audio\//.test(fmt.mimeType);
        const a = isAudio ? fmt : audio, v = isAudio ? null : fmt;
        const base2 = { ...common, audio: full(a), video: full(v), poToken: token ? b64u(token) : null, log: (l) => console.log("  sabr", l) };
        const t0r = Date.now();
        const rb = await sabrRebuild({ ...base2, maxBytes: wantMb << 20 });
        const tr = rb.tracks[fmt.itag];
        writeFileSync(rebuildTo + "." + fmt.itag, tr.img.subarray(0, tr.prefix));
        let same = null, plainBytes = 0;
        if (saveMedia && existsSync(saveMedia)) {
          const plain = readFileSync(saveMedia); plainBytes = plain.length;
          const n = Math.min(plain.length, tr.prefix);
          same = n > 0 && plain.subarray(0, n).equals(tr.img.subarray(0, n));
          if (!same) { let k = 0; while (k < n && plain[k] === tr.img[k]) k++; step("sabr_rebuild_diff", { firstDifferentByte: k }); }
        }
        const view = (x) => { const { img, ...rest } = x; return rest; };
        step("sabr_rebuild", { client: S.key, token: token ? (token === pots[S.sess.visitorData] ? "visitor-bound" : "video-bound") : "none", ms: Date.now() - t0r, requests: rb.requests, sps: [...new Set(rb.sps)], backoffMs: rb.backoffMs, redirects: rb.redirects, errors: rb.errors, foreign: rb.foreign, mismatches: rb.mismatches, contextUpdates: rb.contextUpdates,
          tracks: Object.fromEntries(Object.entries(rb.tracks).map(([k, x]) => [k, view(x)])), comparedBytes: Math.min(plainBytes, tr.prefix), identical: same });
        // a seek: nothing buffered, start well into the video
        const dur = +(fmt.approxDurationMs || 0), at = Math.round(dur * +arg("seek-pct", "0.5"));
        if (dur) {
          const sk = await sabrRebuild({ ...base2, startMs: at, maxBytes: 1 << 20, maxRequests: 4 });
          step("sabr_seek", { atMs: at, requests: sk.requests, errors: sk.errors, mismatches: sk.mismatches, foreign: sk.foreign, tracks: Object.fromEntries(Object.entries(sk.tracks).map(([k, x]) => [k, { firstSeq: x.firstSeq, firstStartMs: x.firstStartMs, firstStartByte: x.firstStartByte, init: x.init, segments: x.segments, ranges: x.ranges }])) });
        }
      }
    }
  }
  // (potRequiredObserved / potValidatedObserved keep their original meaning: plain-HTTPS GVS `pot` parameter only.)
  // Token acceptance is "observed" only where the same request gets served with the minted token and refused with
  // no token, a corrupted token and a random token.
  result.potAcceptedObserved = via.length > 0;
  result.potRejectedObserved = via.length > 0;
  result.potEnforcedVia = via.length ? via.join(",") : null;
} catch (e) { result.error = String(e.message || e).slice(0, 600); console.log("ERROR", result.error); }
console.log(JSON.stringify({ engine: result.engine, client: result.client, accepted: !!result.accepted, potRequiredObserved: result.potRequiredObserved, potValidatedObserved: result.potValidatedObserved, nRequiredObserved: result.nRequiredObserved, sigRequiredObserved: result.sigRequiredObserved, potAcceptedObserved: result.potAcceptedObserved, potRejectedObserved: result.potRejectedObserved, potEnforcedVia: result.potEnforcedVia, potAcceptedBy: result.potAcceptedBy, subs: result.subs, sabr: result.sabr, error: result.error }));
const outPath = arg("out", "results/acceptance.jsonl");
appendFileSync(/^([A-Za-z]:)?[\\/]/.test(outPath) ? outPath : join(ROOT, outPath), JSON.stringify(result) + "\n");
process.exit(0);
