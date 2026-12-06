// Stage 7: live acceptance. Uses an engine harness binary (or the Node reference) to produce the
// signature/n transforms and a content-bound PO token, then checks whether Google's media servers
// actually serve the stream. Networking for Innertube/GVS is done here (it is engine independent);
// the BotGuard integrity request is made natively by the harness itself.
//
// Usage: node accept.mjs --exe <bt-engine.exe|node> [--client mweb|tv|web] [--video ID] [--mb 6] [--out results.jsonl]
import { execFileSync } from "node:child_process";
import { writeFileSync, readFileSync, mkdirSync, appendFileSync, existsSync } from "node:fs";
import { join } from "node:path";
import { createHash } from "node:crypto";
import { ROOT, fetchChallenge, generateIT } from "./net.mjs";
import { makeRuntime } from "./node-ref.mjs";

const arg = (k, d) => { const i = process.argv.indexOf("--" + k); return i > 0 ? process.argv[i + 1] : d; };
const exe = arg("exe", "node"), clientKey = arg("client", "mweb"), videoId = arg("video", "dQw4w9WgXcQ"), wantMb = +arg("mb", "6");
const tag = exe === "node" ? "node-ref" : exe.replace(/^.*[\\/]bt-/, "").replace(/\.exe$/, "");
const work = `build/work/accept-${tag}-${clientKey}`;
mkdirSync(join(ROOT, work), { recursive: true });

// Client definitions follow yt-dlp's INNERTUBE_CLIENTS (yt_dlp/extractor/youtube/_base.py, fetched 2026-12-06).
const CLIENTS = {
  mweb: { name: "MWEB", id: 2, version: "2.20260708.05.00", ua: "Mozilla/5.0 (iPad; CPU OS 16_7_10 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/16.6 Mobile/15E148 Safari/604.1,gzip(gfe)" },
  web: { name: "WEB", id: 1, version: "2.20260708.00.00", ua: "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36" },
  tv: { name: "TVHTML5", id: 7, version: "7.20260707.07.00", ua: "Mozilla/5.0 (ChromiumStylePlatform) Cobalt/25.lts.30.1034943-gold (unlike Gecko), Unknown_TV_Unknown_0/Unknown (Unknown, Unknown)" },
  tv_simply: { name: "TVHTML5_SIMPLY", id: 75, version: "1.0", ua: "Mozilla/5.0 (ChromiumStylePlatform) Cobalt/25.lts.30.1034943-gold (unlike Gecko), Unknown_TV_Unknown_0/Unknown (Unknown, Unknown)" },
};
const C = CLIENTS[clientKey];
const result = { when: new Date().toISOString(), engine: tag, client: clientKey, videoId, steps: {} };
const step = (k, v) => { result.steps[k] = v; console.log(k.padEnd(22), JSON.stringify(v)); };

