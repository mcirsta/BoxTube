// mpv 0.42.0 passes the windres-style flag --codepage=65001 to the resource compiler; Microsoft rc.exe
// (which Meson picks with clang-cl from the VS build tools) wants /c65001. Usage: node apply-rc-codepage.mjs <mpv source dir>
import fs from "node:fs";
const f = process.argv[2] + "/meson.build";
const s = fs.readFileSync(f, "utf8");
const a = "res_flags = ['--codepage=65001']";
const b = "res_flags = [cc.get_argument_syntax() == 'msvc' ? '/c65001' : '--codepage=65001']";
if (s.includes(b)) { console.log("already applied"); process.exit(0); }
if (!s.includes(a)) { console.error("anchor not found"); process.exit(1); }
fs.writeFileSync(f, s.replace(a, b)); console.log("applied");
