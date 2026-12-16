#!/usr/bin/env python3
# Minimal reader for 32-bit ARM dyld shared caches (iOS 3-6 era, v1 header), for porting tlsshim (see tlsshim.c).
#   dsc.py <cache> images                          list images and load addresses
#   dsc.py <cache> exports <image-substr> [prefix] exported symbols (export trie) of matching images
#   dsc.py <cache> undefs <image-substr> [prefix]  undefined (imported) symbols of matching images
#   dsc.py <cache> importers <prefix>              every image that imports symbols starting with <prefix>
#   dsc.py <cache> ptrs <image-substr> <prefix>    __DATA pointer / stub sections holding <prefix> imports
#   dsc.py <cache> calls <image-substr> <targets,> <stub_lo> <stub_hi>
#                                                  Thumb-2 BL/BLX scan: direct calls to targets vs calls into stubs
#   dsc.py <cache> checkimports <dylib>            the dylib's imports missing from libSystem's images + libgcc_s
# Security's private SSL functions are Mach-O __SSL*: an "_SSL" prefix misses them (iOS 6 CFNetwork uses them).
# Run with python3 -I. Read-only.
import struct, sys, mmap

f = open(sys.argv[1], 'rb'); m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
magic = m[:16]
mapoff, mapcnt, imgoff, imgcnt = struct.unpack_from('<IIII', m, 16)
maps = [struct.unpack_from('<QQQII', m, mapoff + i * 32) for i in range(mapcnt)]
def v2o(a):
    for addr, size, foff, _, _ in maps:
        if addr <= a < addr + size: return a - addr + foff
    raise KeyError(hex(a))
imgs = []
for i in range(imgcnt):
    addr, mt, ino, poff, pad = struct.unpack_from('<QQQII', m, imgoff + i * 32)
    p = m[poff:m.find(b'\0', poff)].decode()
    imgs.append((p, addr))

def cstr(o): return m[o:m.find(b'\0', o)].decode('latin1')

def lcs(addr):
    o = v2o(addr)
    mg, ct, cs, ft, ncmds, sz, fl = struct.unpack_from('<7I', m, o)
    o += 28; out = []
    for _ in range(ncmds):
        c, s = struct.unpack_from('<II', m, o); out.append((c, o, s)); o += s
    return out

def segs(addr):
    r = {}
    for c, o, s in lcs(addr):
        if c == 1:
            name = m[o + 8:o + 24].rstrip(b'\0').decode(); va, vs, fo, fs = struct.unpack_from('<4I', m, o + 24)
            r[name] = (va, vs, fo, fs)
    return r

def symtab(addr):
    for c, o, s in lcs(addr):
        if c == 2:
            symoff, nsyms, stroff, strsize = struct.unpack_from('<4I', m, o + 8)
            for i in range(nsyms):
                strx, typ, sect, desc, val = struct.unpack_from('<IBBhI', m, symoff + i * 12)
                yield cstr(stroff + strx), typ, val

def uleb(b, i):
    r = s = 0
    while True:
        x = b[i]; i += 1; r |= (x & 0x7f) << s; s += 7
        if not x & 0x80: return r, i

def exports(addr):
    for c, o, s in lcs(addr):
        if c in (0x22, 0x80000022):
            eo, es = struct.unpack_from('<II', m, o + 40)
            t = m[eo:eo + es]; out = []
            def walk(n, pre):
                sz, i = uleb(t, n)
                if sz:
                    fl, j = uleb(t, i); a, j = uleb(t, j); out.append((pre, a, fl))
                i += sz; cnt = t[i]; i += 1
                for _ in range(cnt):
                    e = t.index(b'\0', i); lab = t[i:e].decode(); i = e + 1
                    nx, i = uleb(t, i); walk(nx, pre + lab)
            walk(0, ''); return out
    return []

def find(sub): return [x for x in imgs if sub in x[0]]
cmd = sys.argv[2]
if cmd == 'images':
    for p, a in imgs: print(hex(a), p)
elif cmd == 'exports':
    for p, a in find(sys.argv[3]):
        pre = sys.argv[4] if len(sys.argv) > 4 else ''
        for n, off, fl in sorted(exports(a)):
            if n.startswith(pre): print(p, n, hex(a + off), fl)
