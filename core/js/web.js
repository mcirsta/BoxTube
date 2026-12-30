// BoxTube core: what youtube.com shows, from the web client (WEB), logged out. Runs after session.js and shares its
// session (visitor data and cookies: one visitor, like one browser) and helpers (__bt). Playback stays on the TV path.
//   bt_web(kind, arg, savedJson) -> lines; then bt_state() is saved
//     kind "search" (arg = query), "home", "watch" (arg = video id), "channel" (arg = channel id [\t tab params]), "more" (arg = a "c" token from an earlier answer)
//     kind "playlist" (arg = playlist id), "watch" with arg "<video id>\t<playlist id>[\t<index>]" (a video in a playlist)
//   Lines:  i ...            a video, Short or playlist (__bt.line format, in page order)
//           q ...            watch page in a playlist: an entry of the playlist panel (same format)
//           k <id> <author> <channel id> <avatar> <published> <likes> <replies> <replies token> <flags> <level> <text>
//                            a comment; flags: 1 by the creator, 2 verified author, 4 hearted by the creator, 8 pinned;
//                            level 1 = a reply; text with \n escapes
//           c <token>        the next page exists; pass to "more"
//           h <title> <token> <selected>  a chip: home topics, a channel's sort order, comment order (Top, Newest);
//                            token "" = the home page itself, else pass to "more"
//           s <title> <kind>  a shelf: the items after it belong to it; kind "shelf", "featured" (a channel's video),
//                            "shorts", or "list" (back to the page's own run of results, title "")
//           t <title> <params> <selected>  a channel tab
//           m <title> <sub>  the page's message instead of videos (the logged-out home page: "Try searching ...")
//           w <key> <value>  page fields (newlines as \n). Watch page: title, views, date, relative_date, likes, channel,
//                            channel_id, avatar, subscribers, verified, description, _comments (the comments' page
//                            token), in a playlist playlist_id, playlist_title, playlist_owner, playlist_count,
//                            playlist_index. Playlist page: title, owner, owner_id, avatar, video_count, views,
//                            updated, description, thumbnail. Comments: count ("12,129 Comments").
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
    var r = B.webHttp("GET", "https://www.youtube.com/?hl=en", { "user-agent": B.UA_WEB, "accept-language": "en-US,en;q=0.9", cookie: B.cookieHeader(S.jar) });
    if (r.status === 200) {
      for (var i = 0; i < r.cookies.length; i++) { var m = /^([^=]+)=([^;]*)/.exec(r.cookies[i]); if (m) S.jar[m[1]] = m[2]; }
      var v = /"INNERTUBE_CLIENT_VERSION":"([^"]+)"/.exec(r.body), vd = /"VISITOR_DATA":"([^"]+)"/.exec(r.body);
      if (v) S.web = { version: v[1], at: Date.now() };
      if (!S.visitorData && vd) { try { S.visitorData = JSON.parse('"' + vd[1] + '"'); } catch (e) { S.visitorData = vd[1]; } }
    }
    if (!S.web) S.web = { version: VERSION_FALLBACK, at: 0 };
    return S;
  }
  // The web session's cookies are renewed once a day, and whenever YouTube answers as if signed out (session.js rotateWeb).
  var DAY = 24 * 3600 * 1000;
  function renewWeb(why) {
    var e = B.rotateWeb();
    __host_log("web session renewed (" + why + ")" + (e ? ": failed, " + e : ""));
    return !e;
  }
  function call(S, ep, body, retried) {
    var W = B.webAuth();
    if (W && !retried && Date.now() - (W.rotatedAt || 0) > DAY) renewWeb("a day old");
    var client = { clientName: "WEB", clientVersion: S.web.version, hl: "en", userAgent: B.UA_WEB };
    if (S.visitorData && !B.webAuth()) client.visitorData = S.visitorData;   // signed in, the account is the visitor
    body.context = { client: client };
    var r = B.webHttp("POST", "https://www.youtube.com/youtubei/v1/" + ep + "?prettyPrint=false", {
      "content-type": "application/json", "user-agent": B.UA_WEB, origin: "https://www.youtube.com", "x-youtube-client-name": "1",
      "x-youtube-client-version": S.web.version, "x-goog-visitor-id": S.visitorData, cookie: B.cookieHeader(S.jar) }, JSON.stringify(body));
    if (r.status !== 200) throw new Error(ep + " request HTTP " + r.status + B.why(r));
    for (var i = 0; i < r.cookies.length; i++) { var m = /^([^=]+)=([^;]*)/.exec(r.cookies[i]); if (m) S.jar[m[1]] = m[2]; }
    var j = JSON.parse(r.body);
    var ctx = j.responseContext && j.responseContext.mainAppWebResponseContext;
    if (W && ctx && ctx.loggedOut === true) {
      if (!retried && renewWeb("YouTube answered signed out")) return call(S, ep, body, true);
      __host_log("web session: YouTube answers signed out; sign in again in the browser");
    }
    if (!S.visitorData && j.responseContext && j.responseContext.visitorData) S.visitorData = j.responseContext.visitorData;
    // Newer parts of the page (comments) keep their data in an entity table; the layout points at it by key.
    ENT = {};
    var mu = j.frameworkUpdates && j.frameworkUpdates.entityBatchUpdate && j.frameworkUpdates.entityBatchUpdate.mutations;
    for (i = 0; mu && i < mu.length; i++) if (mu[i].entityKey && mu[i].payload) ENT[mu[i].entityKey] = mu[i].payload;
    return j;
  }
  var ENT = {};
  function esc(s) { return String(s == null ? "" : s).replace(/\t/g, " ").replace(/\r/g, "").replace(/\\/g, "\\\\").replace(/\n/g, "\\n"); }
  function token(o) {   // first continuation token inside o
    var found = "";
    (function walk(x) {
      if (found || !x || typeof x !== "object") return;
      if (x.continuationCommand && x.continuationCommand.token) { found = x.continuationCommand.token; return; }
      for (var k in x) walk(x[k]);
    })(o);
    return found;
  }
  function watchEndpoint(o) {   // first watch link inside o (a playlist entry's list and index)
    var found = null;
    (function walk(x) {
      if (found || !x || typeof x !== "object") return;
      if (x.watchEndpoint && x.watchEndpoint.videoId) { found = x.watchEndpoint; return; }
      for (var k in x) walk(x[k]);
    })(o);
    return found || {};
  }

  // ---- videos, Shorts, playlists and comments in page order. Ads are left out.
  var SKIP = { adSlotRenderer: 1, searchPyvRenderer: 1, promotedSparklesWebRenderer: 1,
    chipCloudRenderer: 1, menu: 1, playerOverlays: 1, engagementPanels: 1, topbar: 1 };
  // shelves: a channel's home tab groups its videos in titled shelves ("s" lines; the same video may be in several).
  // Shorts shelves and the home page's titled shelves are listed on every page.
  function collect(root, ep, lines, shelves) {
    var seen = {}, more = "";
    function add(o) { var key = (o.type || 0) + ":" + (o.id || o.playlistId); if (!(o.id || o.playlistId) || seen[key]) return; seen[key] = 1; lines.push(B.line(o)); }
    function shelf(title, content, kind) {   // a titled run of items; kind "shorts" when they are Shorts
      var at = lines.length, k, shorts = 0;
      var outer = seen;   // a shelf may repeat what the page shows elsewhere
      lines.push(""); seen = {};
      walk(content);
      if (!shelves) seen = outer;
      for (k = at + 1; k < lines.length; k++) if (lines[k].charAt(0) === "i" && lines[k].split("\t")[13] === "1") shorts++;
      lines[at] = ["s", B.clean(title), kind || (shorts ? "shorts" : "shelf")].join("\t");
      if (!shelves) lines.push("s\t\tlist");
    }
    function short(s) {   // shortsLockupViewModel (reelItemRenderer on older pages)
      var rw = s.onTap && s.onTap.innertubeCommand && s.onTap.innertubeCommand.reelWatchEndpoint, md = s.overlayMetadata || {};
      var tv = s.thumbnailViewModel && s.thumbnailViewModel.thumbnailViewModel, row = md.secondRow && md.secondRow.metadataParts;
      add({ type: 1, id: rw ? rw.videoId : s.videoId, title: text(md.primaryText) || text(s.headline), views: row ? text(row[0].text) : text(md.secondaryText) || text(s.viewCountText),
        thumbnail: tv && tv.image ? pick(tv.image.sources, 405) : pick(s.thumbnail && s.thumbnail.thumbnails, 405) });
    }
    function comment(vm, replies) {   // commentViewModel: the text and counts are in the entity table
      var e = vm && ENT[vm.commentKey] && ENT[vm.commentKey].commentEntityPayload;
      if (!e) return;
      var p = e.properties || {}, a = e.author || {}, tb = e.toolbar || {}, st = ENT[vm.toolbarStateKey], rt = replies ? token(replies) : "";
      var hearted = st && st.engagementToolbarStateEntityPayload && st.engagementToolbarStateEntityPayload.heartState === "TOOLBAR_HEART_STATE_HEARTED";
      var flags = (a.isCreator ? 1 : 0) | (a.isVerified || a.isArtist ? 2 : 0) | (hearted ? 4 : 0) | (vm.pinnedText || p.pinnedText ? 8 : 0);
      lines.push(["k", B.clean(p.commentId), B.clean(a.displayName), B.clean(a.channelId), B.clean(a.avatarThumbnailUrl), B.clean(p.publishedTime),
        B.clean(tb.likeCountNotliked), B.clean(tb.replyCount), rt ? ep + ":" + rt : "", flags, p.replyLevel || 0, esc(p.content && p.content.content)].join("\t"));
    }
    function videoRenderer(v) {   // search, home, older watch pages
      var live = 0, members = 0, k, b, o;
      for (k = 0; v.badges && k < v.badges.length; k++) {
        b = v.badges[k].metadataBadgeRenderer;
        if (b && /LIVE/.test(b.style || "")) live = 1;
        if (b && /MEMBERS_ONLY/.test(b.style || "")) members = 1;
      }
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
        thumbnail: pick(v.thumbnail && v.thumbnail.thumbnails, 720, true), live: live, snippet: snip, members: members });
    }
    function playlistRow(v) {   // a playlist's video in the older layout (Watch later): "2.8M views • 15 years ago"
      var info = v.videoInfo && v.videoInfo.runs || [], duration = text(v.lengthText), we = watchEndpoint(v.navigationEndpoint);
      add({ id: v.videoId, title: text(v.title), channel: text(v.shortBylineText), channelId: browseId(v.shortBylineText),
        lengthSeconds: +v.lengthSeconds || seconds(duration), duration: duration, views: info[0] ? info[0].text : "", published: info[2] ? info[2].text : "",
        thumbnail: pick(v.thumbnail && v.thumbnail.thumbnails, 720, true), live: 0, snippet: "",
        playlistId: we.playlistId || "", index: we.playlistId && we.index != null ? we.index : -1 });
    }
    function lockup(l) {   // the newer layout: related videos, playlists (search, a channel's Playlists tab, a playlist's videos)
      var playlist = l.contentType === "LOCKUP_CONTENT_TYPE_PLAYLIST";
      if (l.contentType !== "LOCKUP_CONTENT_TYPE_VIDEO" && !playlist) return;
      // A Mix (RD...): endless, made for the viewer, with no page of its own. Listed as its first video, played with the
      // Mix as the watch page's playlist; the card shows "Mix" where a video has its length.
      var mix = playlist && /^RD/.test(l.contentId || "");
      if (mix) playlist = false;
      var md = (l.metadata && l.metadata.lockupMetadataViewModel) || {}, allRows = (md.metadata && md.metadata.contentMetadataViewModel && md.metadata.contentMetadataViewModel.metadataRows) || [];
      // A row of badges alone is not a text row: it marks the video. A members-only video has "Members only"
      // (BADGE_MEMBERS_ONLY), or where YouTube offers a free trial of the membership "Try for RON 0" (BADGE_COMMERCE).
      var rows = [], members = 0;
      for (var ri = 0; ri < allRows.length; ri++) {
        for (var bi = 0; allRows[ri].badges && bi < allRows[ri].badges.length; bi++)
          if (/MEMBERS_ONLY|COMMERCE/.test(((allRows[ri].badges[bi].badgeViewModel) || {}).badgeStyle || "")) members = 1;
        if (allRows[ri].metadataParts && allRows[ri].metadataParts.length) rows.push(allRows[ri]);
      }
      var ct = l.contentImage && l.contentImage.collectionThumbnailViewModel;
      var tv = ct ? ct.primaryThumbnail && ct.primaryThumbnail.thumbnailViewModel : l.contentImage && l.contentImage.thumbnailViewModel, live = 0, duration = "", k, m, b;
      var we = watchEndpoint(l.rendererContext);
      for (k = 0; tv && tv.overlays && k < tv.overlays.length; k++) {
        var bo = tv.overlays[k].thumbnailBottomOverlayViewModel || tv.overlays[k].thumbnailOverlayBadgeViewModel;
        var bl = bo && (bo.badges || bo.thumbnailBadges);   // thumbnailOverlayBadgeViewModel names its list thumbnailBadges
        for (m = 0; bl && m < bl.length; m++) {
          b = bl[m].thumbnailBadgeViewModel;
          if (!b) continue;
          if (/LIVE/.test(b.badgeStyle || "")) live = 1; else if (/UPCOMING/.test(b.badgeStyle || "")) live = 2; else if (!duration) duration = b.text || "";
        }
      }
      function row(i) { var r = rows[i], out = [], n; for (n = 0; r && r.metadataParts && n < r.metadataParts.length; n++) out.push(text(r.metadataParts[n].text)); return out; }
      var one = rows.length < 2, r1 = one ? row(0) : row(1), avatar = md.image && md.image.decoratedAvatarViewModel && md.image.decoratedAvatarViewModel.avatar;
      if (playlist) {   // "17 videos" on the picture; the rows: owner, then "View full playlist" or "Updated ..."
        // the owner: the part of the first row that links to a channel ("Blender Guru" of "Blender Guru · Playlist"; a
        // channel's own Playlists tab has only "Playlist" there, linking to the playlist)
        var oid = "", owner = "", parts = rows[0] && rows[0].metadataParts || [];
        for (k = 0; k < parts.length && !oid; k++) { var pid = browseId(parts[k]); if (/^UC/.test(pid)) { oid = pid; owner = text(parts[k].text); } }
        add({ type: 2, playlistId: l.contentId, title: text(md.title), channel: owner, channelId: oid, views: duration,
          published: rows.length > 1 ? row(1).join(" · ") : "", thumbnail: tv && tv.image ? pick(tv.image.sources, 720, true) : "" });
        return;
      }
      if (mix && !we.videoId) return;
      if (r1.length === 1 && !/view|watching/i.test(r1[0])) r1 = ["", r1[0]];   // the date alone (members-only videos)
      add({ id: mix ? we.videoId : l.contentId, title: text(md.title), channel: one ? "" : row(0).join(" "), channelId: browseId(md.image), avatar: avatar && avatar.avatarViewModel ? pick(avatar.avatarViewModel.image.sources, 68) : "",
        lengthSeconds: seconds(duration), duration: live ? "" : duration, views: r1[0] || "", published: r1.slice(1).join(" · "),
        thumbnail: tv && tv.image ? pick(tv.image.sources, 720, true) : "", live: live, snippet: "", members: members,
        playlistId: mix ? l.contentId : we.playlistId || "", index: mix ? 0 : we.playlistId && we.index != null ? we.index : -1 });
    }
    walk(root);
    function walk(o) {
      if (!o || typeof o !== "object") return;
      if (Array.isArray(o)) { for (var a = 0; a < o.length; a++) walk(o[a]); return; }
      for (var key in o) {
        if (SKIP[key]) continue;
        var v = o[key];
        if (key === "videoRenderer" || key === "compactVideoRenderer" || key === "gridVideoRenderer") videoRenderer(v);
        else if (key === "lockupViewModel") lockup(v);
        else if (key === "playlistVideoRenderer") playlistRow(v);
        else if (key === "shortsLockupViewModel" || key === "reelItemRenderer") short(v);
        else if (key === "commentThreadRenderer") comment(v.commentViewModel && v.commentViewModel.commentViewModel, v.replies);
        else if (key === "commentViewModel" && v.commentKey) comment(v, null);   // a reply
        else if (key === "commentsHeaderRenderer") { lines.push(["w", "count", B.clean(text(v.countText))].join("\t")); walk(v.sortMenu); }
        else if (key === "sortFilterSubMenuRenderer") {   // comment order: "Top", "Newest"
          for (var si = 0; v.subMenuItems && si < v.subMenuItems.length; si++) {
            var it = v.subMenuItems[si], st = token(it.serviceEndpoint);
            lines.push(["h", B.clean(it.title), st ? ep + ":" + st : "", it.selected ? 1 : 0].join("\t"));
          }
        }
        else if (key === "gridShelfViewModel" || key === "reelShelfRenderer") {   // Shorts in search results and on a channel's home
          var hd = v.header && v.header.sectionHeaderViewModel;
          shelf(hd ? text(hd.headline) : text(v.title), v.contents || v.items, "");
        }
        else if (key === "richShelfRenderer") shelf(text(v.title), v.contents, "");   // home page: "Shorts", "Top live games", ...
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
    }
    if (more) lines.push("c\t" + ep + ":" + more);
  }

  function watch(S, arg, lines) {
    var a = String(arg).split("\t"), vid = a[0], body = { videoId: vid, contentCheckOk: true, racyCheckOk: true };
    if (!/^[\w-]{11}$/.test(vid)) throw new Error("not a video id: " + vid);
    if (a[1]) { body.playlistId = a[1]; if (a[2] !== undefined && a[2] !== "" && +a[2] >= 0) body.index = +a[2]; }
    var j = call(S, "next", body);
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
    for (k = 0; k < parts.length; k++) {   // comments come on their own page; none for live broadcasts or when turned off
      var is = parts[k].itemSectionRenderer;
      if (is && is.sectionIdentifier === "comment-item-section" && token(is)) w("_comments", "next:" + token(is));
    }
    var pl = res.playlist && res.playlist.playlist;
    if (pl) {   // the playlist panel beside the player
      w("playlist_id", pl.playlistId);
      w("playlist_title", text(pl.title) || text(pl.titleText));
      w("playlist_owner", text(pl.ownerName) || text(pl.shortBylineText));
      w("playlist_count", pl.totalVideos || (pl.contents || []).length);
      w("playlist_index", pl.currentIndex != null ? pl.currentIndex : pl.localCurrentIndex != null ? pl.localCurrentIndex : -1);
      for (k = 0; pl.contents && k < pl.contents.length; k++) {
        var e = pl.contents[k].playlistPanelVideoRenderer;
        if (!e || !e.videoId) continue;   // unavailable entries
        var ee = (e.navigationEndpoint && e.navigationEndpoint.watchEndpoint) || {};
        lines.push("q" + B.line({ id: e.videoId, title: text(e.title), channel: text(e.longBylineText || e.shortBylineText), channelId: browseId(e.longBylineText),
          duration: text(e.lengthText), lengthSeconds: seconds(text(e.lengthText)), thumbnail: pick(e.thumbnail && e.thumbnail.thumbnails, 336),
          playlistId: pl.playlistId, index: ee.index != null ? ee.index : k }).slice(1));
      }
    }
    collect(res.secondaryResults, "next", lines);
  }

  // A playlist page: header fields and its videos (each with the playlist id and its index, to play it in the playlist).
  function playlist(S, id, lines) {
    if (!/^[\w-]{2,}$/.test(id)) throw new Error("not a playlist id: " + id);   // also WL, LL, YS: Watch later, Liked videos, Saved Shorts
    var j = call(S, "browse", { browseId: "VL" + id });
    function w(key, value) { lines.push(["w", key, B.clean(String(value == null ? "" : value))].join("\t")); }
    var h = (j.header && j.header.pageHeaderRenderer && j.header.pageHeaderRenderer.content && j.header.pageHeaderRenderer.content.pageHeaderViewModel) || {};
    var rows = (h.metadata && h.metadata.contentMetadataViewModel && h.metadata.contentMetadataViewModel.metadataRows) || [], parts = [], owner = "", ownerId = "", avatar = "", k, n;
    for (k = 0; k < rows.length; k++) for (n = 0; rows[k].metadataParts && n < rows[k].metadataParts.length; n++) {
      var mp = rows[k].metadataParts[n], av = mp.avatarStack && mp.avatarStack.avatarStackViewModel;
      if (av) {   // "by Blender" with the owner's picture
        owner = text(av.text).replace(/^by /, ""); ownerId = browseId(av.text);
        var a0 = av.avatars && av.avatars[0] && av.avatars[0].avatarViewModel;
        if (a0) avatar = absolute(pick(a0.image.sources, 48));
      } else parts.push(text(mp.text));
    }
    if (!owner) for (k = 0; k < parts.length; k++) if (/^by /.test(parts[k])) owner = parts[k].slice(3);
    var desc = h.description && h.description.descriptionPreviewViewModel ? text(h.description.descriptionPreviewViewModel.description) : "";
    w("playlist_id", id);
    w("title", h.title && h.title.dynamicTextViewModel ? text(h.title.dynamicTextViewModel.text) : text(j.metadata && j.metadata.playlistMetadataRenderer && j.metadata.playlistMetadataRenderer.title));
    w("owner", owner); w("owner_id", ownerId); w("avatar", avatar);
    w("video_count", parts.filter(function (x) { return /\bvideos?\b/.test(x); })[0] || "");
    w("views", parts.filter(function (x) { return /\bviews?\b/.test(x); })[0] || "");
    w("updated", parts.filter(function (x) { return /^(Updated|Last updated)/.test(x); })[0] || "");
    w("description", desc.replace(/\\/g, "\\\\").replace(/\n/g, "\\n"));
    var hero = h.heroImage && h.heroImage.contentPreviewImageViewModel && h.heroImage.contentPreviewImageViewModel.image;
    w("thumbnail", hero ? absolute(pick(hero.sources, 720)) : "");
    collect(j.contents, "browse", lines);
  }

  // The channels the account follows, as the site's side menu lists them: "u <channel id> <name> <picture> <new 1/0>".
  function channels(S, lines) {
    var j = call(S, "guide", {}), k;
    function walk(list) {
      for (var i = 0; list && i < list.length; i++) {
        var e = list[i], g = e.guideEntryRenderer;
        if (g) {
          var id = g.navigationEndpoint && g.navigationEndpoint.browseEndpoint && g.navigationEndpoint.browseEndpoint.browseId;
          if (id && /^UC/.test(id)) lines.push(["u", id, B.clean(text(g.formattedTitle)), absolute(g.thumbnail ? pick(g.thumbnail.thumbnails, 88) : ""),
            g.presentationStyle === "GUIDE_ENTRY_PRESENTATION_STYLE_NEW_CONTENT" ? 1 : 0].join("\t"));
        }
        if (e.guideCollapsibleEntryRenderer) walk(e.guideCollapsibleEntryRenderer.expandableItems);
        if (e.guideCollapsibleSectionEntryRenderer) walk(e.guideCollapsibleSectionEntryRenderer.sectionItems);
      }
    }
    for (k = 0; j.items && k < j.items.length; k++) if (j.items[k].guideSubscriptionsSectionRenderer) walk(j.items[k].guideSubscriptionsSectionRenderer.items);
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
      try { what = /featured|videos|shorts|streams|playlists/.exec(atobSafe(raw)) || ""; } catch (e) {}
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

  // One web client request outside the lists (account.js: the web sign-in's name and picture).
  B.webCall = function (ep, body) { return call({ web: { version: VERSION_FALLBACK }, jar: {}, visitorData: "" }, ep, body); };

  // The web sign-in's like and subscription for a video, from its watch page: "like\tsubscribed" (like 1, -1 or 0).
  g.bt_web_state = function (vid, savedJson) {
    var saved = null; try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    if (!/^[\w-]{11}$/.test(String(vid))) throw new Error("not a video id: " + vid);
    var j = call(webSession(saved), "next", { videoId: String(vid), contentCheckOk: true, racyCheckOk: true }), like = 0, sub = 0;
    for (var k in ENT) {
      var e = ENT[k].likeStatusEntity;
      if (e && e.likeStatus) like = e.likeStatus === "LIKE" ? 1 : e.likeStatus === "DISLIKE" ? -1 : 0;
      var se = ENT[k].subscriptionStateEntity;
      if (se && se.subscribed !== undefined) sub = se.subscribed ? 1 : 0;
    }
    (function find(x) {   // the older form of the subscribe button
      if (!x || typeof x !== "object") return;
      if (x.subscribeButtonRenderer && x.subscribeButtonRenderer.subscribed !== undefined) { sub = x.subscribeButtonRenderer.subscribed ? 1 : 0; return; }
      for (var q in x) find(x[q]);
    })(j.contents && j.contents.twoColumnWatchNextResults && j.contents.twoColumnWatchNextResults.results);
    return like + "\t" + sub;
  };

  // Where the web player reports a viewing of this video for the signed-in account, so that it reaches the account's
  // history: "playback address\twatchtime address\tcookie header\tuser agent". Only the report addresses of the
  // answer are used; the video itself plays from the logged-out TV client.
  g.bt_web_tracking = function (vid, cpn, savedJson) {
    var saved = null; try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    if (!/^[\w-]{11}$/.test(String(vid))) throw new Error("not a video id: " + vid);
    var W = B.webAuth();
    if (!W) throw new Error("not signed in in the browser");
    var j = call(webSession(saved), "player", { videoId: String(vid), cpn: String(cpn), contentCheckOk: true, racyCheckOk: true });
    var pt = j.playbackTracking || {};
    function addr(x) { return x && x.baseUrl ? B.clean(x.baseUrl).replace(/^https:\/\/s\.youtube\.com\//, "https://www.youtube.com/") : ""; }
    if (!addr(pt.videostatsPlaybackUrl)) throw new Error("no report address in the web answer" + (j.playabilityStatus ? " (" + j.playabilityStatus.status + ")" : ""));
    return [addr(pt.videostatsPlaybackUrl), addr(pt.videostatsWatchtimeUrl), B.cookieHeader(W.jar), W.ua || B.UA_WEB].join("\t");
  };

  // The web sign-in's actions: like, dislike, removelike (id: a video), subscribe, unsubscribe (id: a channel, UC...).
  g.bt_web_act = function (action, id, savedJson) {
    var saved = null; try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    var video = /^[\w-]{11}$/.test(String(id)), channel = /^UC[\w-]{22}$/.test(String(id));
    var A = {
      like: ["like/like", video, { target: { videoId: id } }],
      dislike: ["like/dislike", video, { target: { videoId: id } }],
      removelike: ["like/removelike", video, { target: { videoId: id } }],
      subscribe: ["subscription/subscribe", channel, { channelIds: [id] }],
      unsubscribe: ["subscription/unsubscribe", channel, { channelIds: [id] }]
    }[action];
    if (!A) throw new Error(action + " needs the TV sign-in");
    if (!A[1]) throw new Error("not valid for " + action + ": " + id);
    var j = call(webSession(saved), A[0], A[2]);
    if (j.status && j.status !== "STATUS_SUCCEEDED") throw new Error(action + ": " + j.status);
    return "";
  };

  g.bt_web = function (kind, arg, savedJson) {
    var saved = null, lines = [];
    try { saved = savedJson ? JSON.parse(savedJson) : null; } catch (e) {}
    var S = webSession(saved);
    if (kind === "search") collect(call(S, "search", { query: String(arg) }).contents, "search", lines);
    else if (kind === "home") {
      collect(call(S, "browse", { browseId: "FEwhat_to_watch" }).contents, "browse", lines);
      var answer = B.cookieAnswer();
      if (answer) {
        __host_log("web session: YouTube's cookies are not accepted (" + answer + ")");
        if (lines.length && lines.every(function (l) { return l.charAt(0) !== "i"; })) lines.push("w\tcookies\t" + answer);
      }
    }
    else if (kind === "watch") watch(S, String(arg), lines);
    else if (kind === "channel") channel(S, arg, lines);
    else if (kind === "playlist") playlist(S, String(arg), lines);
    // the signed-in account's own (a web sign-in): its subscriptions feed, history, playlists, and the channels it follows
    else if (kind === "subscriptions") collect(call(S, "browse", { browseId: "FEsubscriptions" }).contents, "browse", lines);
    else if (kind === "history") collect(call(S, "browse", { browseId: "FEhistory" }).contents, "browse", lines);
    else if (kind === "playlists") collect(call(S, "browse", { browseId: "FEplaylist_aggregation" }).contents, "browse", lines);
    else if (kind === "channels") channels(S, lines);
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
