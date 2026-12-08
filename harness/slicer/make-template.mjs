// Extracts the fixed preamble and solver tail from files written by the full solver (yt_preprocess), checks that they
// are the same text for every player apart from the entry call, and writes solver-template.json.
// Also prints the entry call the full solver chose next to the one findEntry() derives from the raw player.
// Usage: node harness/slicer/make-template.mjs [dir with *.full.pre.js = build/work/slices]
import { readFileSync, writeFileSync, readdirSync, existsSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "../ref/net.mjs";
import { findEntry } from "./entry.mjs";

const dir = join(ROOT, process.argv[2] || "build/work/slices");
let tpl = null, bad = 0;
for (const f of readdirSync(dir).filter((x) => x.endsWith(".full.pre.js"))) {
  const pre = readFileSync(join(dir, f), "utf8");
  const i0 = pre.search(/var _yt_player = \{\};|\(function \(\) \{\s*["']use strict["']/), i1 = pre.lastIndexOf("_result.n = ");
  const tailEnd = Math.max(pre.lastIndexOf("})(_yt_player);"), pre.lastIndexOf("}).call(this);"), pre.lastIndexOf("})();"));
  const calls = new Set(); const CALL = /const url = ([\w$.]+\((?:\d+, )*)"https/g;
  const tail = pre.slice(i1, tailEnd).replace(CALL, (_, c) => { calls.add(c); return 'const url = @@CALL@@"https'; }).replace(/^[ \t]+/gm, "").trimEnd();
  const cur = { preamble: pre.slice(0, i0), tail };
  const raw = join(ROOT, "fixtures/2026-12-06", f.replace(".full.pre.js", ".js"));
  let mine = "-"; if (existsSync(raw)) { try { const e = findEntry(readFileSync(raw, "utf8")); mine = e.call + " (" + e.how + ")"; } catch (e) { mine = "ERR " + e.message; } }
  const same = !tpl || (tpl.preamble === cur.preamble && tpl.tail === cur.tail), full = [...calls].join(" ");
  const agree = mine.startsWith(full + " ("); if (!same || !agree || calls.size !== 1) bad++;
  console.log(`${f}: template ${same ? "same" : "DIFFERENT"}; full solver: ${full}  findEntry: ${mine} ${agree ? "" : " <-- MISMATCH"}`);
  tpl ||= cur;
}
writeFileSync(new URL("./solver-template.json", import.meta.url), JSON.stringify(tpl, null, 1) + "\n");
// the same text for the native port (harness/native/slicer.h); ordinary escaped literals, so line endings of the
// checked-out file cannot change the text
const cstr = (x) => x.split("\n").map((l, i, a) => "  " + JSON.stringify(l + (i < a.length - 1 ? "\n" : ""))).join("\n");
writeFileSync(new URL("../native/solver_template.inc", import.meta.url), "// Written by harness/slicer/make-template.mjs from the full solver's output. Do not edit.\n" +
  "static const char* const SOLVER_PREAMBLE =\n" + cstr(tpl.preamble) + ";\nstatic const char* const SOLVER_TAIL =\n" + cstr(tpl.tail) + ";\n");
console.log(`preamble ${tpl.preamble.length} bytes, tail ${tpl.tail.length} bytes; problems: ${bad}`);
process.exit(bad ? 1 : 0);
