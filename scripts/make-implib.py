# Writes an import library for a DLL from its export table (MSVC tools on PATH).
# mpv's Meson build gives mpv.exe and mpv-2.dll the same import library name (mpv.lib); the exe's wins.
# Usage: python -I scripts/make-implib.py <dll> <out.lib>
import os, subprocess, sys
dll, out = sys.argv[1], sys.argv[2]
text = subprocess.run(["dumpbin", "/nologo", "/exports", dll], capture_output=True, text=True, check=True).stdout
names, table = [], False
for line in text.splitlines():
    p = line.split()
    if p[:4] == ["ordinal", "hint", "RVA", "name"]: table = True; continue
    if table and len(p) >= 4 and p[0].isdigit(): names.append(p[3])
    elif table and p and p[0] == "Summary": break
if not names: sys.exit("no exports found in " + dll)
deff = os.path.splitext(out)[0] + ".def"
with open(deff, "w") as f:
    f.write("LIBRARY " + os.path.basename(dll) + "\nEXPORTS\n" + "".join("  " + n + "\n" for n in names))
subprocess.run(["lib", "/nologo", "/def:" + deff, "/out:" + out, "/machine:x64"], check=True)
print(len(names), "exports ->", out)
