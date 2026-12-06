// Builds harness/js/vendor/ytsolver.js from yt-dlp/ejs sources (meriyah + astring + solver),
// exposing the two stages separately so they can be timed and cached independently:
//   ytsolver.preprocessPlayer(playerSource) -> preprocessed source (cacheable string)
//   ytsolver.getFromPrepared(preprocessed)  -> { n(fn), sig(fn) }
// Usage: node scripts/build-workload.mjs [esbuild-target]   (default: esnext, i.e. no syntax lowering)
import { createRequire } from "node:module";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";
const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..");
const EJS = join(ROOT, "engines", "_refs", "ejs");
const esbuild = createRequire(join(EJS, "package.json"))("esbuild");
const target = process.argv[2] || "esnext";
const suffix = target === "esnext" ? "" : "." + target;
const r = await esbuild.build({
  stdin: {
    contents: 'export { preprocessPlayer, getFromPrepared } from "./src/yt/solver/solvers.ts";',
    resolveDir: EJS,
    loader: "ts",
  },
  bundle: true,
  minify: true,
  format: "iife",
  globalName: "ytsolver",
  target,
  outfile: join(ROOT, "harness", "js", "vendor", `ytsolver${suffix}.js`),
  banner: { js: "/*! yt-dlp/ejs solver (Unlicense) + meriyah (ISC) + astring (MIT); built by scripts/build-workload.mjs */" },
});
console.log("built", target, r.errors.length, "errors");
