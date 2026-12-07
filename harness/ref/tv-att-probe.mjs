// What does the TVHTML5 client offer for attestation? Logged out, one page fetch + a few Innertube calls.
// Usage: node harness/ref/tv-att-probe.mjs [--video ID]
const args = process.argv.slice(2), arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const video = arg("video", "aqz-KE-bpKQ");
const UA = "Mozilla/5.0 (ChromiumStylePlatform) Cobalt/25.lts.30.1034943-gold (unlike Gecko), Unknown_TV_Unknown_0/Unknown (Unknown, Unknown)";
const jar = new Map([["SOCS", "CAI"]]), cookie = () => [...jar].map(([k, v]) => k + "=" + v).join("; ");
const res = await fetch("https://www.youtube.com/tv", { headers: { "user-agent": UA, "accept-language": "en-US,en;q=0.9", cookie: cookie() } });
for (const sc of res.headers.getSetCookie()) { const m = sc.match(/^([^=]+)=([^;]*)/); if (m) jar.set(m[1], m[2]); }
const page = await res.text();
const cfg = {};
for (const m of page.matchAll(/ytcfg\.set\s*\(\s*(\{.+?\})\s*\)\s*;/g)) { try { Object.assign(cfg, JSON.parse(m[1])); } catch {} }
const ctx = cfg.INNERTUBE_CONTEXT;
console.log(JSON.stringify({ http: res.status, pageBytes: page.length, hasYtAtN: /ytAtN/.test(page), hasBgChallenge: /bgChallenge|interpreterUrl/.test(page), eventId: !!cfg.EVENT_ID,
  client: ctx?.client?.clientName, version: ctx?.client?.clientVersion, visitorChars: (cfg.VISITOR_DATA || ctx?.client?.visitorData || "").length,
  scripts: [...page.matchAll(/<script[^>]+src="([^"]+)"/g)].map((m) => m[1].slice(0, 90)), cfgKeysAtt: Object.keys(cfg).filter((k) => /ATT|BOTGUARD|PO_?TOKEN|INTEGRITY|EOM/i.test(k)) }));
const hdr = { "content-type": "application/json", "user-agent": UA, origin: "https://www.youtube.com", "x-youtube-client-name": "7", "x-youtube-client-version": ctx.client.clientVersion, "x-goog-visitor-id": cfg.VISITOR_DATA || ctx.client.visitorData || "", cookie: cookie() };
const post = async (ep, body) => { const r = await fetch(`https://www.youtube.com/youtubei/v1/${ep}?prettyPrint=false`, { method: "POST", headers: hdr, body: JSON.stringify({ context: ctx, ...body }) }); let j = null; try { j = await r.json(); } catch {} return { status: r.status, j }; };
const g = await post("att/get", { engagementType: "ENGAGEMENT_TYPE_UNBOUND" });
console.log("att/get", JSON.stringify({ status: g.status, keys: g.j && Object.keys(g.j), challengeChars: g.j?.challenge?.length, bg: g.j?.bgChallenge && { globalName: g.j.bgChallenge.globalName, programChars: g.j.bgChallenge.program?.length, interpreterUrl: JSON.stringify(g.j.bgChallenge.interpreterUrl).slice(0, 160), hash: g.j.bgChallenge.interpreterHash }, error: g.j?.error?.message }));
const p = await post("player", { videoId: video, playbackContext: { contentPlaybackContext: { html5Preference: "HTML5_PREF_WANTS" } }, contentCheckOk: true, racyCheckOk: true });
const sd = p.j?.streamingData || {}, fm = (sd.adaptiveFormats || []).concat(sd.formats || []);
console.log("player", JSON.stringify({ status: p.status, playability: p.j?.playabilityStatus?.status, reason: p.j?.playabilityStatus?.reason, formats: fm.length, withUrl: fm.filter((f) => f.url).length, withCipher: fm.filter((f) => f.signatureCipher).length, sabr: !!sd.serverAbrStreamingUrl,
  sabrClient: sd.serverAbrStreamingUrl ? new URL(sd.serverAbrStreamingUrl).searchParams.get("c") : null, potKeys: JSON.stringify(p.j).match(/"[a-zA-Z]*(?:[pP]oToken|[iI]ntegrity|[aA]ttestation)[a-zA-Z]*"/g)?.filter((v, i, a) => a.indexOf(v) === i) }));
