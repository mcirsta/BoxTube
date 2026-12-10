// Serves the harness's HTTPS requests on platforms without a TLS stack (platform_posix.cpp, BT_HTTP_RELAY).
// Polls a directory for req-<id>.json, sends the POST, writes res-<id>.txt ("<status>\n<body>"). Each answer is
// also kept as replay-<n>.txt (n = order of the request within its process) for BT_HTTP_REPLAY, which lets the
// offline 256 MB guest run the whole flow with a recorded server answer. No sockets are opened for listening.
// Usage: node scripts/arm32/http-relay.mjs <dir> [--seconds N]        (stops by itself after N seconds, default 900)
import { existsSync, mkdirSync, readdirSync, readFileSync, renameSync, unlinkSync, writeFileSync } from "node:fs";
import { join } from "node:path";
const dir = process.argv[2], secs = +(process.argv[process.argv.indexOf("--seconds") + 1] || 900);
const ALLOWED = new Set(["www.youtube.com", "jnnpa.googleapis.com", "jnn-pa.googleapis.com"]);
mkdirSync(dir, { recursive: true });
const t0 = Date.now();
while (Date.now() - t0 < secs * 1000 && !existsSync(join(dir, "stop"))) {
  for (const f of readdirSync(dir).filter((x) => /^req-.*\.json$/.test(x))) {
    const buf = readFileSync(join(dir, f)); unlinkSync(join(dir, f));
    let p = 0; const line = () => { const e = buf.indexOf(10, p), s = buf.subarray(p, e).toString(); p = e + 1; return s; };
    const host = line(), path = line(), hn = +line(), headersTxt = buf.subarray(p, p + hn).toString(), body = buf.subarray(p + hn);
    const id = f.slice(4, -5), seq = id.split("-")[1];
    let status = 0, text = "";
    if (!ALLOWED.has(host)) text = "host not allowed: " + host;
    else try {
      const headers = {}; for (const l of headersTxt.split(/\r?\n/)) { const i = l.indexOf(":"); if (i > 0) headers[l.slice(0, i).trim()] = l.slice(i + 1).trim(); }
      if (!hn) Object.assign(headers, { "content-type": "application/json+protobuf", "x-goog-api-key": "AIzaSyDyT5W0Jh49F30Pqqtyfdf7pDLFKLJoAnw", "x-user-agent": "grpc-web-javascript/0.1" });
      if (!Object.keys(headers).some((k) => k.toLowerCase() === "user-agent")) headers["user-agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36";
      const r = await fetch("https://" + host + path, { method: "POST", headers, body });
      status = r.status; text = await r.text();
    } catch (e) { text = String(e); }
    writeFileSync(join(dir, "replay-" + seq + ".txt"), status + "\n" + text);
    writeFileSync(join(dir, "res-" + id + ".tmp"), status + "\n" + text); renameSync(join(dir, "res-" + id + ".tmp"), join(dir, "res-" + id + ".txt"));
    console.log(new Date().toISOString().slice(11, 19), host + path.slice(0, 40), status, text.length);
  }
  await new Promise((r) => setTimeout(r, 15));
}
