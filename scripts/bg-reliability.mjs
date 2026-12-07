// Repeats the live BotGuard attestation N times per harness binary with a fresh challenge each time.
// Usage: node scripts/bg-reliability.mjs <N> <tag...>   -> results/<date>/bg-reliability.jsonl (appended)
import { spawnSync } from "node:child_process";
import { appendFileSync, mkdirSync } from "node:fs";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";
import { fetchChallenge } from "../harness/ref/net.mjs";
const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..");
const day = new Date().toISOString().slice(0, 10), out = join(ROOT, "results", day, "bg-reliability.jsonl");
mkdirSync(dirname(out), { recursive: true });
const [n, ...tags] = process.argv.slice(2);
for (let i = 0; i < +n; i++) for (const tag of tags) {
  const dir = `build/work/rel-${tag}`;
  await fetchChallenge(dir);
  const r = spawnSync(join(ROOT, "build", "harness", `bt-${tag}.exe`), ["bg", dir, "--live", "--root", ROOT, "--label", "rel"], { encoding: "utf8", timeout: 60000 });
  const it = (r.stdout || "").split("\n").filter((l) => l.includes('"integrity_token"')).map((l) => JSON.parse(l))[0];
  const rec = { engine: tag, run: i, issued: !!(it && it.ok), exit_code: r.status, value: it ? String(it.value).slice(0, 60) : "no record" };
  appendFileSync(out, JSON.stringify(rec) + "\n");
  console.log(tag.padEnd(16), i, rec.issued ? "issued" : "REJECTED/" + r.status);
  await new Promise((s) => setTimeout(s, 400));
}
