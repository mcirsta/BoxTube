// Turns the console log of scripts/arm32/guest.sh (or a directory of Windows harness .jsonl files) into one row
// per job: stages ok, time per phase, peak memory. Usage: node scripts/arm32/summarise.mjs <guest.log> [--jsonl out]
//   With BT_ICOUNT=1 the guest's "ms" are millions of instructions (1 ns per instruction).
import { appendFileSync, readFileSync } from "node:fs";
const file = process.argv[2], out = process.argv.includes("--jsonl") ? process.argv[process.argv.indexOf("--jsonl") + 1] : null;
const lines = readFileSync(file, "utf8").split(/\r?\n/);
let job = null, memStart = null; const jobs = [];
for (const l of lines) {
  if (l.startsWith("@@mem start")) memStart = Object.fromEntries([...l.matchAll(/(\w+)=(\d+)/g)].map((m) => [m[1], +m[2]]));
  else if (l.startsWith("@@# ")) jobs.push(job = { job: l.slice(4), stages: [], other: [] });
  else if (l[0] === "{" && job) { try { job.stages.push(JSON.parse(l)); } catch { job.other.push(l.slice(0, 200)); } }
  else if (l.startsWith("@@done") && job) Object.assign(job, Object.fromEntries([...l.matchAll(/(\w+)=([\d.-]+)/g)].map((m) => [m[1], +m[2]])));
  else if (l.startsWith("@@mem after") && job) job.memAvailableAfterKb = +/MemAvailable=(\d+)/.exec(l)[1];
  else if (job && l.trim() && !l.startsWith("@@")) job.other.push(l.slice(0, 200));
}
console.log("guest memory at start (kB):", JSON.stringify(memStart));
for (const j of jobs) {
  const st = j.stages, last = st[st.length - 1] || {};
  const row = { job: j.job, rc: j.rc, sig: j.sig, stages: st.length, ok: st.length > 0 && st.every((s) => s.ok), sum_ms: +st.reduce((a, s) => a + s.wall_ms, 0).toFixed(1), process_ms: j.wall_ms,
    peak_rss_mb: +((j.maxrss_kb || 0) / 1024).toFixed(1), peak_private_mb: +(Math.max(0, ...st.map((s) => s.peak_private_kb)) / 1024).toFixed(1), end_private_mb: +((last.private_kb || 0) / 1024).toFixed(1),
    heap_peak_mb: +(Math.max(0, ...st.map((s) => s.heap_cap_kb)) / 1024).toFixed(1), phases: Object.fromEntries(st.map((s) => [s.stage, +s.wall_ms.toFixed(1)])), failed: st.filter((s) => !s.ok).map((s) => s.stage + ": " + String(s.value).slice(0, 80)), other: j.other.slice(0, 3) };
  if (out) appendFileSync(out, JSON.stringify({ source: file, ...row }) + "\n");
  console.log(`${row.job.padEnd(24)} rc=${row.rc} ok=${row.ok} stages=${row.stages} sum=${row.sum_ms} process=${row.process_ms} peakRSS=${row.peak_rss_mb}MB peakPriv=${row.peak_private_mb}MB end=${row.end_private_mb}MB`);
  console.log("   " + Object.entries(row.phases).map(([k, v]) => k + ":" + v).join(" ").slice(0, 400));
  if (row.failed.length || row.other.length) console.log("   !! " + row.failed.concat(row.other).join(" | ").slice(0, 400));
}
