// BoxTube core: signing in to a YouTube account, as YouTube's TV app does (OAuth device flow). The person signs in
// in their own browser at the address shown, entering the code shown; the app never sees a password. Opt-in: with no
// account saved, every request stays logged out.
// Runs after session.js (uses __bt.http). The C side keeps the account (encrypted where the platform can).
//   bt_signin_start()          -> JSON {user_code, verification_url, interval, expires_at, ...} (the pending sign-in)
//   bt_signin_poll(pending)    -> JSON {state: "pending" | "slow_down" | "done" | "denied" | "expired", account}
//   bt_use_account(account)    -> the account JSON (refreshed when its access token is close to expiry), and from now
//                                 on requests to YouTube's API carry it
//   bt_account_info()          -> "name\thandle\tphoto\thasChannel (1/0)" of the signed-in account
//   bt_signout(account)        -> revokes the account's refresh token at Google ("" when done)
(function (g) {
  var UA_TV = "Mozilla/5.0 (ChromiumStylePlatform) Cobalt/25.lts.30.1034943-gold (unlike Gecko), Unknown_TV_Unknown_0/Unknown (Unknown, Unknown)";
  // The scopes YouTube's TV app asks for (its main script, 2026-12-12).
  var SCOPE = "http://gdata.youtube.com https://www.googleapis.com/auth/youtube-paid-content";
  var account = null;

  function post(url, obj) {
    var r = g.__bt.http("POST", url, { "content-type": "application/json", "user-agent": UA_TV }, JSON.stringify(obj));
    var j = null;
    try { j = JSON.parse(r.body); } catch (e) {}
    return { status: r.status, json: j || {} };
  }

  // The TV app's OAuth client is in its own start page (clientId and the secret after it); read it each time rather
  // than keep a copy, so a change on YouTube's side is followed.
  function tvClient() {
    var r = g.__bt.http("GET", "https://www.youtube.com/tv", { "user-agent": UA_TV, "accept-language": "en-US,en;q=0.9", cookie: "SOCS=CAI" });
    if (r.status !== 200) throw new Error("TV start page HTTP " + r.status);
    var m = /clientId:"([^"]+)",[^"]*?:"([^"]+)"/.exec(r.body);
    if (!m) throw new Error("no OAuth client in the TV start page");
    return { id: m[1], secret: m[2] };
  }

  function hex(n) { var s = ""; for (var i = 0; i < n; i++) s += "0123456789abcdef"[Math.floor(Math.random() * 16)]; return s; }

  g.bt_signin_start = function () {
    var cl = tvClient();
    var r = post("https://www.youtube.com/o/oauth2/device/code", { client_id: cl.id, scope: SCOPE, device_id: hex(32), device_model: "ytlr::" });
    var j = r.json;
    if (r.status !== 200 || !j.device_code) throw new Error("device code request HTTP " + r.status + (j.error ? " (" + j.error + ")" : ""));
    return JSON.stringify({ client_id: cl.id, client_secret: cl.secret, device_code: j.device_code, user_code: j.user_code,
      verification_url: j.verification_url || j.verification_uri || "https://www.youtube.com/activate",
      interval: j.interval || 5, expires_at: Date.now() + (j.expires_in || 1800) * 1000 });
  };

  g.bt_signin_poll = function (pendingJson) {
    var p = JSON.parse(pendingJson);
    if (Date.now() > p.expires_at) return JSON.stringify({ state: "expired" });
    var r = post("https://www.youtube.com/o/oauth2/token", { client_id: p.client_id, client_secret: p.client_secret, code: p.device_code,
      grant_type: "http://oauth.net/grant_type/device/1.0" });
    var j = r.json;
    if (j.error === "authorization_pending") return JSON.stringify({ state: "pending" });
    if (j.error === "slow_down") return JSON.stringify({ state: "slow_down" });
    if (j.error === "access_denied") return JSON.stringify({ state: "denied" });
    if (j.error === "expired_token") return JSON.stringify({ state: "expired" });
    if (r.status !== 200 || !j.refresh_token) throw new Error("token request HTTP " + r.status + (j.error ? " (" + j.error + ")" : ""));
    return JSON.stringify({ state: "done", account: { client_id: p.client_id, client_secret: p.client_secret, refresh_token: j.refresh_token,
      access_token: j.access_token, token_type: j.token_type || "Bearer", expires_at: Date.now() + (j.expires_in || 3600) * 1000 } });
  };

  g.bt_use_account = function (accountJson) {
    var a = JSON.parse(accountJson);
    if (!a.access_token || Date.now() > a.expires_at - 5 * 60 * 1000) {   // refresh as the TV page does
      var r = post("https://www.youtube.com/o/oauth2/token", { client_id: a.client_id, client_secret: a.client_secret, refresh_token: a.refresh_token, grant_type: "refresh_token" });
      var j = r.json;
      if (r.status !== 200 || !j.access_token) throw new Error("account token refresh HTTP " + r.status + (j.error ? " (" + j.error + ")" : "") + "; sign in again");
      a.access_token = j.access_token; a.token_type = j.token_type || "Bearer"; a.expires_at = Date.now() + (j.expires_in || 3600) * 1000;
    }
    account = a;
    g.__bt.setAuth(a.token_type + " " + a.access_token);
    return JSON.stringify(a);
  };

  // The web sign-in (bt_web_signin): the browser's cookies for youtube.com, kept as {ua, jar}. Saved form or the first
  // one (Chrome's Storage.getCookies answer, {"result":{"cookies":[{name, value, domain, ...}]}}).
  g.bt_use_web_account = function (json) {
    var a = JSON.parse(json), jar = {}, i, ck;
    if (a.jar) jar = a.jar;
    else {
      var list = (a.cookies && a.cookies.result && a.cookies.result.cookies) || (a.cookies && a.cookies.cookies) || [];
      for (i = 0; i < list.length; i++) {   // youtube.com's own, the domain-wide one winning over a host-only twin
        ck = list[i];
        if (!/(^|\.)youtube\.com$/.test(ck.domain || "")) continue;
        if (ck.domain === ".youtube.com" || !(ck.name in jar)) jar[ck.name] = ck.value;
      }
    }
    if (!jar.SAPISID) throw new Error("the web session has no SAPISID cookie; sign in again");
    g.__bt.setWebAuth({ ua: a.ua || "", jar: jar, changed: !a.jar, rotatedAt: a.jar ? a.rotatedAt || 0 : Date.now() });
    return "ok";
  };
  // The session to save again when YouTube changed a cookie (its rotating ones), else "".
  // The state to save, if this call changed it. savedJson: the file as it is now (other calls may have saved since
  // this one began): kept, with only this call's own cookie changes on top, and the later renewal time.
  g.bt_web_account_state = function (savedJson) {
    var w = g.__bt.webAuth();
    if (!w || !w.changed) return "";
    var out = { ua: w.ua, jar: w.jar, rotatedAt: w.rotatedAt || 0 }, cur = savedJson ? JSON.parse(savedJson) : null, k;
    if (cur && cur.jar) {
      out.jar = {};
      for (k in cur.jar) out.jar[k] = cur.jar[k];
      for (k in w.touched || {}) out.jar[k] = w.touched[k];
      out.ua = cur.ua || w.ua;
      out.rotatedAt = Math.max(cur.rotatedAt || 0, w.rotatedAt || 0);
    }
    return JSON.stringify(out);
  };
  // "1" when the daily renewal of the web session's cookies is due (the core then renews once, for every call)
  g.bt_web_renew_due = function () { var w = g.__bt.webAuth(); return w && Date.now() - (w.rotatedAt || 0) > 24 * 3600 * 1000 ? "1" : ""; };

  // Renews the web session's cookies now (btcli webrenew); "" when renewed, else why not.
  g.bt_web_renew = function () { return g.__bt.rotateWeb(); };

  // The person accepts YouTube's cookies (bt_web_allow_cookies): kept with the web sign-in, for BoxTube only.
  g.bt_web_allow_cookies = function () {
    var w = g.__bt.webAuth();
    if (!w) throw new Error("not signed in on the web");
    w.jar.SOCS = "CAI"; w.changed = true; (w.touched = w.touched || {}).SOCS = "CAI";
    return "ok";
  };

  g.bt_account_info = function () {   // signed in with the code: the TV client; in the browser only: the web client
    var body;
    if (account) {
      var C = { clientName: "TVHTML5", clientVersion: "7.20261209.18.00" };
      var r = g.__bt.http("POST", "https://www.youtube.com/youtubei/v1/account/accounts_list?prettyPrint=false", {
        "content-type": "application/json", "user-agent": UA_TV, "x-youtube-client-name": "7", "x-youtube-client-version": C.clientVersion },
        JSON.stringify({ context: { client: { clientName: C.clientName, clientVersion: C.clientVersion, hl: "en" } } }));
      if (r.status !== 200) throw new Error("accounts_list HTTP " + r.status);
      body = r.body;
    } else if (g.__bt.webAuth()) body = JSON.stringify(g.__bt.webCall("account/accounts_list", {}));
    else throw new Error("not signed in");
    var found = null;
    (function walk(o) {
      if (found || !o || typeof o !== "object") return;
      if (o.accountItem || o.accountItemRenderer) { found = o.accountItem || o.accountItemRenderer; return; }
      for (var k in o) walk(o[k]);
    })(JSON.parse(body));
    function text(t) { if (!t) return ""; if (t.simpleText != null) return t.simpleText; var s = "", i; for (i = 0; t.runs && i < t.runs.length; i++) s += t.runs[i].text; return s; }
    var channel = /"hasChannel":true/.test(body) ? 1 : 0;   // without a channel YouTube refuses to create playlists
    if (!found) return "\t\t\t" + channel;
    var photos = (found.accountPhoto && found.accountPhoto.thumbnails) || [];
    return [g.__bt.clean(text(found.accountName)), g.__bt.clean(text(found.channelHandle) || text(found.accountByline)), photos.length ? photos[photos.length - 1].url : "", channel].join("\t");
  };

  g.bt_signout = function (accountJson) {
    var a = JSON.parse(accountJson);
    var r = g.__bt.http("POST", "https://oauth2.googleapis.com/revoke", { "content-type": "application/x-www-form-urlencoded" }, "token=" + encodeURIComponent(a.refresh_token));
    return r.status === 200 ? "" : "revoke HTTP " + r.status;
  };
})(globalThis);
