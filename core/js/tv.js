// BoxTube core: pages of the full TV client (TVHTML5), in the same line format as web.js (i items, s shelves,
// c next page). This client is the only one YouTube's API accepts a signed-in account from (account.js), so the
// account's own lists come from here: its subscriptions feed and its home page.
//   bt_tv(kind, arg, savedJson) -> lines; kind "subscriptions", "home" or "more" (arg = the token after "tv:")
(function (g) {
  var B = g.__bt;
  var UA_TV = "Mozilla/5.0 (ChromiumStylePlatform) Cobalt/25.lts.30.1034943-gold (unlike Gecko), Unknown_TV_Unknown_0/Unknown (Unknown, Unknown)";
  var DAY = 24 * 3600 * 1000;

  // The TV app's client version, from its start page, kept a day in the saved session.
  function version(S) {
    if (S.tv && S.tv.version && Date.now() - S.tv.at < DAY) return S.tv.version;
    var r = B.http("GET", "https://www.youtube.com/tv", { "user-agent": UA_TV, "accept-language": "en-US,en;q=0.9", cookie: "SOCS=CAI" });
    var m = r.status === 200 && /"INNERTUBE_CLIENT_VERSION":"([^"]+)"/.exec(r.body);
    if (!m) throw new Error("no client version in the TV start page (HTTP " + r.status + ")");
    S.tv = { version: m[1], at: Date.now() };
    return m[1];
  }

  function call(S, ep, body) {
    var v = version(S);
    body.context = { client: { clientName: "TVHTML5", clientVersion: v, userAgent: UA_TV, hl: "en" } };
    var r = B.http("POST", "https://www.youtube.com/youtubei/v1/" + ep + "?prettyPrint=false", {
      "content-type": "application/json", "user-agent": UA_TV, origin: "https://www.youtube.com", "x-youtube-client-name": "7", "x-youtube-client-version": v },
      JSON.stringify(body));
    if (r.status !== 200) throw new Error("TV " + ep + " request HTTP " + r.status + B.why(r));
    return JSON.parse(r.body);
  }

  function text(t) { if (!t) return ""; if (t.simpleText != null) return t.simpleText; var s = "", i; for (i = 0; t.runs && i < t.runs.length; i++) s += t.runs[i].text; return s; }
  function label(t) { return t && t.accessibility && t.accessibility.accessibilityData ? t.accessibility.accessibilityData.label : ""; }
  function seconds(s) { var p = String(s).split(":"), n = 0, k; if (!/^\d+(:\d+)+$/.test(s)) return 0; for (k = 0; k < p.length; k++) n = n * 60 + +p[k]; return n; }
  function channelOf(o) {   // first channel link inside o (the tile's "Go to channel" menu entry)
    var found = "";
    (function walk(x) {
      if (found || !x || typeof x !== "object") return;
      if (x.browseEndpoint && /^UC/.test(x.browseEndpoint.browseId || "")) { found = x.browseEndpoint.browseId; return; }
      for (var k in x) walk(x[k]);
    })(o);
    return found;
  }

  // One tile: a video, a Short or a playlist. Ads (no content type, an advertiser's command) and channels are skipped.
  function tile(t) {
    var sel = t.onSelectCommand || {}, we = sel.watchEndpoint, reel = sel.reelWatchEndpoint, be = sel.browseEndpoint;
    var type = t.contentType === "TILE_CONTENT_TYPE_SHORTS" || reel ? 1 : t.contentType === "TILE_CONTENT_TYPE_PLAYLIST" ? 2 : t.contentType === "TILE_CONTENT_TYPE_VIDEO" ? 0 : -1;
    if (type < 0 || !(we || reel || be)) return null;
    var h = t.header && t.header.tileHeaderRenderer || {}, md = t.metadata && t.metadata.tileMetadataRenderer || {};
    var thumbs = (h.thumbnail && h.thumbnail.thumbnails) || [], best = null, k;
    for (k = 0; k < thumbs.length; k++) if (!best || thumbs[k].width > best.width) best = thumbs[k];
    var live = 0, duration = "", o;
    for (k = 0; h.thumbnailOverlays && k < h.thumbnailOverlays.length; k++) {
      o = h.thumbnailOverlays[k].thumbnailOverlayTimeStatusRenderer;
      if (!o) continue;
      if (o.style === "LIVE") live = 1; else if (o.style === "UPCOMING") live = 2; else duration = text(o.text);
    }
    // The line under the title: channel, views, age (blank items separate them; the labels are spelled out).
    var channel = "", views = "", published = "", items = [], i, j, it;
    for (i = 0; md.lines && i < md.lines.length; i++) {
      var ln = md.lines[i].lineRenderer;
      for (j = 0; ln && ln.items && j < ln.items.length; j++) { it = ln.items[j].lineItemRenderer; if (it && it.text && text(it.text).trim()) items.push(it.text); }
    }
    for (i = 0; i < items.length; i++) {
      var s = text(items[i]), l = label(items[i]);
      if (/views?$/.test(l)) views = s + " views";
      else if (/watching/.test(l + s)) views = l || s;
      else if (/ago$|^Streamed|^Premiere|^Scheduled/.test(l || s)) published = l || s;
      else if (!channel) channel = s;
    }
    var id = type === 1 ? (reel ? reel.videoId : we && we.videoId) : type === 2 ? "" : we && we.videoId;
    var playlistId = type === 2 ? (we && we.playlistId) || (be && String(be.browseId || "").replace(/^VL/, "")) : "";
    if (type !== 2 && !id) return null;
    return B.line({ id: id || t.contentId, title: text(md.title), channel: channel, channelId: channelOf(t), lengthSeconds: live ? 0 : seconds(duration),
      duration: type === 2 || live ? "" : duration, views: views, published: published, thumbnail: best ? best.url : "", live: live,
      type: type, playlistId: playlistId });
  }

  // Shelves in page order. Shelves without a title (the subscriptions feed comes in several) are one plain grid.
  function collect(root, lines) {
    var more = "", seen = {};
    function shelf(sr) {
      var hr = sr.headerRenderer || {}, sh = hr.shelfHeaderRenderer || {}, al = sh.avatarLockup && sh.avatarLockup.avatarLockupRenderer;
      var title = text(al && al.title) || text(sh.title) || text(hr.title);   // "Recommended", "Recently uploaded", ...
      if (!title) { walk(sr.content); return; }
      var at = lines.length, shorts = 0, n = 0, k;
      lines.push("");
      walk(sr.content);
      for (k = at + 1; k < lines.length; k++) { n++; if (lines[k].split("\t")[13] === "1") shorts++; }
      lines[at] = ["s", B.clean(title || ""), shorts && shorts === n ? "shorts" : "shelf"].join("\t");
    }
    function walk(o) {
      if (!o || typeof o !== "object") return;
      if (Array.isArray(o)) { for (var a = 0; a < o.length; a++) walk(o[a]); return; }
      if (o.shelfRenderer) { shelf(o.shelfRenderer); return; }
      if (o.tileRenderer) { var line = tile(o.tileRenderer), key = line && line.split("\t").slice(1, 2) + ":" + line.split("\t")[14]; if (line && !seen[key]) { seen[key] = 1; lines.push(line); } return; }
      if (o.nextContinuationData && o.nextContinuationData.continuation && !more) more = o.nextContinuationData.continuation;
      for (var key2 in o) if (key2 !== "onLongPressCommand" && key2 !== "menu") walk(o[key2]);
    }
    walk(root);
    if (more) lines.push("c\ttv:" + more);
  }

  g.bt_tv = function (kind, arg, savedJson) {
    var saved = null, lines = [];
    try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    var S = B.session(saved);
    if (kind === "subscriptions") collect(call(S, "browse", { browseId: "FEsubscriptions" }).contents, lines);
    else if (kind === "home") collect(call(S, "browse", { browseId: "default" }).contents, lines);
    else if (kind === "more") collect(call(S, "browse", { continuation: String(arg) }).continuationContents, lines);
    else throw new Error("unknown TV page " + kind);
    return lines.join("\n");
  };
})(globalThis);
