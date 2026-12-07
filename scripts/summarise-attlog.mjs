// Summarises results/<date>/acceptance-engines.jsonl: per run, the WEB integrity flow grade and the media server verdict.
// Usage: node scripts/summarise-attlog.mjs results/2026-12-08/acceptance-engines.jsonl
import { readFileSync } from "node:fs";
const rows = readFileSync(process.argv[2], "utf8").split(/\r?\n/).filter(Boolean).map((l) => JSON.parse(l));
console.log("| engine | integrity token bytes (attempts) | SABR status with token | SABR status without | init ms | mint ms | peak private MiB |");
console.log("|---|---|---|---|---|---|---|");
for (const r of rows) {
  const st = r.steps || {};
  const m = st.attlog_mint || {}, stages = m.stages || [], sg = (n) => stages.find((s) => s.stage === n);
  const sps = (k) => (st[k]?.sps ? [...new Set(st[k].sps)].join("/") : "not run");
  const peak = stages.length ? (Math.max(...stages.map((s) => s.peak_private_kb || 0)) / 1024).toFixed(1) : "n/a";
  console.log(`| ${r.when.slice(11, 16)} ${r.engine} | ${m.itBytes ?? "n/a"} (${(m.attemptBytes || []).join(", ")}) | ${sps("sabr_pot_attlog_flow")} | ${sps("sabr_no_pot")} | ${sg("challenge_init") ? Math.round(sg("challenge_init").wall_ms) : "n/a"} | ${sg("mint_first") ? sg("mint_first").wall_ms.toFixed(1) : "n/a"} | ${peak} |`);
}
