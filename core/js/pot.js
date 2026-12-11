// BoxTube core: TV PO token (BotGuard over jnn Create / GenerateIT). Runs in the BotGuard runtime after
// harness/js/{shim,dom-data,dom-ifaces,dom,driver}.js. Ported from harness/ref/net.mjs (fetchChallenge, generateIT).
//   bt_pot_challenge(dir)   -> writes <dir>/challenge.json and <dir>/interpreter-<hash>.js; returns the interpreter path
//   bt_pot_it(snapshot)     -> "integrityToken\nttlSeconds\nintegrityBytes"
(function (g) {
  var KEY = "O43z0dpjhgX20SCx4KAo";
  var UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36";
  var H = "content-type: application/json+protobuf\nx-goog-api-key: AIzaSyDyT5W0Jh49F30Pqqtyfdf7pDLFKLJoAnw\nx-user-agent: grpc-web-javascript/0.1\nuser-agent: " + UA + "\n";
  function post(path, body) {
    var meta = __host_http("POST", "https://www.youtube.com" + path, H, body).split("\n");
    return { status: +meta[0], body: __host_http_body() };
  }
  function descramble(s) {   // base64, every byte + 97, then UTF-8
    var bin = atob(s), out = "";
    for (var i = 0; i < bin.length; i++) out += String.fromCharCode((bin.charCodeAt(i) + 97) & 0xff);
    return decodeURIComponent(escape(out));
  }
  function pick(a) { if (!Array.isArray(a)) return undefined; for (var i = 0; i < a.length; i++) if (a[i] && typeof a[i] === "string") return a[i]; return undefined; }

  g.bt_pot_challenge = function (dir) {
    var r = post("/api/jnn/v1/Create", JSON.stringify([KEY]));
    if (r.status !== 200) throw new Error("challenge request HTTP " + r.status);
    var raw = JSON.parse(r.body), d = [];
    if (raw.length > 1 && typeof raw[1] === "string") d = JSON.parse(descramble(raw[1]));
    else if (raw.length && typeof raw[0] === "object") d = raw[0];
    var messageId = d[0], js = pick(d[1]), url = pick(d[2]), hash = d[3], program = d[4], globalName = d[5];
    if (!program || !globalName) throw new Error("challenge without program");
    var path = dir + "/interpreter-" + String(hash || "nohash").replace(/[^\w-]/g, "_") + ".js";
    var have = false;
    try { have = __host_read(path).length > 1000; } catch (e) {}
    if (!have) {
      if (!js && url) {
        var m = __host_http("GET", url.indexOf("//") === 0 ? "https:" + url : url, "user-agent: " + UA + "\n", "").split("\n");
        if (+m[0] !== 200) throw new Error("interpreter download HTTP " + m[0]);
        js = __host_http_body();
      }
      if (!js) throw new Error("challenge without interpreter");
      __host_write(path, js);
    }
    __host_write(dir + "/challenge.json", JSON.stringify({ messageId: messageId, interpreterHash: hash, globalName: globalName, program: program }));
    return path;
  };

  g.bt_pot_it = function (snapshot) {
    var r = post("/api/jnn/v1/GenerateIT", JSON.stringify([KEY, snapshot]));
    if (r.status !== 200) throw new Error("integrity token request HTTP " + r.status);
    var j = [];
    try { j = JSON.parse(r.body); } catch (e) {}
    if (!j[0]) throw new Error("attestation refused (no integrity token)");
    var bytes = atob(String(j[0]).replace(/-/g, "+").replace(/_/g, "/").replace(/\./g, "=")).length;
    return [j[0], j[1] || 0, bytes].join("\n");
  };
})(globalThis);
