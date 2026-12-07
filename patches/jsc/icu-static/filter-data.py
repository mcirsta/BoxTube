# Usage: filter-data.py <full icudt79l.dat> <keep-items.txt> <outdir> <icu tool dir>
# Writes <outdir>/icudt79l.dat containing only the kept items, with res_index.res regenerated
# (no installed locales) and brkitr/root.res regenerated (no dictionary references).
import os, subprocess, sys, shutil
full, keepfile, out, tools = sys.argv[1:5]
NL = chr(10)
keep = [l.strip() for l in open(keepfile) if l.strip() and not l.startswith('#')]
icupkg = os.path.join(tools, 'icupkg.exe')
genrb = os.path.join(tools, 'genrb.exe')
items = subprocess.check_output([icupkg, '-l', full], text=True).split()
missing = [k for k in keep if k not in items]
if missing:
    sys.exit('keep-items not in archive: %s' % missing)
dat = os.path.join(out, 'icudt79l.dat')
shutil.copyfile(full, dat)
REGEN = 'brkitr/root.res'
rm = os.path.join(out, 'remove.txt')
open(rm, 'w').write(NL.join(i for i in items if i not in keep or i == REGEN) + NL)
subprocess.check_call([icupkg, '-r', rm, dat])
add = []
# res_index.res for the main tree and every sub-tree that still has .res items
trees = sorted({os.path.dirname(k) for k in keep if k.endswith('.res')})
for t in trees:
    d = os.path.join(out, 'idx', t)
    os.makedirs(d, exist_ok=True)
    txt = os.path.join(d, 'res_index.txt')
    open(txt, 'w').write(NL.join(['res_index:table(nofallback) {', '    InstalledLocales {', '    }', '}', '']))
    subprocess.check_call([genrb, '-q', '-d', d, txt])
    add.append((t + '/' if t else '') + 'res_index.res')
# brkitr/root.res normally references the CJK / SE-Asian dictionaries; replace it with one
# that only names the five rule files kept.
if REGEN in keep:
    d = os.path.join(out, 'idx', 'brkitr')
    os.makedirs(d, exist_ok=True)
    txt = os.path.join(d, 'root.txt')
    open(txt, 'w').write(NL.join(['root {', '    boundaries {', '        grapheme {"char.brk"}', '        line {"line.brk"}',
        '        sentence {"sent.brk"}', '        title {"title.brk"}', '        word {"word.brk"}', '    }', '}', '']))
    subprocess.check_call([genrb, '-q', '-d', d, txt])
    add.append(REGEN)
al = os.path.join(out, 'add.txt')
open(al, 'w').write(NL.join(add) + NL)
subprocess.check_call([icupkg, '-s', os.path.join(out, 'idx'), '-a', al, dat])
n = len(subprocess.check_output([icupkg, '-l', dat], text=True).split())
print('kept %d of %d items, %d bytes' % (n, len(items), os.path.getsize(dat)))
