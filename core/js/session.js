// BoxTube core: session logic for the TV clients (plain format URLs; signature and n solved by the slim player).
// Runs in the engine after harness/js/shim.js and driver.js. Synchronous: HTTP goes through __host_http.
// Ported from harness/ref/accept.mjs (bootstrap, innertubePlayer, format URL handling).
//   bt_boot(client, videoId, savedJson) -> "playerId\nplayerPath\nvariant\nuserAgent"; savedJson = bt_state() of an
//                             earlier resolve ("" for none): its visitor data and cookies are kept, so that one
//                             visitor-bound PO token serves the whole session
//   bt_state()                -> {"visitorData":..., "jar":{...}} to save
//   bt_player(sts)            -> playability status ("OK"), throws otherwise
//   bt_challenges()           -> JS expression that solves every n / signature of this video (for re-recording a slim player)
//   bt_formats(pot)           -> "v\tkey\tvalue", "r\tkey\tvalue" (viewing reports) and "f\t..." lines; pot ("" for none) is added to every URL
//   bt_list(kind, arg, saved) -> "i\t..." lines: search results or the home page (see below)
(function (g) {
  var UA_WEB = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36";
  var UA_COBALT = "Mozilla/5.0 (ChromiumStylePlatform) Cobalt/25.lts.30.1034943-gold (unlike Gecko), Unknown_TV_Unknown_0/Unknown (Unknown, Unknown)";
  // Client definitions follow yt-dlp's INNERTUBE_CLIENTS. variant = the player build to solve with and take the
  // signature timestamp from; the plain builds are accepted for these clients (report/notes-player-slicing.md).
  var CLIENTS = {
    tv_simply: { name: "TVHTML5_SIMPLY", id: 75, version: "1.0", ua: UA_COBALT, boot: "watch", variant: "main" },
    tv_samsung: { name: "TVHTML5", id: 7, version: "5.20260707", ua: "Mozilla/5.0 (SMART-TV; Linux; Tizen 2.4.0) AppleWebKit/538.1 (KHTML, like Gecko) Version/2.4.0 TV Safari/538.1", boot: "tv", variant: "tv",
      extra: { deviceMake: "Samsung", deviceModel: "UKS9800", osName: "Tizen", osVersion: "2.4.0" } }
  };
  var VARIANTS = { main: "player_ias.vflset/en_US/base.js", tcl: "player_ias_tcl.vflset/en_US/base.js", tv: "tv-player-ias.vflset/tv-player-ias.js" };
  var S = null;
  // "Bearer <token>" when an account is in use (account.js). YouTube's API accepts it from the full TV client
  // (TVHTML5, client name 7) only; WEB, MWEB and TVHTML5_SIMPLY answer 400 INVALID_ARGUMENT (2026-12-12), so those
  // requests stay logged out.
  var auth = "";
  // The web sign-in (account.js bt_use_web_account): youtube.com's own cookies, sent only with the web client's requests
  // (webHttp, used by web.js), with the authorization header youtube.com's page computes from them (SAPISIDHASH).
  // Cookies YouTube sets on those answers go back into this jar (saved encrypted by the core), never into the
  // visitor's plain-text session.
  var webAuth = null;
  function sha1(str) {   // hex SHA-1 of a UTF-8 string
    var b = unescape(encodeURIComponent(str)), n = b.length, words = [], i, j;
    for (i = 0; i < n; i++) words[i >> 2] |= b.charCodeAt(i) << (24 - (i % 4) * 8);
    words[n >> 2] |= 0x80 << (24 - (n % 4) * 8);
    words[(((n + 8) >> 6) + 1) * 16 - 1] = n * 8;
    var h0 = 0x67452301, h1 = 0xefcdab89, h2 = 0x98badcfe, h3 = 0x10325476, h4 = 0xc3d2e1f0, w = new Array(80);
    for (i = 0; i < words.length; i += 16) {
      var a = h0, bb = h1, c = h2, d = h3, e = h4;
      for (j = 0; j < 80; j++) {
        w[j] = j < 16 ? words[i + j] | 0 : (function (x) { return (x << 1) | (x >>> 31); })(w[j - 3] ^ w[j - 8] ^ w[j - 14] ^ w[j - 16]);
        var f = j < 20 ? (bb & c) | (~bb & d) : j < 40 ? bb ^ c ^ d : j < 60 ? (bb & c) | (bb & d) | (c & d) : bb ^ c ^ d;
        var k = j < 20 ? 0x5a827999 : j < 40 ? 0x6ed9eba1 : j < 60 ? 0x8f1bbcdc : 0xca62c1d6;
        var t = (((a << 5) | (a >>> 27)) + f + e + k + w[j]) | 0;
        e = d; d = c; c = (bb << 30) | (bb >>> 2); bb = a; a = t;
      }
      h0 = (h0 + a) | 0; h1 = (h1 + bb) | 0; h2 = (h2 + c) | 0; h3 = (h3 + d) | 0; h4 = (h4 + e) | 0;
    }
    return [h0, h1, h2, h3, h4].map(function (x) { return ("0000000" + (x >>> 0).toString(16)).slice(-8); }).join("");
  }
  function sapisidHash(jar) {   // "SAPISIDHASH <time>_<sha1(time SAPISID origin)>", and the 1P / 3P forms youtube.com adds
    var ts = Math.floor(Date.now() / 1000), o = "https://www.youtube.com", out = [];
    function one(name, cookie) { if (jar[cookie]) out.push(name + " " + ts + "_" + sha1(ts + " " + jar[cookie] + " " + o)); }
    one("SAPISIDHASH", "SAPISID"); one("SAPISID1PHASH", "__Secure-1PAPISID"); one("SAPISID3PHASH", "__Secure-3PAPISID");
    return out.join(" ");
  }
  function webHttp(method, url, headers, body) {
    if (!webAuth || !/^https:\/\/(www|accounts)\.youtube\.com\//.test(url)) return http(method, url, headers, body);
    var h = {}, k, i, m;
    for (k in headers) h[k] = headers[k];
    h.cookie = cookieHeader(webAuth.jar);
    if (webAuth.ua) h["user-agent"] = webAuth.ua;
    delete h["x-goog-visitor-id"];
    if (url.indexOf("https://www.youtube.com/youtubei/") === 0) { h.authorization = sapisidHash(webAuth.jar); h["x-goog-authuser"] = "0"; h["x-origin"] = "https://www.youtube.com"; }
    var r = http(method, url, h, body);
    for (i = 0; i < r.cookies.length; i++) {
      m = /^([^=]+)=([^;]*)/.exec(r.cookies[i]);
      if (m && m[2] && m[2] !== "EXPIRED" && webAuth.jar[m[1]] !== m[2]) { webAuth.jar[m[1]] = m[2]; webAuth.changed = true; (webAuth.touched = webAuth.touched || {})[m[1]] = m[2]; }
    }
    return { status: r.status, cookies: [], body: r.body };
  }
  // Renews the session's short-lived cookies (__Secure-1PSIDTS, __Secure-3PSIDTS, SIDCC...) the way youtube.com does
  // in a hidden frame: RotateCookiesPage gives a number, RotateCookies answers with new cookies (webHttp keeps them).
  // Behaviour learnt from Grayjay's plugin (report/notes-desktop-build.md). Returns "" when renewed, else why not.
  function rotateWeb() {
    if (!webAuth) return "not signed in on the web";
    var why = rotateOnce();
    // Refused (429 when the cookies are still fresh, or a failure): the daily renewal tries again in an hour, not on
    // every request.
    if (why) { webAuth.rotatedAt = Date.now() - 23 * 3600 * 1000; webAuth.changed = true; }
    return why;
  }
  function rotateOnce() {
    var page = "https://accounts.youtube.com/RotateCookiesPage?origin=https://www.youtube.com&yt_pid=1";
    var before = webAuth.jar["__Secure-1PSIDTS"];
    var r = webHttp("GET", page, { referer: "https://www.youtube.com/", accept: "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8",
      "accept-language": "en-US,en;q=0.9", "sec-fetch-site": "same-site", "sec-fetch-mode": "navigate", "sec-fetch-dest": "iframe" });
    if (r.status === 401) return "the session has ended; sign in again";
    if (r.status !== 200) return "RotateCookiesPage HTTP " + r.status;
    var m = /\binit\(\s*(["'])(-?\d{1,32})\1\s*,/.exec(r.body);
    if (!m) return "RotateCookiesPage without its number";
    r = webHttp("POST", "https://accounts.youtube.com/RotateCookies", { origin: "https://accounts.youtube.com", referer: page, "content-type": "application/json",
      accept: "*/*", "accept-language": "en-US,en;q=0.9", "sec-fetch-site": "same-origin", "sec-fetch-mode": "same-origin", "sec-fetch-dest": "empty" },
      JSON.stringify([null, m[2], 1]));
    if (r.status === 401) return "the session has ended; sign in again";
    if (r.status !== 200) return "RotateCookies HTTP " + r.status;
    webAuth.rotatedAt = Date.now(); webAuth.changed = true;
    return webAuth.jar["__Secure-1PSIDTS"] !== before ? "" : "RotateCookies gave no new cookie";
  }

  function http(method, url, headers, body) {
    var h = "", k;
    if (auth && url.indexOf("https://www.youtube.com/youtubei/") === 0 && headers["x-youtube-client-name"] === "7") headers = Object.assign({ authorization: auth }, headers);
    for (k in headers) if (headers[k] != null && headers[k] !== "") h += k + ": " + headers[k] + "\n";
    var meta = __host_http(method, url, h, body || "").split("\n");
    return { status: +meta[0], cookies: meta.slice(1), body: __host_http_body() };
  }
  function why(r) {   // YouTube's reason for a refused API request, when it gives one
    try { var e = JSON.parse(r.body).error; return e ? " (" + (e.status ? e.status + ": " : "") + e.message + ")" : ""; } catch (x) { return ""; }
  }
  function cookieHeader(jar) { var a = [], k; for (k in jar) a.push(k + "=" + jar[k]); return a.join("; "); }
  function dec(s) { try { return decodeURIComponent(s.replace(/\+/g, " ")); } catch (e) { return s; } }
  function qparse(q) {   // "a=1&b=2" -> {a:"1", b:"2"}
    var o = {}, parts = q.split("&"), i, p, e;
    for (i = 0; i < parts.length; i++) { p = parts[i]; if (!p) continue; e = p.indexOf("="); o[dec(e < 0 ? p : p.slice(0, e))] = e < 0 ? "" : dec(p.slice(e + 1)); }
    return o;
  }
  function qget(url, key) { var i = url.indexOf("?"); if (i < 0) return null; var o = qparse(url.slice(i + 1)); return Object.prototype.hasOwnProperty.call(o, key) ? o[key] : null; }
  function qset(url, key, value) {
    var i = url.indexOf("?"), base = i < 0 ? url : url.slice(0, i), parts = i < 0 ? [] : url.slice(i + 1).split("&"), out = [], done = false, j, e, k;
    for (j = 0; j < parts.length; j++) {
      if (!parts[j]) continue;
      e = parts[j].indexOf("="); k = dec(e < 0 ? parts[j] : parts[j].slice(0, e));
      if (k === key) { if (!done) out.push(encodeURIComponent(key) + "=" + encodeURIComponent(value)); done = true; } else out.push(parts[j]);
    }
    if (!done) out.push(encodeURIComponent(key) + "=" + encodeURIComponent(value));
    return base + "?" + out.join("&");
  }
  function clean(s) { return String(s == null ? "" : s).replace(/[\t\r\n]+/g, " "); }

  // The current player version, from the small embed script (565 bytes; the watch page is 1.6 MB and slow to build),
  // read ahead of any video: "<player id>\n<variant path>\n<variant>" for the client.
  g.bt_player_version = function (clientKey) {
    var C = CLIENTS[clientKey];
    if (!C) throw new Error("unknown client " + clientKey);
    var r = http("GET", "https://www.youtube.com/iframe_api", { "user-agent": UA_WEB });
    if (r.status !== 200) throw new Error("embed script HTTP " + r.status);
    var m = /\/s\\?\/player\\?\/([0-9a-f]{8})\\?\//.exec(r.body);
    if (!m) throw new Error("no player id in the embed script");
    return [m[1], VARIANTS[C.variant], C.variant].join("\n");
  };

  // knownPlayer: the player id read ahead (bt_player_version); with it and a saved session the page is not needed.
  g.bt_boot = function (clientKey, vid, savedJson, knownPlayer) {
    var C = CLIENTS[clientKey];
    if (!C) throw new Error("unknown client " + clientKey);
    if (!/^[\w-]{11}$/.test(vid)) throw new Error("not a video id: " + vid);
    var saved = null;
    try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    var jar = saved && saved.jar ? saved.jar : { SOCS: "CAI" };
    if (knownPlayer && saved && saved.visitorData) {
      S = { C: C, key: clientKey, vid: vid, jar: jar, visitorData: saved.visitorData, web: saved.web || null, playerId: knownPlayer, pr: null, fmts: null, sts: 0 };
      return [knownPlayer, VARIANTS[C.variant], C.variant, C.ua].join("\n");
    }
    var url = C.boot === "tv" ? "https://www.youtube.com/tv" : "https://www.youtube.com/watch?v=" + vid + "&bpctr=9999999999&has_verified=1";
    var r = http("GET", url, { "user-agent": C.boot === "watch" ? UA_WEB : C.ua, "accept-language": "en-US,en;q=0.9", cookie: cookieHeader(jar) });
    if (r.status !== 200) throw new Error("bootstrap page HTTP " + r.status);
    for (var i = 0; i < r.cookies.length; i++) { var m = /^([^=]+)=([^;]*)/.exec(r.cookies[i]); if (m) jar[m[1]] = m[2]; }
    var page = r.body;
    var vm = /"VISITOR_DATA":"([^"]+)"/.exec(page) || /"visitorData":"([^"]+)"/.exec(page);
    var pm = /\/s\/player\/([0-9a-f]{8})\//.exec(page);
    if (!vm) throw new Error("no visitor data in the bootstrap page");
    if (!pm) throw new Error("no player id in the bootstrap page");
    var visitorData = vm[1];
    try { visitorData = JSON.parse('"' + vm[1] + '"'); } catch (e) {}
    if (saved && saved.visitorData) visitorData = saved.visitorData;
    var web = saved && saved.web ? saved.web : null, wv = /"INNERTUBE_CLIENT_VERSION":"([^"]+)"/.exec(page);
    if (C.boot === "watch" && wv) web = { version: wv[1], at: Date.now() };
    S = { C: C, key: clientKey, vid: vid, jar: jar, visitorData: visitorData, web: web, playerId: pm[1], pr: null, fmts: null, sts: 0 };
    return [pm[1], VARIANTS[C.variant], C.variant, C.ua].join("\n");
  };

  // Video lists from tv_simply: kind "search" (arg = query) or "home". One page: tv_simply sends no continuation
  // (about 20 search results, 24 home videos). Uses and updates the same saved session as bt_boot.
  //   -> one line per video in the __bt.line format (live: 0 = recorded, 1 = live now, 2 = upcoming)
  g.bt_list = function (kind, arg, savedJson) {
    var C = CLIENTS.tv_simply, saved = null;
    try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    g.__bt.session(saved);
    var client = { clientName: C.name, clientVersion: C.version, userAgent: C.ua, hl: "en", timeZone: "UTC", utcOffsetMinutes: 0 };
    if (S.visitorData) client.visitorData = S.visitorData;
    var body = { context: { client: client } }, ep;
    if (kind === "search") { ep = "search"; body.query = String(arg); }
    else if (kind === "home") { ep = "browse"; body.browseId = "default"; }
    else throw new Error("unknown list " + kind);
    var r = http("POST", "https://www.youtube.com/youtubei/v1/" + ep + "?prettyPrint=false", {
      "content-type": "application/json", "user-agent": C.ua, origin: "https://www.youtube.com", "x-youtube-client-name": String(C.id),
      "x-youtube-client-version": C.version, "x-goog-visitor-id": S.visitorData, cookie: cookieHeader(S.jar) }, JSON.stringify(body));
    if (r.status !== 200) throw new Error(ep + " request HTTP " + r.status);
    for (var i = 0; i < r.cookies.length; i++) { var m = /^([^=]+)=([^;]*)/.exec(r.cookies[i]); if (m) S.jar[m[1]] = m[2]; }
    var j = JSON.parse(r.body);
    if (!S.visitorData && j.responseContext && j.responseContext.visitorData) S.visitorData = j.responseContext.visitorData;
    var lines = [], seen = {};
    function text(t) { if (!t) return ""; if (t.simpleText != null) return t.simpleText; var s = "", k; for (k = 0; t.runs && k < t.runs.length; k++) s += t.runs[k].text; return s; }
    function seconds(s) { var p = String(s).split(":"), n = 0, k; if (!/^\d+(:\d+)+$/.test(s)) return 0; for (k = 0; k < p.length; k++) n = n * 60 + +p[k]; return n; }
    function thumb(v) {   // widest 16:9 picture up to 480 wide: sharp enough for a grid tile, small to download
      var list = (v.thumbnail && v.thumbnail.thumbnails) || [], best = null, k, t;
      for (k = 0; k < list.length; k++) { t = list[k]; if (t.width <= 480 && Math.abs(t.width / t.height - 16 / 9) < 0.1 && (!best || t.width > best.width)) best = t; }
      return best ? best.url : "https://i.ytimg.com/vi/" + v.videoId + "/mqdefault.jpg";
    }
    function item(v) {
      if (!v.videoId || seen[v.videoId]) return;
      seen[v.videoId] = 1;
      var live = 0, duration = text(v.lengthText), k, o;
      for (k = 0; v.thumbnailOverlays && k < v.thumbnailOverlays.length; k++) {
        o = v.thumbnailOverlays[k].thumbnailOverlayTimeStatusRenderer;
        if (!o) continue;
        if (o.style === "LIVE") live = 1; else if (o.style === "UPCOMING") live = 2;
        if (!duration && !live) duration = text(o.text);
      }
      for (k = 0; v.badges && k < v.badges.length; k++) { o = v.badges[k].metadataBadgeRenderer; if (o && /LIVE/.test(o.style || "")) live = 1; }
      lines.push(g.__bt.line({ id: v.videoId, title: text(v.title), channel: text(v.longBylineText) || text(v.shortBylineText), lengthSeconds: live ? 0 : seconds(duration),
        duration: live ? "" : duration, views: text(v.shortViewCountText) || text(v.viewCountText), published: text(v.publishedTimeText), thumbnail: thumb(v), live: live }));
    }
    (function walk(o) {   // every video in page order, whatever shelves hold them
      if (!o || typeof o !== "object") return;
      if (Array.isArray(o)) { for (var a = 0; a < o.length; a++) walk(o[a]); return; }
      for (var key in o) { if (key === "compactVideoRenderer" || key === "videoRenderer") item(o[key]); else walk(o[key]); }
    })(j.contents);
    return lines.join("\n");
  };

  g.bt_state = function () { var o = { visitorData: S.visitorData, jar: S.jar }; if (S.web) o.web = S.web; if (S.tv) o.tv = S.tv; return JSON.stringify(o); };

  // The person's answer to YouTube's cookie question, as the web sign-in's cookies have it (SOCS): "" accepted (or no web
  // sign-in: the logged-out session starts with it), else "none", "undecided", "rejected" or "unknown". Without a yes
  // YouTube gives no home page ("Your YouTube history is off").
  function cookieAnswer() {
    var v = webAuth ? webAuth.jar.SOCS || "" : "CAI";
    return /^CAI/.test(v) ? "" : !v ? "none" : /^CAA/.test(v) ? "undecided" : /^CAE/.test(v) ? "rejected" : "unknown";
  }

  // Shared with web.js.
  g.__bt = { cookieAnswer: cookieAnswer, http: http, webHttp: webHttp, rotateWeb: rotateWeb, why: why,
    setWebAuth: function (a) { webAuth = a; }, webAuth: function () { return webAuth; }, sha1: sha1, cookieHeader: cookieHeader, clean: clean, UA_WEB: UA_WEB, setAuth: function (a) { auth = a || ""; },
    session: function (saved) { S = { C: CLIENTS.tv_simply, key: "tv_simply", jar: saved && saved.jar ? saved.jar : { SOCS: "CAI" }, visitorData: saved && saved.visitorData ? saved.visitorData : "", web: saved && saved.web ? saved.web : null, tv: saved && saved.tv ? saved.tv : null }; return S; },
    // One list line: i id title channel channelId avatar lengthSeconds duration views published thumbnail live snippet
    line: function (o) { return ["i", o.id, clean(o.title), clean(o.channel), clean(o.channelId), clean(o.avatar), o.lengthSeconds || 0, clean(o.duration), clean(o.views), clean(o.published), clean(o.thumbnail), o.live || 0, clean(o.snippet),
      o.type || 0, clean(o.playlistId), o.index == null ? -1 : o.index, o.members ? 1 : 0].join("\t"); } };   // type: 0 video, 1 Short, 2 playlist

  g.bt_player = function (sts) {
    var C = S.C, client = { clientName: C.name, clientVersion: C.version, userAgent: C.ua }, k;
    for (k in C.extra || {}) client[k] = C.extra[k];
    client.visitorData = S.visitorData; client.hl = "en"; client.timeZone = "UTC"; client.utcOffsetMinutes = 0;
    var body = { context: { client: client }, videoId: S.vid, playbackContext: { contentPlaybackContext: { html5Preference: "HTML5_PREF_WANTS", signatureTimestamp: +sts } }, contentCheckOk: true, racyCheckOk: true };
    var r = http("POST", "https://www.youtube.com/youtubei/v1/player?prettyPrint=false", {
      "content-type": "application/json", "user-agent": C.ua, origin: "https://www.youtube.com", "x-youtube-client-name": String(C.id),
      "x-youtube-client-version": C.version, "x-goog-visitor-id": S.visitorData, cookie: cookieHeader(S.jar) }, JSON.stringify(body));
    if (r.status !== 200) throw new Error("player request HTTP " + r.status + why(r));
    var pr = JSON.parse(r.body), ps = pr.playabilityStatus || {};
    if (ps.status !== "OK") throw new Error("not playable: " + ps.status + (ps.reason ? " (" + ps.reason + ")" : ""));
    var sd = pr.streamingData || {};
    S.pr = pr; S.sts = +sts; S.fmts = [];
    var all = (sd.adaptiveFormats || []).concat(sd.formats || []), muxed = sd.formats || [];
    for (var i = 0; i < all.length; i++) {
      var f = all[i], base = null, sIn = null, sp = "signature";
      if (f.drmFamilies) continue;
      if (f.url) base = f.url;
      else if (f.signatureCipher) { var q = qparse(f.signatureCipher); base = q.url; sIn = q.s; sp = q.sp || "signature"; }
      // No address: kept for SABR when the answer has a SABR address (plan-sabr.md), not for muxed formats (SABR
      // carries separate tracks only).
      if (!base && (!sd.serverAbrStreamingUrl || muxed.indexOf(f) >= 0)) continue;
      S.fmts.push({ f: f, base: base, sIn: sIn, sp: sp, nIn: qget(base, "n"), muxed: muxed.indexOf(f) >= 0 });
    }
    var hn = /\/n\/([^\/]+)/.exec(sd.hlsManifestUrl || "");   // a live manifest carries n in its path, solved like the formats'
    S.hlsN = hn ? hn[1] : "";
    S.sabrN = qget(sd.serverAbrStreamingUrl || "", "n") || "";   // SABR address (plan-sabr.md): n solved like the formats'
    if (!S.fmts.length) throw new Error("no format URLs and no SABR address for this client (" + all.length + " formats listed)");
    return ps.status;
  };

  g.bt_challenges = function () {
    var seen = {}, out = [], i, x;
    if (S && S.hlsN) { seen["n" + S.hlsN] = 1; out.push("yt_solve('n'," + JSON.stringify(S.hlsN) + ")"); }
    if (S && S.sabrN && !seen["n" + S.sabrN]) { seen["n" + S.sabrN] = 1; out.push("yt_solve('n'," + JSON.stringify(S.sabrN) + ")"); }
    for (i = 0; S && S.fmts && i < S.fmts.length; i++) {
      x = S.fmts[i];
      if (!x.base) continue;
      if (x.nIn && !seen["n" + x.nIn]) { seen["n" + x.nIn] = 1; out.push("yt_solve('n'," + JSON.stringify(x.nIn) + ")"); }
      if (x.sIn && !seen["s" + x.sIn]) { seen["s" + x.sIn] = 1; out.push("yt_solve('sig'," + JSON.stringify(x.sIn) + ")"); }
    }
    return out.join(",");
  };

  g.bt_formats = function (pot) {
    var vd = S.pr.videoDetails || {}, nDone = {}, sDone = {}, lines = [], i;
    function v(k, val) { lines.push("v\t" + k + "\t" + clean(val)); }
    v("id", S.vid); v("title", vd.title); v("author", vd.author); v("length_seconds", vd.lengthSeconds || 0);
    var th = (vd.thumbnail && vd.thumbnail.thumbnails) || [], big = null;   // the largest picture, for audio-only playback
    for (i = 0; i < th.length; i++) if (th[i].url && (!big || (th[i].width || 0) > (big.width || 0))) big = th[i];
    v("thumbnail", big ? big.url.split("?")[0] : "https://i.ytimg.com/vi/" + S.vid + "/hqdefault.jpg");
    // Live: no byte lengths; the HLS manifest lists muxed MPEG-TS segments (bt_live_open), the DASH one numbered segments.
    var sd = S.pr.streamingData || {};
    var hls = sd.hlsManifestUrl || "";
    if (hls && S.hlsN) {
      if (!(S.hlsN in nDone)) nDone[S.hlsN] = yt_solve("n", S.hlsN);
      if (typeof nDone[S.hlsN] !== "string" || nDone[S.hlsN] === S.hlsN) throw new Error("n was not transformed (live manifest)");
      hls = hls.replace("/n/" + S.hlsN + "/", "/n/" + nDone[S.hlsN] + "/");
    }
    if (hls && pot) hls = hls.replace(/\/$/, "") + "/pot/" + pot;   // the playlists pass n and the token on to every segment
    v("live", vd.isLive ? 1 : vd.isUpcoming ? 2 : 0); v("hls", hls);
    v("dash", sd.dashManifestUrl || "");
    v("client", S.key); v("player", S.playerId); v("sts", S.sts); v("user_agent", S.C.ua);
    // SABR (plan-sabr.md): the address with n solved, the streamer config (base64url) and the client as the requests
    // must name it. Empty when the answer has no SABR address.
    var sabr = sd.serverAbrStreamingUrl || "", mc = S.pr.playerConfig && S.pr.playerConfig.mediaCommonConfig;
    if (sabr && S.sabrN) {
      if (!(S.sabrN in nDone)) nDone[S.sabrN] = yt_solve("n", S.sabrN);
      if (typeof nDone[S.sabrN] !== "string" || nDone[S.sabrN] === S.sabrN) sabr = "";   // unsolved: no SABR, the rest still works
      else sabr = qset(sabr, "n", nDone[S.sabrN]);
    }
    var ex = S.C.extra || {};
    v("sabr_url", sabr);
    v("sabr_config", sabr && mc && mc.mediaUstreamerRequestConfig && mc.mediaUstreamerRequestConfig.videoPlaybackUstreamerConfig || "");
    v("sabr_client", [S.C.id, S.C.version, ex.osName || "", ex.osVersion || "", ex.deviceMake || "", ex.deviceModel || ""].join(","));
    // Subtitles: one line per track, its address asking for WebVTT.
    //   s  language  name  auto (1: speech recognition)  url
    var ct = S.pr.captions && S.pr.captions.playerCaptionsTracklistRenderer && S.pr.captions.playerCaptionsTracklistRenderer.captionTracks || [];
    for (i = 0; i < ct.length; i++) {
      var cu = String(ct[i].baseUrl || "");
      if (!cu) continue;
      if (cu.charAt(0) === "/") cu = "https://www.youtube.com" + cu;
      cu = cu.replace(/([?&])fmt=[^&]*&?/, "$1").replace(/[?&]$/, "") + "&fmt=vtt";
      var cn = ct[i].name ? (ct[i].name.simpleText != null ? ct[i].name.simpleText : (ct[i].name.runs || []).map(function (x) { return x.text; }).join("")) : ct[i].languageCode;
      lines.push(["s", clean(ct[i].languageCode), clean(cn), ct[i].kind === "asr" ? 1 : 0, cu].join("\t"));
    }
    // Viewing reports (bt_report_*): the addresses YouTube's player reports to, and the visitor's cookies they go with.
    var pt = S.pr.playbackTracking || {};
    if (pt.videostatsPlaybackUrl) lines.push("r\tplayback\t" + clean(pt.videostatsPlaybackUrl.baseUrl));
    if (pt.videostatsWatchtimeUrl) lines.push("r\twatchtime\t" + clean(pt.videostatsWatchtimeUrl.baseUrl));
    lines.push("r\tcookie\t" + clean(cookieHeader(S.jar)));
    for (i = 0; i < S.fmts.length; i++) {
      var x = S.fmts[i], f = x.f, url = x.base || "";
      if (url && x.nIn) {
        if (!(x.nIn in nDone)) nDone[x.nIn] = yt_solve("n", x.nIn);
        var n = nDone[x.nIn];
        if (typeof n !== "string" || !n || n === x.nIn) throw new Error("n was not transformed");
        url = qset(url, "n", n);
      }
      if (x.sIn) {
        if (!(x.sIn in sDone)) sDone[x.sIn] = yt_solve("sig", x.sIn);
        var s = sDone[x.sIn];
        if (typeof s !== "string" || !s) throw new Error("signature was not solved");
        url = qset(url, x.sp, s);
      }
      if (url && pot) url = qset(url, "pot", pot);
      var mm = /^([^;]+);\s*codecs="([^"]*)"/.exec(f.mimeType || "") || [null, f.mimeType || "", ""];
      // Videos with several audio tracks (YouTube's dubs): which language, and whether it is the original or the
      // default. The URL's xtags say "acont=original" / "acont=dubbed-auto" and "lang=en-US"; audioTrack has the
      // name ("English (United States) original") and the id ("en-US.4", .4 being the original).
      var at = f.audioTrack || {}, xt = decodeURIComponent((/[?&]xtags=([^&]*)/.exec(url) || [])[1] || "");
      var lang = (/(?:^|:)lang=([^:]+)/.exec(xt) || [])[1] || String(at.id || "").replace(/\.\d+$/, "");
      var acont = (/(?:^|:)acont=([^:]+)/.exec(xt) || [])[1] || "";
      var track = !f.audioTrack && !acont ? 0 : acont === "original" || /\.4$/.test(at.id || "") || /original/i.test(at.displayName || "") ? 1 : at.audioIsDefault ? 2 : 3;
      // f  itag  mime  codecs  width  height  fps  bitrate  contentLength  sampleRate  channels  quality  muxed  url
      //    track (0 only one, 1 original, 2 YouTube's default, 3 another dub)  language  trackName
      //    for SABR: lastModified  xtags  init "start-end"  index "start-end" (bytes, inclusive)
      var rng = function (r) { return r ? r.start + "-" + r.end : ""; };
      lines.push(["f", f.itag, clean(mm[1]), clean(mm[2]), f.width || 0, f.height || 0, f.fps || 0, f.bitrate || 0, f.contentLength || 0,
        f.audioSampleRate || 0, f.audioChannels || 0, clean(f.qualityLabel || ""), x.muxed ? 1 : 0, url, track, clean(lang), clean(at.displayName || ""),
        clean(f.lastModified || ""), clean(f.xtags || ""), rng(f.initRange), rng(f.indexRange)].join("\t"));
    }
    return lines.join("\n");
  };
})(globalThis);
