// Chrome with youtube.com, for comparing its cost with BoxTube's (scripts/bench/compare.ps1 starts it and measures).
// A separate Chrome with a fresh profile, driven over the DevTools pipe (no listening port), logged out.
// Usage: node chrome-yt.mjs --url URL --state file.json [--quality hd1080] [--h264] [--chrome path]
//   --quality  ask the player for that quality (as its quality menu does) until it plays it
//   --h264     hide VP9 and AV1 from the page, as the h264ify extension does, so it streams H.264 like BoxTube
// Writes the browser's process id and the player's state (codec, size, dropped frames, ad) to the state file every
// two seconds; stops when its standard input closes.
import { spawn } from "node:child_process";
import { mkdirSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const args = process.argv.slice(2);
const arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const flag = (k) => args.includes("--" + k);
const root = resolve(dirname(fileURLToPath(import.meta.url)), "../..");
const url = arg("url", "https://www.youtube.com/"), stateFile = arg("state"), quality = arg("quality");
const profile = join(root, "build", "work", "bench-chrome-profile");
rmSync(profile, { recursive: true, force: true }); mkdirSync(profile, { recursive: true });

const child = spawn(arg("chrome", "C:/Program Files/Google/Chrome/Application/chrome.exe"), ["--remote-debugging-pipe", "--no-first-run",
  "--no-default-browser-check", "--disable-extensions", "--disable-sync", "--autoplay-policy=no-user-gesture-required",
  "--disable-features=CalculateNativeWinOcclusion",   // keep drawing when covered, as BoxTube does
  "--window-position=100,100", "--window-size=1600,1000", `--user-data-dir=${profile}`, "about:blank"], { stdio: ["ignore", "ignore", "ignore", "pipe", "pipe"] });
let nextId = 1, buf = Buffer.alloc(0); const pending = new Map();
child.stdio[4].on("data", (d) => {
  buf = Buffer.concat([buf, d]);
  for (let i; (i = buf.indexOf(0)) >= 0;) {
    const msg = JSON.parse(buf.subarray(0, i).toString("utf8")); buf = buf.subarray(i + 1);
    if (msg.id && pending.has(msg.id)) { const { res, rej } = pending.get(msg.id); pending.delete(msg.id); msg.error ? rej(new Error(msg.error.message)) : res(msg.result); }
  }
});
const send = (method, params = {}, sessionId) => new Promise((res, rej) => { const id = nextId++; pending.set(id, { res, rej }); child.stdio[3].write(JSON.stringify({ id, method, params, sessionId }) + "\0"); });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let stopping = false;
const stop = async () => { if (stopping) return; stopping = true; try { await Promise.race([send("Browser.close"), sleep(3000)]); } catch {} try { child.kill(); } catch {} process.exit(0); };
process.stdin.on("close", stop); process.stdin.resume();

const H264 = `(() => {
  const no = (t) => /vp0?9|av01/i.test(String(t));
  const ts = MediaSource.isTypeSupported.bind(MediaSource);
  MediaSource.isTypeSupported = (t) => !no(t) && ts(t);
  const cp = HTMLMediaElement.prototype.canPlayType;
  HTMLMediaElement.prototype.canPlayType = function (t) { return no(t) ? "" : cp.call(this, t); };
  const mc = navigator.mediaCapabilities;
  if (mc) { const di = mc.decodingInfo.bind(mc); mc.decodingInfo = (c) => no(c && c.video && c.video.contentType) ? Promise.resolve({ supported: false, smooth: false, powerEfficient: false }) : di(c); }
})();`;

const STATE = `(() => {
  const mp = document.getElementById("movie_player"), v = document.querySelector("video");
  const out = { href: location.href, player: !!mp };
  if (mp && mp.getStatsForNerds) {
    const s = mp.getStatsForNerds();
    out.codecs = s.codecs; out.resolution = s.resolution; out.optimal = s.optimal_res;
    out.ad = mp.classList.contains("ad-showing"); out.quality = mp.getPlaybackQuality && mp.getPlaybackQuality();
    out.playerState = mp.getPlayerState && mp.getPlayerState();
    const err = document.querySelector(".ytp-error"); if (err && err.offsetParent) out.error = err.innerText.replace(/\\s+/g, " ").slice(0, 200);
  }
  if (v) { const q = v.getVideoPlaybackQuality(); Object.assign(out, { paused: v.paused, time: v.currentTime, frames: q.totalVideoFrames, dropped: q.droppedVideoFrames }); }
  return out;
})()`;

try {
  const { targetInfos } = await send("Target.getTargets");
  const page = targetInfos.find((t) => t.type === "page");
  const { sessionId: S } = await send("Target.attachToTarget", { targetId: page.targetId, flatten: true });
  const P = (m, p) => send(m, p, S);
  await P("Page.enable");
  await P("Network.enable");
  await P("Network.setCookie", { name: "SOCS", value: "CAI", domain: ".youtube.com", path: "/", secure: true });   // the consent cookie the harness uses
  if (flag("h264")) await P("Page.addScriptToEvaluateOnNewDocument", { source: H264 });
  await P("Page.navigate", { url });
  let asked = false;
  for (let n = 0; !stopping; n++) {
    await sleep(2000);
    let st = {};
    try {
      // once, after playback has begun, as a pick in the quality menu would (asking again while it buffers restarts it)
      if (quality && !asked) asked = (await P("Runtime.evaluate", { returnByValue: true, expression: `(() => { const mp = document.getElementById("movie_player"); if (!mp || !mp.setPlaybackQualityRange || mp.getPlayerState() !== 1 || mp.classList.contains("ad-showing")) return false; mp.setPlaybackQualityRange("${quality}", "${quality}"); return true; })()` })).result.value;
      const r = await P("Runtime.evaluate", { expression: STATE, returnByValue: true });
      st = r.result.value || {};
    } catch (e) { st = { error: String(e.message || e) }; }
    st.pid = child.pid; st.at = Date.now();
    if (stateFile) writeFileSync(stateFile, JSON.stringify(st));
  }
} catch (e) {
  console.error("chrome-yt: " + (e.message || e));
  await stop();
}
