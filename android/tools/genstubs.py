# Bionic *.map.txt -> API 29 arm64 sap .so kaynaklari (merOS Shield Android derlemesi)
import re, os, sys
API = 29
ARCH = {'arm', 'arm64', 'x86', 'x86_64', 'riscv64', 'lp32', 'lp64'}
VMAP = {'O': 26, 'P': 28, 'Q': 29, 'R': 30, 'S': 31, 'T': 33, 'U': 34, 'V': 35}
def lvl(v): return int(v) if v.isdigit() else VMAP.get(v, 99)
def syms(path):
    out, ok = [], True
    for line in open(path):
        l = line.strip()
        m = re.match(r'^([A-Z_0-9]+)\s*\{(.*)$', l)
        if m:
            name, tag = m.group(1), m.group(2)
            toks = tag.replace('#', ' ').split()
            ok = not any(t in ('platform-only', 'apex', 'systemapi', 'llndk') for t in toks) and 'PRIVATE' not in name and 'PLATFORM' not in name
            for t in toks:
                mm = re.match(r'introduced(?:-arm64)?=(\w+)', t)
                if mm and lvl(mm.group(1)) > API: ok = False
            continue
        if not ok or not l or l.startswith(('#', '}', 'global:', 'local:')): continue
        mm = re.match(r'^([A-Za-z_0-9]+);\s*(#.*)?$', l)
        if not mm: continue
        s, c = mm.group(1), (mm.group(2) or '').replace('#', ' ')
        toks = c.split()
        arches = [t for t in toks if t in ARCH]
        if arches and 'arm64' not in arches and 'lp64' not in arches: continue
        skip = False
        for t in toks:
            im = re.match(r'introduced(?:-arm64)?=(\w+)', t)
            if im and lvl(im.group(1)) > API: skip = True
        if skip: continue
        out.append((s, 'var' in toks))
    return out
os.makedirs('stubs', exist_ok=True)
for lib, path in [('c', sys.argv[1] + '/libc/libc.map.txt'), ('m', sys.argv[1] + '/libm/libm.map.txt'), ('dl', sys.argv[1] + '/libdl/libdl.map.txt')]:
    seen, src = set(), []
    for s, isvar in syms(path):
        if s in seen: continue
        seen.add(s)
        src.append(('char %s[256];' if isvar else 'void %s(void){}') % s)
    open('stubs/lib%s.c' % lib, 'w').write('\n'.join(src) + '\n')
    print(lib, len(seen))
