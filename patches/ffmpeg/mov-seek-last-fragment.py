# FFmpeg's MP4 reader, seeking into a file's last fragment when that was read before, keeps the address of the fragment it
# would have read next where it was, goes there with the first packet and reads on from there. (There is no fragment after
# the last.) Run by the scripts that build FFmpeg: python mov-seek-last-fragment.py <ffmpeg source dir>
import re, sys
f = sys.argv[1] + "/libavformat/mov.c"
with open(f, encoding="utf-8", newline="") as h: s = h.read()
if re.search(r"moof_offset;\r?\n    else\r?\n        mov->next_root_atom = 0;", s): print("already applied"); sys.exit(0)
a = r"(    if \(index \+ 1 < mov->frag_index\.nb_items\)\r?\n        mov->next_root_atom = mov->frag_index\.item\[index \+ 1\]\.moof_offset;(\r?\n))(\r?\n    return 0;)"
s, n = re.subn(a, r"\1    else\2        mov->next_root_atom = 0;\2\3", s)
if n != 1: sys.exit("mov.c is not as expected: the patch was not applied")
with open(f, "w", encoding="utf-8", newline="") as h: h.write(s)
print("applied")