elif cmd == 'undefs':
    for p, a in find(sys.argv[3]):
        pre = sys.argv[4] if len(sys.argv) > 4 else ''
        for n, typ, val in symtab(a):
            if (typ & 0x0e) == 0 and n.startswith(pre): print(p, n)
elif cmd == 'importers':
    pre = sys.argv[3]
    for p, a in imgs:
        try: u = sorted({n for n, typ, val in symtab(a) if (typ & 0x0e) == 0 and n.startswith(pre)})
        except Exception as e: continue
        if u: print(p, ' '.join(u))
if cmd == 'ptrs':
    for p, a in find(sys.argv[3]):
        L = lcs(a); syms = list(symtab(a))
        ind = None
        for c, o, s in L:
            if c == 0xb: ind = struct.unpack_from('<18I', m, o + 8)
        indoff, nind = ind[12], ind[13]
        for c, o, s in L:
            if c != 1: continue
            nsect = struct.unpack_from('<I', m, o + 48)[0]
            for k in range(nsect):
                so = o + 56 + k * 68
                sn = m[so:so + 16].rstrip(b'\0').decode(); sg = m[so + 16:so + 32].rstrip(b'\0').decode()
                addr, size, off, al, reloff, nrel, flags, r1, r2 = struct.unpack_from('<9I', m, so + 32)
                t = flags & 0xff
                print('sect', sg, sn, hex(addr), hex(size), 'type', t)
                if t in (6, 7, 8):   # non-lazy, lazy, symbol stubs
                    step = r2 if t == 8 else 4
                    cnt = 0
                    for j in range(size // step):
                        ix = struct.unpack_from('<I', m, indoff + (r1 + j) * 4)[0]
                        if ix & 0xc0000000: continue
                        n = syms[ix][0]
                        if n.startswith(sys.argv[4]):
                            cnt += 1
                            if cnt <= 3: print('   ', n, hex(addr + j * step), hex(struct.unpack_from('<I', m, v2o(addr + j * step))[0]) if t != 8 else '')
                    print('   matching', cnt)
if cmd == 'calls':
    # thumb-2 BL/BLX scan of an image's __text; report targets in [lo,hi) ranges given as hex args
    p, a = find(sys.argv[3])[0]
    s = segs(a)['__TEXT']; va, vs = s[0], s[1]
    base = v2o(va); data = m[base:base + vs]
    targets = {int(x, 16) for x in sys.argv[4].split(',')}
    stub_lo, stub_hi = int(sys.argv[5], 16), int(sys.argv[6], 16)
    direct = stubs = 0
    for i in range(0, len(data) - 4, 2):
        h1, h2 = struct.unpack_from('<HH', data, i)
        if (h1 & 0xf800) == 0xf000 and (h2 & 0xc000) == 0xc000:
            S = (h1 >> 10) & 1; imm10 = h1 & 0x3ff; J1 = (h2 >> 13) & 1; J2 = (h2 >> 11) & 1; imm11 = h2 & 0x7ff
            I1 = 1 - (J1 ^ S); I2 = 1 - (J2 ^ S)
            off = (S << 24) | (I1 << 23) | (I2 << 22) | (imm10 << 12) | (imm11 << 1)
            if S: off -= 1 << 25
            pc = va + i + 4
            t = pc + off
            if not (h2 & 0x1000): t &= ~3   # BLX
            if (t | 1) in targets or t in targets: direct += 1
            elif stub_lo <= t < stub_hi: stubs += 1
    print('direct-to-Security-SSL', direct, 'to-stubs', stubs)

if cmd == 'checkimports':
    import subprocess
    have = set()
    for p, a in imgs:
        if p.startswith('/usr/lib/system/') or 'libSystem' in p or 'libgcc_s' in p:
            try: have.update(n for n, off, fl in exports(a))
            except Exception: pass
    need = subprocess.run(['xcrun', 'nm', '-u', sys.argv[3]], capture_output=True, text=True).stdout.split()
    miss = [n for n in need if n not in have]
    print('imports %d, missing %d' % (len(need), len(miss)))
    for n in miss: print('  missing', n)
