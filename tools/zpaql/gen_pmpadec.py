#!/usr/bin/env python3
"""Builds pmpa1's ZPAQL decoder: pas/plugin/zpaql/ (cm.zl, side.zl, gran.zl,
l12.zl, main.zl, in that order) and the tables of PMPA's own sources, packed
by the byte model the decoder has, compiled with zpaqlc (opt=3) into
pas/plugin/pmpa1zpaql.inc: the config as a string, its PCOMP's size and the
H words of its arrays and variables.

    python3 tools/zpaql/gen_pmpadec.py           write it
    python3 tools/zpaql/gen_pmpadec.py --check   only check it is current
"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import zpaqlc

ROOT = os.path.dirname(os.path.dirname(HERE))
SRC = os.path.join(ROOT, 'pas', 'plugin', 'zpaql')
OUT = os.path.join(ROOT, 'pas', 'plugin', 'pmpa1zpaql.inc')
PARTS = ['cm.zl', 'side.zl', 'gran.zl', 'l12.zl', 'main.zl']
M = 0xFFFFFFFF


def source(name):
    return open(os.path.join(ROOT, 'pas', name)).read()


def numbers(text):
    text = re.sub(r'\{[^}]*\}', '', text)
    return [int(x.replace('$', '0x'), 0) for x in re.findall(r'-?\$?\d[0-9A-Fa-f]*', text)]


def pas(name, table):
    m = re.search(r'\b' + table + r': array\[[^=]*=\s*\((.*?)\);', source(name), re.S)
    return numbers(m.group(1))


def c(name, table):
    return numbers(re.search(r'\b' + table + r'\[\d+\] = \{(.*?)\};', source(name), re.S).group(1))


def tables():
    """[(name, its bytes)]"""
    code = pas('pmpahuff.inc', 'HUFF_CODE')
    lt = c('pmpag10.c', 'LT')
    t = [('T_HLEN', pas('pmpahuff.inc', 'HUFF_LEN')),
         ('T_HLO', [x & 255 for x in code]),
         ('T_HHI', [x >> 8 for x in code]),
         ('T_HSIZE', pas('pmpahuff.inc', 'HUFF_SIZE')),
         ('T_LINB', pas('pmpahuff.inc', 'LINBITS')),
         ('T_LT', lt[::2]),
         ('T_ET', c('pmpag10.c', 'ET')),
         ('T_SFBL', pas('pmpal3.pas', 'SFB_LONG')),
         ('T_SFBS', pas('pmpal3.pas', 'SFB_SHORT')),
         ('T_SLEN', pas('pmpal3.pas', 'SLEN_MPEG1')),
         ('T_NSFB', pas('pmpal3.pas', 'NR_OF_SFB')),
         ('T_PRET', pas('pmpacodec.pas', 'PRETAB')),
         ('T_BITR', [x // 8 for x in pas('pmpampeg.pas', 'BITRATES')]),
         ('T_CLS', [x & 255 for x in pas('pmpal12.pas', 'CLASS_OF')])]
    want = [1410, 1410, 1410, 32, 32, 128, 256, 198, 117, 32, 72, 22, 75, 96]
    assert [len(v) for _, v in t] == want, [len(v) for _, v in t]
    return t


# ---- the byte model, as pmpacodec's CodeBytes10 with nothing coded before

PTS = [1, 2, 3, 6, 10, 16, 27, 45, 73, 120, 194, 310, 488, 747, 1101, 1546, 2047, 2549, 2994, 3348,
       3607, 3785, 3901, 3975, 4022, 4050, 4068, 4079, 4085, 4089, 4092, 4093, 4094]


def squash(d):
    if d > 2047:
        return 4095
    if d < -2047:
        return 1
    w = d & 127
    d = (d >> 7) + 16
    return (PTS[d] * (128 - w) + PTS[d + 1] * w + 64) >> 7


def hash2(a, b):
    h = ((a * 0x9E3779B1) ^ (b * 0x85EBCA77)) & M
    h = ((h ^ (h >> 15)) * 0xC2B2AE3D) & M
    return h ^ (h >> 13)


def pack(data):
    stretch, d = [], -2047
    for p in range(4096):
        while d < 2047 and squash(d) < p:
            d += 1
        stretch.append(d)
    recip = [(2048 + (2 * k + 3) // 2) // (2 * k + 3) for k in range(256)]
    vt, w, out = {}, [6000] * 48, bytearray()
    x1, x2, h = 0, M, 0
    for x in data:
        node = 1
        for k in range(7, -1, -1):
            b = (x >> k) & 1
            hs = [hash2(hash2(hash2(30 + i, node), v), 0) & 0xFFFFF
                  for i, v in enumerate((0, h & 255, h & 65535, h & 0xFFFFFF, h))]
            xs = [stretch[vt.get(q, (32768, 0))[0] >> 4] for q in hs] + [256]
            s = (7 - k) * 6
            pr = squash(sum((xs[i] * w[s + i]) >> 16 for i in range(6)))
            xm = x1 + (((x2 - x1) * (pr * 16)) >> 16)
            if b:
                x2 = xm
            else:
                x1 = xm + 1
            while (x1 ^ x2) >> 24 == 0:
                out.append(x2 >> 24)
                x1, x2 = x1 << 8 & M, (x2 << 8 & M) | 255
            e = ((b << 12) - pr) * 6
            for i in range(6):
                w[s + i] = max(-(1 << 19), min(1 << 19, w[s + i] + ((xs[i] * e) >> 14)))
            for q in hs:
                p, n = vt.get(q, (32768, 0))
                vt[q] = (p + (((65535 if b else 0) - p) * recip[n] >> 10), min(255, n + 1))
            node = node * 2 + b
        h = (h << 8 | x) & M
    # the decoder reads zeros past the end: the shortest tail that will do
    for n in range(5):
        t = 0 if n == 0 else -(-x1 >> (32 - 8 * n)) << (32 - 8 * n)
        if x1 <= t <= x2:
            out += bytes(t >> (24 - 8 * i) & 255 for i in range(n))
            break
    return bytes(out)


def zl_source():
    data, consts = [], []
    for name, v in tables():
        assert all(0 <= x < 256 for x in v), name
        consts.append('%s = %d' % (name, len(data)))
        data += v
    p = pack(data)
    n = len(p)
    p += b'\0' * (-n % 4)
    words = [int.from_bytes(p[i:i + 4], 'big') for i in range(0, len(p), 4)]
    head = '\n'.join(consts) + '\nT_SIZE = %d\nT_PACKED = %d\n' % (len(data), len(p))
    head += 'PK = table(%r)\n' % words
    head += ('def mdata(at):\n    for i in range(%d):\n        v = PK[i]\n'
             '        M[at] = v >> 24\n        M[at + 1] = v >> 16\n        M[at + 2] = v >> 8\n'
             '        M[at + 3] = v\n        at += 4\n' % len(words))
    return head + ''.join(open(os.path.join(SRC, f)).read() + '\n' for f in PARTS)


def pascal_string(text):
    """the config as Pascal string constants, a line each"""
    return ' +\n'.join("    '" + line.replace("'", "''") + "'#10" for line in text.split('\n') if line)


def build():
    cfg, size, comp = zpaqlc.compile_source(zl_source(), name='pmpa1', ph='22', pm='$3', opt=3)
    assert comp.hwords < 1 << 22, comp.hwords
    return cfg, ('{ Generated by tools/zpaql/gen_pmpadec.py from pas/plugin/zpaql/ and the tables of\n'
                 '  pas/: do not edit. }\n'
                 'const\n'
                 '  PMPA1_PCOMP_BYTES = %d;\n'
                 '  PMPA1_STATIC_WORDS = %d;\n'
                 '  PMPA1_ZPAQL: AnsiString =\n%s;\n' % (size, comp.hwords, pascal_string(cfg)))


def main():
    cfg, text = build()
    if '--check' in sys.argv:
        old = open(OUT).read() if os.path.exists(OUT) else ''
        if old != text:
            print('pas/plugin/pmpa1zpaql.inc is not current: run tools/zpaql/gen_pmpadec.py')
            sys.exit(1)
        print('pas/plugin/pmpa1zpaql.inc is current')
        return
    with open(OUT, 'w') as f:
        f.write(text)
    print('pas/plugin/pmpa1zpaql.inc written: ' + ', '.join(re.findall(r'PMPA1_[PS]\w+ = \d+', text)))


if __name__ == '__main__':
    main()
