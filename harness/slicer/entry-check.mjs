// Entry detection, second layer: loose candidates + behaviour check (entry.mjs findEntries, driver.js yt_entry_check).
// For each player file, in the Node reference runtime:
//   - the strict rules' answer must pass the behaviour check
//   - with the strict rules switched off, the loose candidates are tried in order; the first that passes must be the
//     strict answer (same call text and setup), and every candidate before it must have been rejected
//   - every other candidate is tried as well, to count wrong ones that the check lets through
// Usage: node harness/slicer/entry-check.mjs [--out results/<date>/entry-check.jsonl] [player.js ...]
//        (default: fixtures/2026-12-06 and the history players cached in build/work/history)
import { readFileSync, writeFileSync, readdirSync, mkdirSync, appendFileSync, existsSync } from "node:fs";
import { join, basename, dirname, relative } from "node:path";
import { ROOT } from "../ref/net.mjs";
import { makeRuntime } from "../ref/node-ref.mjs";
import { lazifyPlayer } from "./lazy.mjs";
import { findEntry, findEntries, solverText } from "./entry.mjs";

const args = process.argv.slice(2), arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args.splice(i, 2)[1] : d; };
const out = arg("out", null), dir = "build/work/entry-check";
let files = args.filter((a) => !a.startsWith("--"));
if (!files.length) for (const d of ["fixtures/2026-12-06", "build/work/history"]) if (existsSync(join(ROOT, d))) files.push(...readdirSync(join(ROOT, d)).filter((f) => /^player-.*\.js$/.test(f)).map((f) => d + "/" + f));
mkdirSync(join(ROOT, dir), { recursive: true }); if (out) mkdirSync(dirname(join(ROOT, out)), { recursive: true });

console.log("| player | strict answer | passes check | loose candidates | first loose that passes | = strict | rejected before it | wrong ones accepted | check ms |");
console.log("|---|---|---|---|---|---|---|---|---|");
let bad = 0; const reasons = {};
for (const f of files) {
  const rel = relative(ROOT, join(ROOT, f)).replace(/\\/g, "/"), name = basename(dirname(rel)) + "/" + basename(f, ".js").replace("player-", "");
  const src = readFileSync(join(ROOT, rel), "utf8"), rec = { player: name };
  try {
    let strict = null; try { strict = findEntry(src); } catch {}
    const loose = findEntries(src, { strict: false });
    const show = (c) => (c ? (c.setup ? c.setup + "; " : "") + c.call : "-");
    const boot = strict || loose[0]; if (!boot) throw new Error("no candidates at all");
    const { preamble, tail } = solverText(boot.call, boot.setup);
    const lazyRel = `${dir}/${name.replace("/", "-")}.lazy.js`; writeFileSync(join(ROOT, lazyRel), lazifyPlayer(src, { tail, preamble }).code);
    const check = (c) => {   // each candidate in a fresh engine: a wrong one may leave the player in any state
      const rt = makeRuntime([]); rt.ev(`yt_load_plain(${JSON.stringify(lazyRel)})`);
      return rt.ev(`yt_entry_check(${JSON.stringify(c.call)}, ${JSON.stringify(c.setup)})`);
    };
    const t0 = performance.now();
    rec.strict = show(strict); rec.strict_check = strict ? check(strict) : null;
    const verdicts = loose.map((c) => { let v; try { v = check(c); } catch (e) { v = "no: host error " + String(e.message || e).slice(0, 80); } return v; });
    rec.check_ms = +((performance.now() - t0) / (loose.length + 1)).toFixed(1);
    const win = verdicts.indexOf("ok");
    rec.loose = loose.length; rec.winner = win < 0 ? null : show(loose[win]); rec.winner_how = win < 0 ? null : loose[win].how; rec.rejected_before = win < 0 ? loose.length : win;
    rec.winner_is_strict = !!strict && win >= 0 && loose[win].call === strict.call && loose[win].setup === strict.setup;
    // any other accepted candidate: same function called another way that also works, or a real false positive?
    rec.also_accepted = loose.filter((c, i) => i !== win && verdicts[i] === "ok").map(show);
    for (const v of verdicts) if (v !== "ok") { const k = v.replace(/: .*throws: .*|throws: .*/, "throws").replace(/does not compile: .*/, "does not compile"); reasons[k] = (reasons[k] || 0) + 1; }
    rec.ok = rec.strict_check === "ok" && rec.winner_is_strict;
  } catch (e) { rec.error = String(e.message || e).split("\n")[0].slice(0, 200); rec.ok = false; }
  if (!rec.ok) bad++;
  if (out) appendFileSync(join(ROOT, out), JSON.stringify(rec) + "\n");
  console.log(`| ${name} | ${rec.strict ?? "-"} | ${rec.strict_check ?? rec.error ?? "-"} | ${rec.loose ?? "-"} | ${rec.winner ?? "none"} (${rec.winner_how ?? "-"}) | ${rec.winner_is_strict ? "yes" : "NO"} | ${rec.rejected_before ?? "-"} | ${(rec.also_accepted || []).join(" ; ") || "0"} | ${rec.check_ms ?? "-"} |`);
}
console.log("rejection reasons: " + JSON.stringify(reasons));
console.log(`SUMMARY ${files.length - bad}/${files.length} files: strict answer passes the check and the loose search alone finds the same entry`);
process.exit(bad ? 1 : 0);
