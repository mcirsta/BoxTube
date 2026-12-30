// FFmpeg's MP4 reader, seeking into a file's last fragment when that was read before, keeps the address of the fragment it
// would have read next where it was, goes there with the first packet and reads on from there. (There is no fragment after
// the last.) Usage: node apply-mov-seek-last-fragment.mjs <ffmpeg source dir>
import fs from "node:fs";
const f = process.argv[2] + "/libavformat/mov.c";
const s = fs.readFileSync(f, "utf8");
const a = /(    if \(index \+ 1 < mov->frag_index\.nb_items\)\r?\n        mov->next_root_atom = mov->frag_index\.item\[index \+ 1\]\.moof_offset;(\r?\n))(\r?\n    return 0;)/;
if (/moof_offset;\r?\n    else\r?\n        mov->next_root_atom = 0;/.test(s)) { console.log("already applied"); process.exit(0); }
if (!a.test(s)) { console.error("anchor not found"); process.exit(1); }
fs.writeFileSync(f, s.replace(a, "$1    else$2        mov->next_root_atom = 0;$2$3")); console.log("applied");
