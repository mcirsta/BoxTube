// BoxTube core: what youtube.com shows, from the web client (WEB), logged out. Runs after session.js and shares its
// session (visitor data and cookies: one visitor, like one browser) and helpers (__bt). Playback stays on the TV path.
//   bt_web(kind, arg, savedJson) -> lines; then bt_state() is saved
//     kind "search" (arg = query), "home", "watch" (arg = video id), "channel" (arg = channel id [\t tab params]), "more" (arg = a "c" token from an earlier answer)
//   Lines:  i ...            a video (__bt.line format, in page order)
//           c <token>        the next page exists; pass to "more"
//           h <title> <token> <selected>  a topic chip (home); token "" = the home page itself, else pass to "more"
//           s <title> <kind>  a shelf (channel home tab): the videos after it belong to it; kind "shelf" or "featured"
//           t <title> <params> <selected>  a channel tab
//           m <title> <sub>  the page's message instead of videos (the logged-out home page: "Try searching ...")
//           w <key> <value>  watch page: title, views, date, relative_date, likes, channel, channel_id, avatar,
//                            subscribers, verified, description (newlines as \n)
(function (g) {
  var B = g.__bt, VERSION_FALLBACK = "2.20261210.01.00", WEEK = 7 * 24 * 3600 * 1000;

  function text(t) {
    if (!t) return "";
    if (typeof t === "string") return t;
    if (t.simpleText != null) return t.simpleText;
    if (t.content != null) return t.content;
    var s = "", k;
    for (k = 0; t.runs && k < t.runs.length; k++) s += t.runs[k].text;
    return s;
  }
  function seconds(s) { var p = String(s).split(":"), n = 0, k; if (!/^\d+(:\d+)+$/.test(s)) return 0; for (k = 0; k < p.length; k++) n = n * 60 + +p[k]; return n; }
  // Widest picture up to maxWidth: sharp on a high-density screen at the size youtube.com shows it.
  function pick(list, maxWidth, sixteenNine) {
    var best = null, k, t;
    for (k = 0; list && k < list.length; k++) {
      t = list[k];
      if (!t.width || t.width > maxWidth || (sixteenNine && t.height && Math.abs(t.width / t.height - 16 / 9) > 0.1)) continue;
      if (!best || t.width > best.width) best = t;
    }
    return best ? best.url : list && list.length ? list[list.length - 1].url : "";
  }
  function browseId(o) {   // first channel link inside o
    var found = "";
    (function walk(x) {
      if (found || !x || typeof x !== "object") return;
      if (x.browseEndpoint && x.browseEndpoint.browseId) { found = x.browseEndpoint.browseId; return; }
      for (var k in x) walk(x[k]);
    })(o);
    return found;
  }
  function absolute(u) { return u && u.indexOf("//") === 0 ? "https:" + u : u || ""; }

  // ---- session: web client version from the page (the boot of a resolve records it too), visitor kept as saved
  function webSession(saved) {
    var S = B.session(saved);
    if (S.web && S.web.version && S.visitorData && Date.now() - S.web.at < WEEK) return S;
    var r = B.http("GET", "https://www.youtube.com/?hl=en", { "user-agent": B.UA_WEB, "accept-language": "en-US,en;q=0.9", cookie: B.cookieHeader(S.jar) });
    if (r.status === 200) {
      for (var i = 0; i < r.cookies.length; i++) { var m = /^([^=]+)=([^;]*)/.exec(r.cookies[i]); if (m) S.jar[m[1]] = m[2]; }
      var v = /"INNERTUBE_CLIENT_VERSION":"([^"]+)"/.exec(r.body), vd = /"VISITOR_DATA":"([^"]+)"/.exec(r.body);
      if (v) S.web = { version: v[1], at: Date.now() };
      if (!S.visitorData && vd) { try { S.visitorData = JSON.parse('"' + vd[1] + '"'); } catch (e) { S.visitorData = vd[1]; } }
    }
    if (!S.web) S.web = { version: VERSION_FALLBACK, at: 0 };
    return S;
  }
  function call(S, ep, body) {
    var client = { clientName: "WEB", clientVersion: S.web.version, hl: "en", userAgent: B.UA_WEB };
    if (S.visitorData) client.visitorData = S.visitorData;
    body.context = { client: client };
    var r = B.http("POST", "https://www.youtube.com/youtubei/v1/" + ep + "?prettyPrint=false", {
      "content-type": "application/json", "user-agent": B.UA_WEB, origin: "https://www.youtube.com", "x-youtube-client-name": "1",
      "x-youtube-client-version": S.web.version, "x-goog-visitor-id": S.visitorData, cookie: B.cookieHeader(S.jar) }, JSON.stringify(body));
    if (r.status !== 200) throw new Error(ep + " request HTTP " + r.status);
    for (var i = 0; i < r.cookies.length; i++) { var m = /^([^=]+)=([^;]*)/.exec(r.cookies[i]); if (m) S.jar[m[1]] = m[2]; }
    var j = JSON.parse(r.body);
    if (!S.visitorData && j.responseContext && j.responseContext.visitorData) S.visitorData = j.responseContext.visitorData;
    return j;
  }

  // ---- videos in page order. Ads, Shorts shelves and playlists are left out for now.
  var SKIP = { adSlotRenderer: 1, searchPyvRenderer: 1, promotedSparklesWebRenderer: 1, gridShelfViewModel: 1, reelShelfRenderer: 1,
    chipCloudRenderer: 1, menu: 1, playerOverlays: 1, engagementPanels: 1, topbar: 1 };
  // shelves: a channel's home tab groups its videos in titled shelves ("s" lines; the same video may be in several).
  function collect(root, ep, lines, shelves) {
    var seen = {}, more = "";
    function add(o) { if (!o.id || seen[o.id]) return; seen[o.id] = 1; lines.push(B.line(o)); }
    function videoRenderer(v) {   // search, home, older watch pages
      var live = 0, k, b, o;
      for (k = 0; v.badges && k < v.badges.length; k++) { b = v.badges[k].metadataBadgeRenderer; if (b && /LIVE/.test(b.style || "")) live = 1; }
      for (k = 0; v.thumbnailOverlays && k < v.thumbnailOverlays.length; k++) {
        o = v.thumbnailOverlays[k].thumbnailOverlayTimeStatusRenderer;
        if (o && o.style === "LIVE") live = 1; else if (o && o.style === "UPCOMING") live = 2;
      }
      if (v.upcomingEventData) live = 2;
      var owner = v.ownerText || v.longBylineText || v.shortBylineText, duration = live ? "" : text(v.lengthText);
      var av = v.channelThumbnailSupportedRenderers && v.channelThumbnailSupportedRenderers.channelThumbnailWithLinkRenderer;
      var snip = v.detailedMetadataSnippets && v.detailedMetadataSnippets[0] ? text(v.detailedMetadataSnippets[0].snippetText) : text(v.descriptionSnippet);
      add({ id: v.videoId, title: text(v.title), channel: text(owner), channelId: browseId(owner), avatar: av ? pick(av.thumbnail.thumbnails, 68) : "",
        lengthSeconds: seconds(duration), duration: duration, views: text(v.shortViewCountText) || text(v.viewCountText), published: text(v.publishedTimeText),
        thumbnail: pick(v.thumbnail && v.thumbnail.thumbnails, 720, true), live: live, snippet: snip });
    }
    function lockup(l) {   // the newer layout: related videos on the watch page
      if (l.contentType !== "LOCKUP_CONTENT_TYPE_VIDEO") return;
      var md = (l.metadata && l.metadata.lockupMetadataViewModel) || {}, rows = (md.metadata && md.metadata.contentMetadataViewModel && md.metadata.contentMetadataViewModel.metadataRows) || [];
      var tv = l.contentImage && l.contentImage.thumbnailViewModel, live = 0, duration = "", k, m, b;
      for (k = 0; tv && tv.overlays && k < tv.overlays.length; k++) {
        var bo = tv.overlays[k].thumbnailBottomOverlayViewModel || tv.overlays[k].thumbnailOverlayBadgeViewModel;
        for (m = 0; bo && bo.badges && m < bo.badges.length; m++) {
          b = bo.badges[m].thumbnailBadgeViewModel;
          if (!b) continue;
          if (/LIVE/.test(b.badgeStyle || "")) live = 1; else if (/UPCOMING/.test(b.badgeStyle || "")) live = 2; else if (!duration) duration = b.text || "";
        }
      }
      function row(i) { var r = rows[i], out = [], n; for (n = 0; r && r.metadataParts && n < r.metadataParts.length; n++) out.push(text(r.metadataParts[n].text)); return out; }
      var one = rows.length < 2, r1 = one ? row(0) : row(1), avatar = md.image && md.image.decoratedAvatarViewModel && md.image.decoratedAvatarViewModel.avatar;
      add({ id: l.contentId, title: text(md.title), channel: one ? "" : row(0).join(" "), channelId: browseId(md.image), avatar: avatar && avatar.avatarViewModel ? pick(avatar.avatarViewModel.image.sources, 68) : "",
        lengthSeconds: seconds(duration), duration: live ? "" : duration, views: r1[0] || "", published: r1.slice(1).join(" · "),
        thumbnail: tv && tv.image ? pick(tv.image.sources, 720, true) : "", live: live, snippet: "" });
    }
    (function walk(o) {
      if (!o || typeof o !== "object") return;
      if (Array.isArray(o)) { for (var a = 0; a < o.length; a++) walk(o[a]); return; }
      for (var key in o) {
        if (SKIP[key]) continue;
        var v = o[key];
        if (key === "videoRenderer" || key === "compactVideoRenderer" || key === "gridVideoRenderer") videoRenderer(v);
        else if (key === "lockupViewModel") lockup(v);
        else if (shelves && key === "shelfRenderer") { lines.push(["s", B.clean(text(v.title)), "shelf"].join("\t")); seen = {}; walk(v.content); }
        else if (shelves && key === "channelVideoPlayerRenderer") {   // the featured video at the top of a channel
          lines.push("s\t\tfeatured"); seen = {};
          add({ id: v.videoId, title: text(v.title), views: text(v.viewCountText), published: text(v.publishedTimeText),
            thumbnail: v.videoId ? "https://i.ytimg.com/vi/" + v.videoId + "/hq720.jpg" : "", snippet: text(v.description) });
        }
        else if (key === "chipViewModel") {   // sort order of a channel's videos: "Latest", "Popular", "Oldest"
          var tc = v.tapCommand && v.tapCommand.innertubeCommand && v.tapCommand.innertubeCommand.continuationCommand;
          lines.push(["h", B.clean(text(v.text)), tc && tc.token ? ep + ":" + tc.token : "", v.selected ? 1 : 0].join("\t"));
        }
        else if (key === "continuationItemRenderer") {
          var c = v.continuationEndpoint || (v.button && v.button.buttonRenderer && v.button.buttonRenderer.command);
          if (!more && c && c.continuationCommand && c.continuationCommand.token) more = c.continuationCommand.token;
        }
        else if (key === "feedFilterChipBarRenderer") {   // home topics: "All" (the home page itself), "Music", ...
          for (var n = 0; v.contents && n < v.contents.length; n++) {
            var ch = v.contents[n].chipCloudChipRenderer, cc = ch && ch.navigationEndpoint && ch.navigationEndpoint.continuationCommand;
            if (ch) lines.push(["h", B.clean(text(ch.text)), cc && cc.token ? ep + ":" + cc.token : "", ch.isSelected ? 1 : 0].join("\t"));
          }
        }
        else if (key === "feedNudgeRenderer") lines.push(["m", B.clean(text(v.title)), B.clean(text(v.subtitle))].join("\t"));
        else walk(v);
      }
    })(root);
    if (more) lines.push("c\t" + ep + ":" + more);
  }

  function watch(S, vid, lines) {
    if (!/^[\w-]{11}$/.test(vid)) throw new Error("not a video id: " + vid);
    var j = call(S, "next", { videoId: vid, contentCheckOk: true, racyCheckOk: true });
    var res = j.contents && j.contents.twoColumnWatchNextResults;
    if (!res) throw new Error("no watch page in the answer");
    var parts = (res.results && res.results.results && res.results.results.contents) || [], p = {}, s = {}, k;
    for (k = 0; k < parts.length; k++) {
      if (parts[k].videoPrimaryInfoRenderer) p = parts[k].videoPrimaryInfoRenderer;
      if (parts[k].videoSecondaryInfoRenderer) s = parts[k].videoSecondaryInfoRenderer;
    }
    function w(key, value) { lines.push(["w", key, B.clean(String(value == null ? "" : value))].join("\t")); }
    var vc = p.viewCount && p.viewCount.videoViewCountRenderer, owner = (s.owner && s.owner.videoOwnerRenderer) || {}, likes = "";
    (function find(x) {   // the like button's label ("382K")
      if (likes || !x || typeof x !== "object") return;
      if (x.likeButtonViewModel && x.likeButtonViewModel.likeButtonViewModel) {
        var t = JSON.stringify(x.likeButtonViewModel), m = /"iconName":"LIKE","title":"([^"]*)"/.exec(t);
        if (m) { likes = m[1]; return; }
      }
      for (var q in x) find(x[q]);
    })(p.videoActions);
    var verified = false;
    for (k = 0; owner.badges && k < owner.badges.length; k++) if (/VERIFIED/.test((owner.badges[k].metadataBadgeRenderer || {}).style || "")) verified = true;
    w("title", text(p.title));
    w("views", vc ? text(vc.viewCount) : "");
    w("short_views", vc ? text(vc.shortViewCount) : "");
    w("date", text(p.dateText));
    w("relative_date", text(p.relativeDateText));
    w("likes", likes);
    w("channel", text(owner.title));
    w("channel_id", browseId(owner.navigationEndpoint || owner.title));
    w("avatar", absolute(pick(owner.thumbnail && owner.thumbnail.thumbnails, 176)));
    w("subscribers", text(owner.subscriberCountText));
    w("verified", verified ? 1 : 0);
    w("description", text(s.attributedDescription || s.description).replace(/\\/g, "\\\\").replace(/\n/g, "\\n"));
    collect(res.secondaryResults, "next", lines);
  }

  // A channel: header ("w" lines), its tabs ("t <title> <params> <selected>": the ones shown here: home, videos, live)
  // and the chosen tab's videos. arg: "UC...", or "UC...\t<params>" for another tab.
  function channel(S, arg, lines) {
    var p = String(arg).split("\t"), id = p[0];
    if (!/^UC[\w-]{22}$/.test(id)) throw new Error("not a channel id: " + id);
    var body = { browseId: id };
    if (p[1]) body.params = p[1];
    var j = call(S, "browse", body);
    function w(key, value) { lines.push(["w", key, B.clean(String(value == null ? "" : value))].join("\t")); }
    var h = (j.header && j.header.pageHeaderRenderer && j.header.pageHeaderRenderer.content && j.header.pageHeaderRenderer.content.pageHeaderViewModel) || {};
    var rows = (h.metadata && h.metadata.contentMetadataViewModel && h.metadata.contentMetadataViewModel.metadataRows) || [], parts = [], k, n;
    for (k = 0; k < rows.length; k++) for (n = 0; rows[k].metadataParts && n < rows[k].metadataParts.length; n++) parts.push(text(rows[k].metadataParts[n].text));
    var title = h.title && h.title.dynamicTextViewModel ? text(h.title.dynamicTextViewModel.text) : (j.metadata && j.metadata.channelMetadataRenderer ? j.metadata.channelMetadataRenderer.title : "");
    var av = h.image && h.image.decoratedAvatarViewModel && h.image.decoratedAvatarViewModel.avatar && h.image.decoratedAvatarViewModel.avatar.avatarViewModel;
    var banner = h.banner && h.banner.imageBannerViewModel && h.banner.imageBannerViewModel.image;
    var desc = h.description && h.description.descriptionPreviewViewModel ? text(h.description.descriptionPreviewViewModel.description) : "";
    w("channel_id", id);
    w("title", title);
    w("handle", parts.filter(function (x) { return x.charAt(0) === "@"; })[0] || "");
    w("subscribers", parts.filter(function (x) { return /subscriber/.test(x); })[0] || "");
    w("video_count", parts.filter(function (x) { return /\bvideos?\b/.test(x); })[0] || "");
    w("verified", /CHECK_CIRCLE|Verified/.test(JSON.stringify(h.title || {})) ? 1 : 0);
    w("avatar", av ? absolute(pick(av.image.sources, 176)) : "");
    w("banner", banner ? absolute(pick(banner.sources, 2560)) : "");
    w("description", desc.replace(/\\/g, "\\\\").replace(/\n/g, "\\n"));
    var tabs = (j.contents && j.contents.twoColumnBrowseResultsRenderer && j.contents.twoColumnBrowseResultsRenderer.tabs) || [], content = null;
    for (k = 0; k < tabs.length; k++) {
      var t = tabs[k].tabRenderer, be = t && t.endpoint && t.endpoint.browseEndpoint;
      if (!t || !be || !be.params) continue;
      var raw = decodeURIComponent(be.params), what = "";
      try { what = /featured|videos|streams/.exec(atobSafe(raw)) || ""; } catch (e) {}
      if (t.selected) content = t.content;
      if (what) lines.push(["t", B.clean(t.title), raw, t.selected ? 1 : 0].join("\t"));
    }
    if (content) collect(content, "browse", lines, true);
  }
  function atobSafe(b) {   // base64url / base64 to a byte string (the tab's params name it: "featured", "videos", ...)
    var A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/", out = "", bits = 0, val = 0, i, c;
    b = b.replace(/-/g, "+").replace(/_/g, "/").replace(/=+$/, "");
    for (i = 0; i < b.length; i++) {
      c = A.indexOf(b.charAt(i)); if (c < 0) continue;
      val = (val << 6) | c; bits += 6;
      if (bits >= 8) { bits -= 8; out += String.fromCharCode((val >> bits) & 255); }
    }
    return out;
  }

  g.bt_web = function (kind, arg, savedJson) {
    var saved = null, lines = [];
    try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    var S = webSession(saved);
    if (kind === "search") collect(call(S, "search", { query: String(arg) }).contents, "search", lines);
    else if (kind === "home") collect(call(S, "browse", { browseId: "FEwhat_to_watch" }).contents, "browse", lines);
    else if (kind === "watch") watch(S, String(arg), lines);
    else if (kind === "channel") channel(S, arg, lines);
    else if (kind === "more") {
      var a = String(arg), i = a.indexOf(":");
      if (i < 0) throw new Error("bad page token");
      var ep = a.slice(0, i), j = call(S, ep, { continuation: a.slice(i + 1) });
      collect(j.onResponseReceivedCommands || j.onResponseReceivedEndpoints || j.onResponseReceivedActions || j.continuationContents, ep, lines);
    }
    else throw new Error("unknown page " + kind);
    return lines.join("\n");
  };
})(globalThis);
