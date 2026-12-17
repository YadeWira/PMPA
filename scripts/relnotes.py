#!/usr/bin/env python3
# relnotes.py <version> <wiki Releases.md> <asset names file>: a GitHub
# release's notes, from the wiki's Releases section for that version and
# the release's own files (the release workflow runs it after uploading;
# with no section for the version it fails, and the notes stay as they are)
import re, sys
W = 'https://github.com/YadeWira/PMPA/wiki/'
ver, s, assets = sys.argv[1], open(sys.argv[2]).read(), open(sys.argv[3]).read().split()
m = re.search(r'^## \[' + re.escape(ver) + r'\]\([^)]*\) \(([^)]*)\)\n(.*?)(?=^## |\Z)', s, re.S | re.M)
if not m: sys.exit('no section for %s in the wiki' % ver)
body = m.group(2).strip('\n')
# wiki links -> full URLs
body = re.sub(r'\[\[([^]|]+)\|([^]]+)\]\]', lambda x: '[%s](%s%s)' % (x.group(1), W, x.group(2)), body)
body = re.sub(r'\[\[([^]]+)\]\]', lambda x: '[%s](%s%s)' % (x.group(1), W, x.group(1).replace(' ', '-')), body)
# unwrap: GitHub shows every newline of a release body as a line break
out, cur, fence = [], None, False
for ln in body.split('\n'):
    if ln.startswith('```'):
        if cur is not None: out.append(cur); cur = None
        fence = not fence; out.append(ln); continue
    if fence or ln.strip() == '' or ln.startswith('|') or ln.startswith('#'):
        if cur is not None: out.append(cur); cur = None
        out.append(ln); continue
    if re.match(r'\s*([-*]|\d+\.) ', ln):
        if cur is not None: out.append(cur)
        cur = ln.rstrip(); continue
    if cur is None: cur = ln.rstrip()
    else: cur += ' ' + ln.strip()
if cur is not None: out.append(cur)
notes = '\n'.join(out).strip()
P = [('Linux x86-64', 'linux-x86_64', 'tar.gz'), ('Linux x86 (32-bit)', 'linux-x86', 'tar.gz'),
     ('Linux arm64', 'linux-arm64', 'tar.gz'), ('macOS arm64 (Apple silicon)', 'macos-arm64', 'tar.gz'),
     ('Windows x64 (7 and later)', 'windows-x64', 'zip'), ('Windows x86 (XP and later)', 'windows-x86', 'zip')]
lib = any('-lib-' in a for a in assets)
rows = ['| platform | the `pmpa` command |' + (' libpmpa (C library, 7-Zip plugin) |' if lib else ''),
        '|---|---|' + ('---|' if lib else '')]
for name, plat, ext in P:
    c = 'pmpa-%s-%s.%s' % (ver, plat, ext); l = 'pmpa-%s-lib-%s.%s' % (ver, plat, ext)
    if c not in assets and l not in assets: continue
    rows.append('| %s | %s |' % (name, '`%s`' % c if c in assets else '') + (' %s |' % ('`%s`' % l if l in assets else '') if lib else ''))
extra = [x for x in assets if x != 'SHA256SUMS' and not any(x == 'pmpa-%s-%s.%s' % (ver, p, e) or x == 'pmpa-%s-lib-%s.%s' % (ver, p, e) for _, p, e in P)]
if extra: sys.exit('assets not in the table: %s' % extra)
tail = ('CI builds and checks every binary on its own platform (`.github/workflows/release.yml`)'
        + ('; libpmpa is checked with its C test and, on Linux x86-64, through a real 7-Zip' if lib else '')
        + '. `SHA256SUMS` has the checksums. The Linux builds need glibc 2.34 or later. The macOS ones are not signed: run `xattr -d com.apple.quarantine pmpa` after unpacking. More in the wiki: [Installing](%sInstalling), [Releases](%sReleases).' % (W, W))
print(notes + '\n\n### Downloads\n\n' + '\n'.join(rows) + '\n\n' + tail)
