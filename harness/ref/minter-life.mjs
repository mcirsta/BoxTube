// How long does a WEB PO-token minter stay usable?
//
// One attestation (page challenge -> BotGuard snapshot -> att/log integrity token -> minter) is made at T0 and the
// runtime that holds the minter is kept alive in this process. At each point of --at (minutes after T0) it mints a
// new token from the old minter and lets accept.mjs judge, in a brand-new guest session, on the media server:
//   t0       the token minted at T0                         (token lifetime)
//   now      a token minted just now from the T0 minter     (minter lifetime)
//   other    a token minted now for another video (--other) used on --video: must NOT be accepted (binding control)
//   restart  a token minted at that moment by a second runtime that re-ran the same challenge and was handed the
//            T0 integrity token, as an app would after a restart with the integrity token saved on disk
// accept.mjs adds its own controls in the same session: a fresh attestation (must be OK) and no token (must not be).
// The server's declared lifetime (estimatedTtlSecs, mintRefreshThreshold) is recorded from the att/log answer.
//
// Logged out, no cookies beyond the consent cookie; one accept.mjs run per point.
// Usage: node harness/ref/minter-life.mjs [--video aqz-KE-bpKQ] [--other jNQXAC9IVRw] [--at 0,15,60,180,360,540,690,750,900,1440]
//                                          [--exe build/harness/bt-quickjs-ng-x86.exe] [--out results/<date>/minter-life.jsonl]
import { execFileSync } from "node:child_process";
import { appendFileSync, readFileSync, mkdirSync } from "node:fs";
import { join, dirname } from "node:path";
import { ROOT } from "./net.mjs";
import { makeRuntime } from "./node-ref.mjs";
import { watchPage, attMint } from "./att.mjs";

const arg = (k, d) => { const i = process.argv.indexOf("--" + k); return i > 0 ? process.argv[i + 1] : d; };
const video = arg("video", "aqz-KE-bpKQ"), other = arg("other", "jNQXAC9IVRw"), exe = arg("exe", "build/harness/bt-quickjs-ng-x86.exe");
const at = arg("at", "0,15,60,180,360,540,690,750,900,1440").split(",").map(Number);
const out = join(ROOT, arg("out", `results/${new Date().toISOString().slice(0, 10)}/minter-life.jsonl`));
mkdirSync(dirname(out), { recursive: true });
const dir = "build/work/minter-life", tmp = join(ROOT, dir, "accept-row.jsonl");
const row = (o) => { appendFileSync(out, JSON.stringify({ when: new Date().toISOString(), ...o }) + "\n"); console.log(JSON.stringify(o)); };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// T0: attest until the grade is one the media servers honour (the grade is fixed per challenge).
let M = null, pg = null; const grades = [];
for (let i = 0; i < 4 && !(M && M.token && M.info.itBytes <= 64); i++) {
  pg = await watchPage(video);
  if (!pg.att) { grades.push("no challenge"); continue; }
  M = await attMint({ video, pg, dir });
  grades.push(M.info.itBytes);
}
if (!M || !M.token) { row({ stage: "t0", ok: false, grades }); process.exit(1); }
const T0 = Date.now(), tokenT0 = M.token, rt = M.rt;
row({ stage: "t0", ok: true, video, other, grades, itBytes: M.info.itBytes, ttlSecs: M.info.ttlSecs, mintRefreshThreshold: M.info.mintRefreshThreshold, potChars: tokenT0.length });

// "Restart": a second runtime re-runs the same saved challenge (snapshot not sent anywhere) and gets the T0 integrity token.
let restart = null, restartNote = null, r2 = null;
try {
  const it = M.it; r2 = makeRuntime(["dom-data.js", "dom-ifaces.js", "dom.js"]);
  r2.ev(`globalThis.yt = globalThis.yt || {}; yt.config_ = Object.assign(yt.config_ || {}, { EVENT_ID: ${JSON.stringify(pg.cfg.EVENT_ID || "")} });`, "page-globals.js");
  r2.ev(`__bt_set_url(${JSON.stringify("https://www.youtube.com/watch?v=" + video)})`, "page-url.js");
  const bind = JSON.stringify(JSON.stringify({ e: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", c: pg.att.challenge }));
  await r2.run(`bg_load("${dir}/botguard-interpreter.js")`);
  r2.ev(`globalThis.__ATT_EARLY = ${bind};`, "att-early.js");
  await r2.run(`att_init("${dir}/botguard-challenge.json", 0)`);
  await r2.run(`att_snapshot(${bind})`);
  await r2.run(`att_minter(${JSON.stringify(it)})`);
  restart = (await r2.run(`att_mint(${JSON.stringify(video)})`)).value;
} catch (e) { restartNote = String(e.message || e).slice(0, 200); }
row({ stage: "restart_mint", ok: !!restart, potChars: restart ? restart.length : 0, note: restartNote });

const verdict = (s) => !s ? null : s.error ? "error: " + s.error.slice(0, 80) : (s.sps || []).join(",") + (s.mediaBytes ? "" : " (no media)");
for (let k = 0; k < at.length; k++) {
  const due = T0 + at[k] * 60000;
  while (Date.now() < due) await sleep(Math.min(30000, due - Date.now()));
  const ageMin = +((Date.now() - T0) / 60000).toFixed(1);
  let now = null, oth = null, mintErr = null;
  try { now = (await rt.run(`att_mint(${JSON.stringify(video)})`)).value; oth = (await rt.run(`att_mint(${JSON.stringify(other)})`)).value; if (restart) restart = (await r2.run(`att_mint(${JSON.stringify(video)})`)).value; } catch (e) { mintErr = String(e.message || e).slice(0, 200); }
  const ext = [["t0", tokenT0], ["now", now], ["other", oth], ["restart", restart]].filter(([, t]) => t).map(([l, t]) => l + "=" + t).join(",");
  let steps = {}, err = null;
  try {
    execFileSync(process.execPath, [join(ROOT, "harness/ref/accept.mjs"), "--exe", exe, "--client", "web", "--video", video, "--pot-video", video, "--mb", "1", "--ext-pot", ext, "--out", tmp], { cwd: ROOT, stdio: ["ignore", "pipe", "pipe"], timeout: 600000, maxBuffer: 64 << 20 });
    steps = JSON.parse(readFileSync(tmp, "utf8").trim().split("\n").pop()).steps;
  } catch (e) { err = String(e.message || e).slice(0, 300); }
  row({ stage: "probe", ageMin, mintErr, err, fresh_grade: steps.attlog_mint?.itBytes ?? null,
    no_token: verdict(steps.sabr_no_pot), fresh: verdict(steps.sabr_pot_attlog_flow), t0: verdict(steps.sabr_ext_t0), now: verdict(steps.sabr_ext_now),
    other_video_token: verdict(steps.sabr_ext_other), restart: verdict(steps.sabr_ext_restart), corrupted: verdict(steps.sabr_corrupted_pot) });
}
process.exit(0);
