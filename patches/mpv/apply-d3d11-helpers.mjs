// mpv 0.42.0: vf_d3d11vpp.c (built with d3d-hwaccel) uses video/out/gpu/d3d11_helpers.c, which is only built with the
// d3d11 renderer (needs shaderc + spirv-cross). Build the helper file with d3d-hwaccel alone too.
// Usage: node apply-d3d11-helpers.mjs <mpv source dir>
import fs from "node:fs";
const f = process.argv[2] + "/meson.build";
const raw = fs.readFileSync(f, "utf8"), crlf = raw.includes("\r\n"), s = raw.replace(/\r\n/g, "\n");
const a = "    sources += files('video/d3d.c',\n                     'video/filter/vf_d3d11vpp.c')\n";
const add = "    if not (features['d3d11'] or features['egl-angle-win32'] or (features['vulkan'] and win32))\n        sources += files('video/out/gpu/d3d11_helpers.c')\n    endif\n";
if (s.includes(add)) { console.log("already applied"); process.exit(0); }
if (s.split(a).length !== 2) { console.error("anchor not found once"); process.exit(1); }
const out = s.replace(a, a + add);
fs.writeFileSync(f, crlf ? out.replace(/\n/g, "\r\n") : out); console.log("applied");
