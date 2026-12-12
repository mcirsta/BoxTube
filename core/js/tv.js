// BoxTube core: pages of the full TV client (TVHTML5), in the same line format as web.js (i items, s shelves,
// c next page). This client is the only one YouTube's API accepts a signed-in account from (account.js), so the
// account's own lists come from here: its subscriptions feed and its home page.
//   bt_tv(kind, arg, savedJson) -> lines; kind "subscriptions", "home", "history", "playlists" (Watch later, Liked
//                                  videos and the account's own), "playlist" (arg = its id) or "more" (arg = the token
//                                  after "tv:")
//   bt_tv_state(videoId, savedJson) -> "like\tsubscribed\tchannelId"; like 1 liked, -1 disliked, 0 neither
//   bt_tv_saves(videoId, savedJson) -> "id\ttitle\tcontains\tprivacy" lines: where the video can be saved
//   bt_tv_act(action, id, extra, savedJson) -> "" when done (playlist_create: the new playlist's id); see below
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
  // In a playlist's own list the tiles carry no content type; there every tile that plays a video is one.
  function tile(t, inList) {
    var sel = t.onSelectCommand || {}, we = sel.watchEndpoint, reel = sel.reelWatchEndpoint, be = sel.browseEndpoint;
    var type = t.contentType === "TILE_CONTENT_TYPE_SHORTS" || reel ? 1 : t.contentType === "TILE_CONTENT_TYPE_PLAYLIST" ? 2 : t.contentType === "TILE_CONTENT_TYPE_VIDEO" || (inList && !t.contentType && we && we.videoId) ? 0 : -1;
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
  function collect(root, lines, inList) {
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
      if (o.tileRenderer) { var line = tile(o.tileRenderer, inList), key = line && line.split("\t").slice(1, 2) + ":" + line.split("\t")[14]; if (line && !seen[key]) { seen[key] = 1; lines.push(line); } return; }
      if (o.nextContinuationData && o.nextContinuationData.continuation && !more) more = o.nextContinuationData.continuation;
      for (var key2 in o) if (key2 !== "onLongPressCommand" && key2 !== "menu") walk(o[key2]);
    }
    walk(root);
    if (more) lines.push("c\ttv:" + (inList ? "l:" : "") + more);   // l: the next page of a playlist's own list
  }

  // The TV app's sections (its side menu for a signed-in account), personal inside: "Artist mixes for you", ...
  var TOPICS = [["Music", "FEtopics_music"], ["Gaming", "FEtopics_gaming"], ["News", "FEtopics_news"], ["Sports", "FEtopics_sports"],
                ["Live", "FEtopics_live"], ["Podcasts", "FEtopics_podcasts"]];

  g.bt_tv = function (kind, arg, savedJson) {
    var saved = null, lines = [];
    try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    var S = B.session(saved);
    if (kind === "subscriptions") collect(call(S, "browse", { browseId: "FEsubscriptions" }).contents, lines);
    else if (kind === "home") {   // the account's home, with the TV app's own sections as chips (its side menu)
      collect(call(S, "browse", { browseId: "default" }).contents, lines);
      lines.unshift("h\tHome\t\t1");
      for (var t = 0; t < TOPICS.length; t++) lines.splice(t + 1, 0, ["h", TOPICS[t][0], "tv:topic:" + TOPICS[t][1], 0].join("\t"));
    }
    else if (kind === "more" && /^topic:FEtopics_\w+$/.test(String(arg))) collect(call(S, "browse", { browseId: String(arg).slice(6) }).contents, lines);
    else if (kind === "history") collect(call(S, "browse", { browseId: "FEhistory" }).contents, lines);
    else if (kind === "playlists") collect(call(S, "browse", { browseId: "FEplaylist_aggregation" }).contents, lines);
    else if (kind === "playlist") {
      if (!/^[\w-]+$/.test(String(arg))) throw new Error("not a playlist id: " + arg);
      var pl = call(S, "browse", { browseId: "VL" + arg }).contents, empty = "";
      collect(pl, lines, true);
      if (!lines.length || lines[0].charAt(0) === "c") (function w(o) {   // "No videos in this playlist yet"
        if (empty || !o || typeof o !== "object") return;
        if (o.genericPromoRenderer) { empty = text(o.genericPromoRenderer.bodyText) || text(o.genericPromoRenderer.title); return; }
        for (var k in o) w(o[k]);
      })(pl);
      if (empty) lines.unshift("m\t" + B.clean(empty) + "\t");
    }
    else if (kind === "more") { var list = /^l:/.test(String(arg)); collect(call(S, "browse", { continuation: String(arg).replace(/^l:/, "") }).continuationContents, lines, list); }
    else throw new Error("unknown TV page " + kind);
    return lines.join("\n");
  };

  // The account's like and subscription for one video (its watch page as the TV client shows it).
  g.bt_tv_state = function (videoId, savedJson) {
    if (!/^[\w-]{11}$/.test(String(videoId))) throw new Error("not a video id: " + videoId);
    var saved = null; try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    var j = call(B.session(saved), "next", { videoId: String(videoId) }), like = null, sub = null, ch = "";
    (function w(o) {
      if (!o || typeof o !== "object") return;
      if (like === null && o.likeButtonRenderer && o.likeButtonRenderer.likeStatus) like = o.likeButtonRenderer.likeStatus;
      if (sub === null && o.subscribeButtonRenderer && "subscribed" in o.subscribeButtonRenderer) { sub = !!o.subscribeButtonRenderer.subscribed; ch = o.subscribeButtonRenderer.channelId || ""; }
      for (var k in o) w(o[k]);
    })(j);
    return [like === "LIKE" ? 1 : like === "DISLIKE" ? -1 : 0, sub ? 1 : 0, B.clean(ch)].join("\t");
  };

  // The playlists a video can be saved to (Watch later and the account's own), each with whether it holds the video:
  // lines "id\ttitle\tcontains (1/0)\tprivacy".
  g.bt_tv_saves = function (videoId, savedJson) {
    if (!/^[\w-]{11}$/.test(String(videoId))) throw new Error("not a video id: " + videoId);
    var saved = null; try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    var j = call(B.session(saved), "playlist/get_add_to_playlist", { videoIds: [String(videoId)], excludeWatchLater: false }), out = [];
    (function w(o) {
      if (!o || typeof o !== "object") return;
      if (o.playlistAddToOptionRenderer) {
        var p = o.playlistAddToOptionRenderer;
        out.push([B.clean(p.playlistId), B.clean(text(p.title)), p.containsSelectedVideos === "ALL" ? 1 : 0, B.clean(p.privacy || "")].join("\t"));
        return;
      }
      for (var k in o) w(o[k]);
    })(j);
    return out.join("\n");
  };

  // The entry of a video in a playlist: the edit that removes it (by the entry's own id, setVideoId, as the TV app's
  // menu on the tile has it; removing by video id is refused, 403). Looks at the playlist's first page.
  function removal(S, playlistId, videoId) {
    var edit = null;
    (function w(o) {
      if (edit || !o || typeof o !== "object") return;
      if (o.tileRenderer) {
        var t = o.tileRenderer, we = t.onSelectCommand && t.onSelectCommand.watchEndpoint;
        if (we && we.videoId === videoId) (function f(x) {
          if (edit || !x || typeof x !== "object") return;
          var e = x.playlistEditEndpoint;
          if (e && e.playlistId === playlistId && e.actions && e.actions[0] && /REMOVE/.test(e.actions[0].action)) { edit = e; return; }
          for (var k in x) f(x[k]);
        })(t);
        return;
      }
      for (var k in o) w(o[k]);
    })(call(S, "browse", { browseId: "VL" + playlistId }).contents);
    if (!edit) throw new Error("not in that playlist");
    return { playlistId: playlistId, actions: edit.actions, params: edit.params };
  }

  // Actions on the account. id: a video (like, dislike, removelike, watchlater_*, playlist_add, playlist_remove with
  // extra = the playlist), a channel (subscribe, unsubscribe), or a title (playlist_create, extra = a video to put in
  // it, or ""; returns the new playlist's id; private), or a playlist of the account's own (playlist_delete).
  g.bt_tv_act = function (action, id, extra, savedJson) {
    var saved = null; try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    var S = B.session(saved), video = /^[\w-]{11}$/.test(String(id)), channel = /^UC[\w-]{22}$/.test(String(id)), list = /^[\w-]+$/.test(String(extra || ""));
    if (action === "watchlater_add") { action = "playlist_add"; extra = "WL"; list = true; }
    if (action === "watchlater_remove") { action = "playlist_remove"; extra = "WL"; list = true; }
    var A = {
      like: ["like/like", video, function () { return { target: { videoId: id } }; }],
      dislike: ["like/dislike", video, function () { return { target: { videoId: id } }; }],
      removelike: ["like/removelike", video, function () { return { target: { videoId: id } }; }],
      subscribe: ["subscription/subscribe", channel, function () { return { channelIds: [id] }; }],
      unsubscribe: ["subscription/unsubscribe", channel, function () { return { channelIds: [id] }; }],
      playlist_add: ["browse/edit_playlist", video && list, function () { return { playlistId: extra, actions: [{ action: "ACTION_ADD_VIDEO", addedVideoId: id }] }; }],
      playlist_remove: ["browse/edit_playlist", video && list, function () { return removal(S, extra, id); }],
      playlist_delete: ["playlist/delete", /^PL[\w-]+$/.test(String(id)), function () { return { playlistId: id }; }],   // the account's own (PL...)
      playlist_create: ["playlist/create", String(id).trim().length > 0 && (!extra || /^[\w-]{11}$/.test(String(extra))), function () {
        var o = { title: String(id).trim().slice(0, 150), privacyStatus: "PRIVATE" };
        if (extra) o.videoIds = [String(extra)];
        return o;
      }]
    }[action];
    if (!A) throw new Error("unknown action " + action);
    if (!A[1]) throw new Error("not valid for " + action + ": " + id + (extra ? " / " + extra : ""));
    var j;
    try { j = call(S, A[0], A[2]()); }
    catch (e) {   // an account without a YouTube channel cannot create playlists (2026-12-12: FAILED_PRECONDITION)
      if (action === "playlist_create" && /FAILED_PRECONDITION/.test(String(e.message))) throw new Error("YouTube creates playlists only for accounts that have a channel; one can be made on youtube.com");
      throw e;
    }
    if (j.status && j.status !== "STATUS_SUCCEEDED") throw new Error(action + ": " + j.status);
    return action === "playlist_create" ? B.clean(j.playlistId || "") : "";
  };
})(globalThis);