try {
  // 1. bootstrap page -> guest session cookies, visitor data, player id.
  //    TV uses the /tv app page with the TV user agent (yt-dlp does the same); others use the watch page.
  const jar = new Map([["SOCS", "CAI"]]);
  const cookieHeader = () => [...jar].map(([k, v]) => `${k}=${v}`).join("; ");
  const isTv = clientKey.startsWith("tv");
  const bootUrl = isTv ? "https://www.youtube.com/tv" : `https://www.youtube.com/watch?v=${videoId}&bpctr=9999999999&has_verified=1`;
  const bootRes = await fetch(bootUrl, { headers: { "user-agent": isTv ? C.ua : CLIENTS.web.ua, "accept-language": "en-US,en;q=0.9", cookie: cookieHeader() } });
  for (const sc of bootRes.headers.getSetCookie()) { const m = sc.match(/^([^=]+)=([^;]*)/); if (m) jar.set(m[1], m[2]); }
  const page = await bootRes.text();
  const visitorData = (page.match(/"VISITOR_DATA":"([^"]+)"/) || page.match(/"visitorData":"([^"]+)"/) || [])[1];
  const playerId = (page.match(/\/s\/player\/([0-9a-f]{8})\//) || [])[1];
  const pageVersion = (page.match(/"INNERTUBE_CLIENT_VERSION":"([^"]+)"/) || page.match(/"clientVersion":"([^"]+)"/) || [])[1];
  if (isTv && pageVersion) C.version = pageVersion;
  if (!visitorData || !playerId) throw new Error("bootstrap page parse failed (visitorData/playerId)");
  step("bootstrap", { url: bootUrl.replace(/\?.*/, ""), playerId, visitorDataChars: visitorData.length, cookies: [...jar.keys()], clientVersion: C.version });

  // 2. player JS (variant used for solving) + signature timestamp
  const variant = clientKey.startsWith("tv") ? ["tv", "tv-player-ias.vflset/tv-player-ias.js"] : ["main", "player_ias.vflset/en_US/base.js"];
  const playerRel = `${work}/player-${playerId}-${variant[0]}.js`;
  if (!existsSync(join(ROOT, playerRel))) writeFileSync(join(ROOT, playerRel), Buffer.from(await (await fetch(`https://www.youtube.com/s/player/${playerId}/${variant[1]}`)).arrayBuffer()));
  const playerSrc = readFileSync(join(ROOT, playerRel), "utf8");
  const sts = +(playerSrc.match(/(?:signatureTimestamp|sts)\s*:\s*(\d{5})/) || [])[1];
  step("player_js", { variant: variant[0], bytes: playerSrc.length, sha256: createHash("sha256").update(playerSrc).digest("hex").slice(0, 16), sts });

  // 3. Innertube player request
  const body = {
    context: { client: { clientName: C.name, clientVersion: C.version, userAgent: C.ua, hl: "en", timeZone: "UTC", utcOffsetMinutes: 0, visitorData } },
    videoId, playbackContext: { contentPlaybackContext: { html5Preference: "HTML5_PREF_WANTS", signatureTimestamp: sts } }, contentCheckOk: true, racyCheckOk: true,
  };
  const pr = await (await fetch("https://www.youtube.com/youtubei/v1/player?prettyPrint=false", {
    method: "POST", body: JSON.stringify(body),
    headers: { "content-type": "application/json", "user-agent": C.ua, origin: "https://www.youtube.com", "x-youtube-client-name": String(C.id), "x-youtube-client-version": C.version, "x-goog-visitor-id": visitorData, cookie: cookieHeader() },
  })).json();
  const sd = pr.streamingData || {};
  const fmts = (sd.adaptiveFormats || []).concat(sd.formats || []);
  step("player_response", { playability: pr.playabilityStatus?.status, reason: pr.playabilityStatus?.reason, formats: fmts.length, withUrl: fmts.filter((f) => f.url).length, withCipher: fmts.filter((f) => f.signatureCipher).length, sabrUrl: !!sd.serverAbrStreamingUrl, hls: !!sd.hlsManifestUrl, drm: !!(sd.licenseInfos || pr.streamingData?.drmParams) });
  const usable = fmts.filter((f) => f.url || f.signatureCipher);
  if (!usable.length) throw new Error("no direct format URLs for this client (SABR-only / DRM / blocked): cannot run GVS acceptance with plain HTTPS");
  // Prefer a reasonably large H.264 video stream so that "sustained retrieval" means something.
  const fmt = usable.filter((f) => /avc1/.test(f.mimeType) && f.height <= 720).sort((a, b) => b.contentLength - a.contentLength)[0] || usable.sort((a, b) => (b.contentLength || 0) - (a.contentLength || 0))[0];
  let base, sIn = null, sp = "signature";
  if (fmt.url) base = new URL(fmt.url);
  else { const q = new URLSearchParams(fmt.signatureCipher); base = new URL(q.get("url")); sIn = q.get("s"); sp = q.get("sp") || "signature"; }
  const nIn = base.searchParams.get("n");
  step("format", { itag: fmt.itag, mime: fmt.mimeType, contentLength: +fmt.contentLength || null, hasN: !!nIn, cipher: !!sIn });

  // 4. engine: solve n/sig + mint content-bound PO token
  let nOut = null, sOut = null, pot = null;
  const chalRel = `${work}/challenges.json`, solRel = `${work}/solutions.json`, tokRel = `${work}/tokens.txt`, bgRel = `${work}/bg`;
  writeFileSync(join(ROOT, chalRel), JSON.stringify({ n: nIn ? [nIn] : [], sig: sIn ? [sIn] : [] }));
  await fetchChallenge(bgRel);
  const t0 = Date.now();
  if (exe === "node") {
    const rt = makeRuntime(["dom-data.js", "dom.js"]);
    await rt.run(`yt_preprocess(${JSON.stringify(playerRel)}, ${JSON.stringify(playerRel + ".pre.js")})`);
    await rt.run(`yt_load(${JSON.stringify(playerRel + ".pre.js")})`);
    await rt.run(`yt_solve_file(${JSON.stringify(chalRel)}, ${JSON.stringify(solRel)})`);
    await rt.run(`bg_load("${bgRel}/botguard-interpreter.js")`); await rt.run(`bg_init("${bgRel}/botguard-challenge.json")`);
    const it = await generateIT((await rt.run("bg_snapshot()")).value);
    if (!it.integrityToken) throw new Error("integrity token refused");
    await rt.run(`bg_minter(${JSON.stringify(it.integrityToken)})`);
    pot = (await rt.run(`bg_mint(${JSON.stringify(videoId)})`)).value;
  } else {
    const run = (args) => execFileSync(exe, [...args, "--root", ROOT], { encoding: "utf8", maxBuffer: 1 << 26 });
    const o1 = run(["solve", playerRel, chalRel, solRel]);
    const o2 = run(["bg", bgRel, "--live", "--bind", videoId, "--tokens", tokRel]);
    result.engineStages = (o1 + o2).trim().split("\n").map((l) => { try { const j = JSON.parse(l); return { scenario: j.scenario, stage: j.stage, ok: j.ok, wall_ms: j.wall_ms, peak_private_kb: j.peak_private_kb }; } catch { return l; } });
    pot = (readFileSync(join(ROOT, tokRel), "utf8").match(new RegExp(videoId + "=(\\S+)")) || [])[1];
  }
  const sol = JSON.parse(readFileSync(join(ROOT, solRel), "utf8"));
  if (nIn) nOut = sol.n[nIn];
  if (sIn) sOut = sol.sig[sIn];
  step("engine", { ms: Date.now() - t0, n: nIn ? `${nIn} -> ${nOut}` : null, sigChars: sOut ? sOut.length : null, potChars: pot ? pot.length : 0 });
  if (!pot) throw new Error("no PO token minted");

  // 5. media requests: correct, without pot, with untransformed n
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
    }
    step(label, { status, bytes: got, chunks, ms: Date.now() - t, sha256: got ? h.digest("hex").slice(0, 16) : null });
    return { status, bytes: got };
  }
  const want = wantMb << 20;
  const good = await pull("gvs_n+sig+pot", build({ n: nOut, withPot: true }), want);
  const noPot = await pull("gvs_no_pot", build({ n: nOut, withPot: false }), want);
  const badN = await pull("gvs_untransformed_n", build({ n: nIn, withPot: true }), 2 << 20);
  // Controls for the token itself: a corrupted token and a token-shaped random string.
  const flip = pot.slice(0, 40) + (pot[40] === "A" ? "B" : "A") + pot.slice(41);
  const badPot = await pull("gvs_corrupted_pot", build({ n: nOut, withPot: true, potValue: flip }), 2 << 20);
  const junk = Buffer.from(Array.from({ length: 87 }, () => (Math.random() * 256) | 0)).toString("base64url");
  const junkPot = await pull("gvs_random_pot", build({ n: nOut, withPot: true, potValue: junk }), 2 << 20);
  result.potValidatedObserved = badPot.bytes < (2 << 20) || junkPot.bytes < (2 << 20);
  result.accepted = good.bytes >= Math.min(want, +fmt.contentLength || want);
  result.potRequiredObserved = noPot.bytes < good.bytes;
  result.nRequiredObserved = badN.bytes < Math.min(good.bytes, 2 << 20);
} catch (e) { result.error = String(e.message || e).slice(0, 600); console.log("ERROR", result.error); }
console.log(JSON.stringify({ engine: result.engine, client: result.client, accepted: !!result.accepted, potRequiredObserved: result.potRequiredObserved, potValidatedObserved: result.potValidatedObserved, nRequiredObserved: result.nRequiredObserved, error: result.error }));
appendFileSync(join(ROOT, arg("out", "results/acceptance.jsonl")), JSON.stringify(result) + "\n");
process.exit(0);
