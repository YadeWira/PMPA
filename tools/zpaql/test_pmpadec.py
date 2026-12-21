#!/usr/bin/env python3
"""pmpa1's ZPAQL decoder (pas/plugin/pmpa1zpaql.inc) run on segments by an
interpreter (pcomprun.c, built here with $CC): each must give back its file
byte for byte; then all of them as the segments of a few blocks, as zpaq-std
groups them (the decoder starts afresh after each); then a damaged one, which must
not come back.

    test_pmpadec.py <segment dir> <file> ...

The segments come from pas/tests/test_pmpa1 -seg <segment dir>: the decoder
runs with exactly the M the plugin asks for ($3, the byte after the size).
A file without a segment (one pmpa1 does not take) is skipped. zpaq-std
-sat, with libzpaq's JIT, checks every block of real files."""
import concurrent.futures, os, re, shlex, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import zpaqlvm

REPO = os.path.dirname(os.path.dirname(HERE))


def main():
    segdir, files = sys.argv[1], sys.argv[2:]
    inc = open(os.path.join(REPO, 'pas', 'plugin', 'pmpa1zpaql.inc')).read()
    cfg = ''.join(m.replace("''", "'") + '\n' for m in re.findall(r"^    '(.*)'#10", inc, re.M))
    size = int(re.search(r'PMPA1_PCOMP_BYTES = (\d+)', inc).group(1))
    pairs = []
    for f in files:
        s = os.path.join(segdir, os.path.splitext(os.path.basename(f))[0] + '.seg')
        if os.path.exists(s):
            pairs.append((s, f, open(s, 'rb').read()[4]))
    if not pairs:
        sys.exit('no segments')
    with tempfile.TemporaryDirectory() as tmp:
        ph, _, code = zpaqlvm.parse_config(cfg, [0, 0, pairs[0][2]])
        if len(code) != size:
            sys.exit('the program is %d bytes, not %d' % (len(code), size))
        prog, vm = os.path.join(tmp, 'pcomp'), os.path.join(tmp, 'pcomprun')
        open(prog, 'wb').write(bytes(code))
        subprocess.check_call(shlex.split(os.environ.get('CC', 'cc'))
                              + ['-O2', '-o', vm, os.path.join(HERE, 'pcomprun.c')])

        def run(ps):
            args = [x for p in ps for x in p[:2]]
            r = subprocess.run([vm, prog, str(ph), str(max(p[2] for p in ps))] + args,
                               stdout=subprocess.PIPE, universal_newlines=True)
            return r.returncode, r.stdout
        broken = bytearray(open(pairs[0][0], 'rb').read())
        broken[len(broken) // 2] ^= 1
        bad = os.path.join(tmp, 'broken.seg')
        open(bad, 'wb').write(broken)
        with concurrent.futures.ThreadPoolExecutor(min(24, os.cpu_count() or 1)) as ex:
            # big and small files in every block
            order = sorted(pairs, key=lambda p: os.path.getsize(p[1]))
            n = max(1, len(pairs) // 8)
            blocks = [ex.submit(run, order[i::n]) for i in range(n)]
            damaged = ex.submit(run, [(bad,) + pairs[0][1:]])
            each = list(ex.map(run, [[p] for p in pairs]))
        fails = [o or 'the interpreter: exit %d\n' % rc for rc, o in each + [b.result() for b in blocks] if rc]
        if damaged.result()[0] != 1:
            fails.append('a damaged segment came back\n')
    if fails:
        sys.stdout.write(''.join(fails))
        sys.exit('FAIL: %d' % len(fails))
    print('pmpa1 ZPAQL decoder: %d segments back byte for byte, alone and in %d blocks' % (len(pairs), n))


if __name__ == '__main__':
    main()
