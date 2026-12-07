// Differential check: which shim entry points the BotGuard program touches in the Node reference vs a native engine.
// Usage: node harness/ref/touched-diff.mjs --exe build/harness/bt-<engine>.exe [--video ID]
import { spawnSync } from "node:child_process";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "./net.mjs";
import { watchPage, attMint, attPrepare } from "./att.mjs";
const args = process.argv.slice(2), arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const video = arg("video", "aqz-KE-bpKQ"), exe = arg("exe");
const pg1 = await watchPage(video);
const a = await attMint({ video, pg: pg1, dir: "build/work/att" });
const tn = JSON.parse(a.rt.ev("__touched()"));
const pg2 = await watchPage(video), dir = "build/work/att-native";
await attPrepare({ video, pg: pg2, dir });
const r = spawnSync(exe, ["att", dir, "--bind", video, "--root", ROOT], { encoding: "utf8", maxBuffer: 1 << 26 });
const it = r.stdout.split(/\r?\n/).map((l) => { try { return JSON.parse(l); } catch { return null; } }).find((s) => s && s.stage === "integrity_token");
const te = JSON.parse(readFileSync(join(ROOT, dir, "touched.json"), "utf8"));
console.log("node itBytes", a.info.itBytes, "| native itBytes", it && it.integrity_bytes);
for (const k of [...new Set([...Object.keys(tn), ...Object.keys(te)])].sort()) if (tn[k] !== te[k]) console.log(String(tn[k] ?? "-").padStart(5), String(te[k] ?? "-").padStart(5), " ", k.slice(0, 160));
