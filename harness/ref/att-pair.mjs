// Paired grades: real Chrome and the shim on the SAME page challenge in the SAME session.
// Chrome (headful, off-screen, DevTools pipe) loads a logged-out watch page, attests its challenge and posts att/log;
// its page data is saved and the V8 reference with our shim then attests the same challenge with the same ytcfg,
// cookies and User-Agent. A challenge where Chrome itself grades above 60 is the challenge's doing, not the shim's.
// Usage: node harness/ref/att-pair.mjs [--n 20] [--video ID] [--repeat 2] [--out results/<date>/att-pair.jsonl]
//   --repeat  shim runs per challenge (a run-to-run difference on one challenge points at randomness or timing)
import { execFileSync } from "node:child_process";
import { appendFileSync, readFileSync, mkdirSync } from "node:fs";
import { join, dirname } from "node:path";
import { ROOT } from "./net.mjs";
const arg = (k, d) => { const i = process.argv.indexOf("--" + k); return i > 0 ? process.argv[i + 1] : d; };
const n = +arg("n", "20"), video = arg("video", "aqz-KE-bpKQ"), repeat = +arg("repeat", "2");
const out = join(ROOT, arg("out", `results/${new Date().toISOString().slice(0, 10)}/att-pair.jsonl`));
mkdirSync(dirname(out), { recursive: true });
const tally = {};
for (let i = 0; i < n; i++) {
  const dir = `build/work/pair/p${String(Date.now()).slice(-9)}`, row = { dir };
  try {
    const o = execFileSync(process.execPath, [join(ROOT, "harness/ref/chrome-oracle.mjs"), "--headful", "--no-trace", "--video", video, "--save", dir], { cwd: ROOT, encoding: "utf8", timeout: 180000, stdio: ["ignore", "pipe", "pipe"] });
    const j = JSON.parse(o.split("\n").find((l) => l.startsWith("{\"browser\"")));
    row.chrome = j.itBytes; row.browser = j.browser;
  } catch (e) { row.chromeErr = String(e.message || e).slice(0, 200); }
  try {
    const pg = JSON.parse(readFileSync(join(ROOT, dir, "page.json"), "utf8"));
    process.env.BT_UA = pg.ua;
    const { attMint } = await import("./att.mjs");
    row.shim = [];
    for (let k = 0; k < repeat; k++) row.shim.push((await attMint({ video, pg, dir })).info.itBytes);
    row.uaSame = pg.ua === (await import("./att.mjs")).UA_WEB;
  } catch (e) { row.shimErr = String(e.message || e).slice(0, 200); }
  appendFileSync(out, JSON.stringify({ when: new Date().toISOString(), ...row }) + "\n");
  const key = row.chrome + " / " + (row.shim || []).join(","); tally[key] = (tally[key] || 0) + 1;
  console.log(JSON.stringify(row));
}
console.log("chrome / shim:", JSON.stringify(tally));
process.exit(0);
