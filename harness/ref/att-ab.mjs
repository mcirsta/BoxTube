// A/B grading on the SAME page challenge: one watch page, several attestation runs that differ only in the shim
// experiments loaded. Removes the per-challenge noise of att.mjs --n (the grade depends on the challenge).
// Usage: node harness/ref/att-ab.mjs [--n pages] [--video ID] --set "a.js,b.js" --set "" ... [--exe harness.exe ...]
//   --set   one run in the V8 reference with these experiment files ("" = plain shim)
//   --exe   one run in a native engine harness on the same challenge (repeatable; "wsl:armv7" = the ARM build under QEMU); env BT_EXE_ENV="K=V" is passed on
import { spawnSync } from "node:child_process";
import { attMint, attPrepare, watchPage } from "./att.mjs";
import { harnessCmd } from "./net.mjs";
const args = process.argv.slice(2);
const arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const sets = args.flatMap((a, i) => (a === "--set" ? [args[i + 1].split(",").filter(Boolean)] : []));
const exes = args.flatMap((a, i) => (a === "--exe" ? [args[i + 1]] : []));
const video = arg("video", "aqz-KE-bpKQ");
for (let p = 0; p < +arg("n", "3"); p++) {
  const pg = await watchPage(video);
  if (!pg.att) { console.log(JSON.stringify({ error: "no page challenge" })); continue; }
  const row = [];
  for (const extraFiles of sets) {
    try { const { info } = await attMint({ video, pg, dir: "build/work/att-ab", extraFiles }); row.push(info.itBytes); }
    catch (e) { row.push("ERR " + String(e.message).slice(0, 60)); }
  }
  for (const exe of exes) {
    const dir = "build/work/att-ab-native", h = harnessCmd(exe);
    await attPrepare({ video, pg, dir });
    const r = spawnSync(h.cmd, [...h.pre, "att", dir, "--bind", video, "--tokens", dir + "/tokens.txt", "--root", h.root], { encoding: "utf8", maxBuffer: 1 << 26 });
    const st = r.stdout.trim().split(/\r?\n/).map((l) => { try { return JSON.parse(l); } catch { return {}; } });
    row.push(st.find((x) => x.stage === "integrity_token")?.integrity_bytes || 0);
  }
  console.log(JSON.stringify({ page: p, grades: row }));
}
process.exit(0);
