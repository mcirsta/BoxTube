// Engine-independent task driver. The native harness only ever does:
//   eval("__run(function(){ return <task>(...) })"), then loops { pump jobs; __timers_run(); } until __op.done.
// Tasks exchange bulk data through __host_read(path)/__host_write(path, text) so adapters need no
// value marshalling beyond strings.
(function (g) {
  g.__op = { done: true, value: null, error: null };
  g.__run = function (fn) {
    var op = (g.__op = { done: false, value: null, error: null });
    function fail(e) { op.error = String((e && e.stack) || e); if (e && e.message && op.error.indexOf(e.message) < 0) op.error = e.message + "\n" + op.error; op.done = true; }
    try {
      Promise.resolve(fn()).then(function (v) { op.value = v === undefined ? "" : typeof v === "string" ? v : JSON.stringify(v); op.done = true; }, fail);
    } catch (e) { fail(e); }
  };
  g.__op_state = function () { return g.__op.done ? (g.__op.error !== null ? "E" + g.__op.error : "V" + g.__op.value) : "P"; };

  // ---------------- player (signature / n) ----------------
  var solvers = null;
  g.yt_preprocess = function (playerPath, outPath) {            // cold: parse + rewrite player
    var out = ytsolver.preprocessPlayer(__host_read(playerPath));
    __host_write(outPath, out);
    return out.length;
  };
  g.yt_load = function (preprocessedPath) {                      // cache hit: execute preprocessed player
    solvers = ytsolver.getFromPrepared(__host_read(preprocessedPath));
    return { n: typeof solvers.n, sig: typeof solvers.sig };
  };
  g.yt_load_plain = function (path) {                            // same as yt_load, without the solver bundle (slim / lazy players)
    var r = { n: null, sig: null }; Function("_result", __host_read(path))(r); solvers = r;
    return { n: typeof solvers.n, sig: typeof solvers.sig };
  };
  g.yt_adopt = function () {                                     // bytecode-cache path: __pre was defined by a cached blob
    var r = { n: null, sig: null }; g.__pre(r); g.__pre = undefined; solvers = r;
    return { n: typeof solvers.n, sig: typeof solvers.sig };
  };
  g.yt_solve = function (type, challenge) {
    var r = solvers[type](challenge);
    // slim player: if a function that was cut got called, the answer cannot be trusted even when player code swallowed the error
    if (solvers.lazy && solvers.lazy().trimmedCalls) throw new Error("lazy player: a function that was trimmed away got called");
    return r;
  };
  g.yt_solve_file = function (inPath, outPath) {                // batch: {"n":[..],"sig":[..]} -> {"n":{in:out},"sig":{in:out}}
    var req = JSON.parse(__host_read(inPath)), res = { n: {}, sig: {} };
    (req.n || []).forEach(function (c) { res.n[c] = solvers.n(c); });
    (req.sig || []).forEach(function (c) { res.sig[c] = solvers.sig(c); });
    __host_write(outPath, JSON.stringify(res));
    return Object.keys(res.n).length + Object.keys(res.sig).length;
  };
  g.yt_lazy = function () { return solvers && solvers.lazy ? solvers.lazy() : null; };   // lazy player (harness/slicer/lazy.mjs): what got compiled
  // Does this candidate behave like the player's entry function? (harness/slicer/entry.mjs, second layer.)
  // call is the text up to the first real argument ("NAME(57, 5734, "), setup an optional statement to run first.
  // The lazy player's probe hook evaluates it inside the player's own scope. Returns "ok" or "no: <reason>".
  //   - it returns a URL object with set / get, and get("alr") is "yes"
  //   - n: a different, non-empty string that does not contain the input; same input same output; other input other output
  //   - signature: on an input of distinct characters the output is a selection of those characters in another
  //     order, and a second, unrelated input comes back rearranged in exactly the same way
  g.yt_entry_check = function (call, setup) {
    if (!solvers || !solvers.probe) return "no: this player file has no probe hook";
    var f, A = "", B = "", seed = 12345, N1 = "rYKKd90cGmViBQaX", N2 = "Qm3xT_7hLw-aZk9PeU";
    for (var i = 0; i < 0x6b; i++) { A += String.fromCharCode(i); seed = (seed * 1103515245 + 12345) & 0x7fffffff; B += "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"[seed % 64]; }
    try {
      f = solvers.probe("(function(sig,n){" + (setup ? setup + ";" : "") + "var url=" + call + "\"https://youtube.com/watch?v=yt-dlp-wins\",\"s\",sig?encodeURIComponent(sig):undefined);" +
        "if(!url||typeof url.set!==\"function\"||typeof url.get!==\"function\")return null;url.set(\"n\",n);" +
        "var proto=Object.getPrototypeOf(url),keys=Object.keys(proto).concat(Object.getOwnPropertyNames(proto));" +
        "for(var i=0;i<keys.length;i++)if([\"constructor\",\"set\",\"get\",\"clone\"].indexOf(keys[i])<0){url[keys[i]]();break}" +
        "var s=url.get(\"s\");return{alr:url.get(\"alr\"),sig:s?decodeURIComponent(s):null,n:url.get(\"n\")}})");
    } catch (e) { return "no: does not compile: " + String(e && e.message || e).slice(0, 120); }
    var n1, n1b, n2, sa, sb;
    try { n1 = f(undefined, N1); n2 = f(undefined, N2); n1b = f(undefined, N1); sa = f(A, undefined); sb = f(B, undefined); }
    catch (e) { return "no: throws: " + String(e && e.message || e).slice(0, 120); }
    if (!n1 || !n2 || !n1b || !sa || !sb) return "no: does not return an object with set and get";
    if (n1.alr !== "yes" || sa.alr !== "yes") return "no: get(\"alr\") is not \"yes\"";
    var bad = function (out, inp) { return typeof out !== "string" || !out.length || out === inp || out.indexOf(inp) >= 0; };
    if (bad(n1.n, N1) || bad(n2.n, N2)) return "no: n is not transformed";
    if (n1.n !== n1b.n) return "no: n is not stable";
    if (n1.n === n2.n) return "no: n does not depend on the input";
    var a = sa.sig, b = sb.sig, want = "", seen = {};
    if (typeof a !== "string" || typeof b !== "string" || a === A || a.length < A.length / 2 || a.length > A.length) return "no: signature is not transformed";
    for (var j = 0; j < a.length; j++) { var p = A.indexOf(a[j]); if (p < 0 || seen[p]) return "no: signature is not a rearrangement of the input"; seen[p] = 1; want += B[p]; }
    if (b !== want) return "no: signature rearrangement depends on the content";
    return "ok";
  };
  g.yt_unload = function () { solvers = null; };

  // ---------------- BotGuard / WebPO ----------------
  var bg = null;
  g.bg_load = function (interpreterPath) {                       // stage 2: interpreter parsed + initialised
    new Function(__host_read(interpreterPath))();
    return "ok";
  };
  g.bg_init = function (challengePath) {                         // stage 3: challenge program loaded
    var ch = JSON.parse(__host_read(challengePath));
    var vm = g[ch.globalName];
    if (!vm) throw new Error("EGOU: BotGuard VM global '" + ch.globalName + "' missing");
    if (!vm.a) throw new Error("ELIU: BotGuard init function missing");
    bg = { fns: null, webPo: [], minter: null, events: [] };
    var ready = new Promise(function (resolve) {
      bg.setup = function (asyncSnapshot, shutdown, passEvent, checkCamera) {
        bg.fns = { asyncSnapshot: asyncSnapshot, shutdown: shutdown, passEvent: passEvent, checkCamera: checkCamera };
        resolve();
      };
    });
    var log = function (k) { return function () { bg.events.push(k + ":" + Array.prototype.join.call(arguments, ",")); }; };
    var r = vm.a(ch.program, bg.setup, true, undefined, log("telemetry"), [[], []], undefined, false,
      [log("el"), log("cec"), log("p"), log("n"), log("ec")]);
    return Promise.resolve(r).then(function (res) { bg.sync = res && res[0]; return ready; }).then(function () { return "ok"; });
  };
  g.bg_snapshot = function () {                                  // stage 4: attestation response
    return new Promise(function (resolve, reject) {
      if (!bg || !bg.fns || !bg.fns.asyncSnapshot) return reject(new Error("asyncSnapshot unavailable"));
      bg.webPo = [];
      bg.fns.asyncSnapshot(function (response) { resolve(response); }, [undefined, undefined, bg.webPo, undefined]);
    });
  };
  function b64ToU8(s) {
    var bin = atob(s.replace(/-/g, "+").replace(/_/g, "/").replace(/\./g, "="));
    var u = new Uint8Array(bin.length);
    for (var i = 0; i < bin.length; i++) u[i] = bin.charCodeAt(i);
    return u;
  }
  function u8ToB64Url(u) {
    var s = ""; for (var i = 0; i < u.length; i++) s += String.fromCharCode(u[i]);
    return btoa(s).replace(/\+/g, "-").replace(/\//g, "_");
  }
  g.bg_minter = function (integrityToken) {                      // after stage 5 (native GenerateIT call)
    var getMinter = bg.webPo[0];
    if (!getMinter) throw new Error("PMD:Undefined");
    return Promise.resolve(getMinter(b64ToU8(integrityToken))).then(function (cb) {
      if (typeof cb !== "function") throw new Error("APF:Failed");
      bg.minter = cb; return "ok";
    });
  };
  g.bg_mint = function (binding) {                               // stage 6: token minted for a binding
    return Promise.resolve(bg.minter(new TextEncoder().encode(binding))).then(function (res) {
      if (!res) throw new Error("YNJ:Undefined");
      if (!(res instanceof Uint8Array)) throw new Error("ODM:Invalid");
      return u8ToB64Url(res);
    });
  };
  // ---------------- WEB integrity flow (watch-page challenge + Innertube att/log) ----------------
  // att_page: page state the program looks at (document URL, yt.config_.EVENT_ID).
  // att_init: starts the program; when a binding is given the snapshot is requested from inside the
  // setup callback, the way the WEB app does it.
  var X = null;
  g.att_page = function (pagePath) {
    var p = JSON.parse(__host_read(pagePath));
    if (p.eventId) { g.yt = g.yt || {}; g.yt.config_ = g.yt.config_ || {}; g.yt.config_.EVENT_ID = p.eventId; }
    if (p.url && g.__bt_set_url) g.__bt_set_url(p.url);
    X = { webPo: [], binding: p.binding || null };
    return "ok";
  };
  g.att_init = function (path, waitMs) {
    var ch = JSON.parse(__host_read(path)), vm = g[ch.globalName];
    if (!vm || !vm.a) throw new Error("BotGuard VM global missing");
    X = X || { webPo: [] };
    var early = X.binding || (g.__ATT_EARLY ? JSON.parse(g.__ATT_EARLY) : null);
    var ready = new Promise(function (res) {
      X.setup = function (a, b, c, d) {
        X.snap = a;
        if (early) { X.webPo = []; X.early = new Promise(function (r2) { g.__touch("### SNAPSHOT REQUESTED"); a(function (r) { g.__touch("### SNAPSHOT RESOLVED"); r2(r); }, [early, undefined, X.webPo, undefined]); }); }
        res();
      };
    });
    vm.a(ch.program, X.setup, true, undefined, function (a, b, c, d) {}, [[], []], "", false, [function (a, b) {}, function (a) {}, function (a) {}, function (a, b) {}], undefined);
    return ready.then(function () { return new Promise(function (res) { if (waitMs) setTimeout(res, waitMs); else res(); }); }).then(function () { return "ok"; });
  };
  g.att_snapshot = function (bindingJson) {
    if (X.early) return X.early;
    return new Promise(function (res) { X.webPo = []; X.snap(function (r) { res(r); }, [bindingJson ? JSON.parse(bindingJson) : X.binding, undefined, X.webPo, undefined]); });
  };
  g.att_minter = function (it) {
    return Promise.resolve(X.webPo[0](b64ToU8(it))).then(function (cb) { if (typeof cb !== "function") throw new Error("APF:Failed"); X.minter = cb; return "ok"; });
  };
  g.att_mint = function (binding) {
    return Promise.resolve(X.minter(new TextEncoder().encode(binding))).then(function (res) { return u8ToB64Url(res); });
  };
  g.bg_events = function () { return bg ? bg.events.join("|") : ""; };
  g.bg_shutdown = function () { try { bg && bg.fns && bg.fns.shutdown && bg.fns.shutdown(); } catch (e) {} bg = null; return "ok"; };
})(typeof globalThis !== "undefined" ? globalThis : this);
