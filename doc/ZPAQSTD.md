# PMPA in zpaq-std: the pmpa1 codec

PMPA's plugin for [zpaq-std](https://github.com/YadeWira/zpaq-std) gives it
one codec for its codecs for specific formats (`-sa`, `-sae`, `-sat`):
**pmpa1**, for files of MPEG audio (MP1, MP2, MP3).

Every block pmpa1 writes carries its decoder in ZPAQL, so **any zpaq reads
the archive**: zpaq-std without the plugin, or zpaq 7.15. The plugin is
needed only to write the archive and to read it faster.

## What pmpa1 takes

- MPEG-1, 2 and 2.5 audio, Layers I, II and III, any bitrate (free format
  too), up to 63 MB a file. It is found by its bytes, not by its name: MP3
  inside a WAV or another wrapper is taken if the frames start in the first
  64 KB and are at least half of the file.
- Tags (ID3, APE, Lyrics3) and anything between or after the frames travel
  as bytes.

Cover art is not recompressed in pmpa1: a ZPAQL program does not hold PJA
and PPA too. PMPA's own format (`pmpa a`) and libpmpa (7-Zip) do that, and
also use several threads for one file.

## Files

| File | |
|---|---|
| `codecs/pmpa.so` | Linux |
| `codecs/pmpa.dll` | Windows, 64-bit zpaq-std |
| `codecs/pmpa32.dll` | Windows, 32-bit zpaq-std |
| `codecs/pmpa.dylib` | macOS (in theory: not tested) |

zpaq-std loads them from the `codecs` folder next to its binary.
The name in `-sae:pmpa:pmpa1` is the file's, on 32-bit Windows too: there
write `-sae:pmpa32:pmpa1`, or rename `pmpa32.dll` to `pmpa.dll`.

## Use

```
zpaq-std a music.zpaq music/ -sat:pmpa:pmpa1    # test archive: every block decoded twice
zpaq-std a music.zpaq music/ -sae:pmpa:pmpa1    # normal archive
zpaq-std x music.zpaq                           # with or without the plugin
```

With `-sat`, zpaq-std decodes every block both with the plugin and with its
ZPAQL, and compares them before writing it. A block that does not come back,
or that pmpa1 does not make smaller, goes as `-m` says.

Since PMPA 0.9.3 the plugin's card also recommends a method (`fallback_ma`,
`bzip3:9` first, and `fallback_m`), which zpaq-std uses only with `-rcmd` or
`+rcmd`: for the MPEG audio pmpa1 does not take, for files partly in the
archive already, and for a group that gives no gain. An MP3 of 66,500,000
bytes, over pmpa1's 63 MB, takes 64,653,364 bytes with `-rcmd -m1` and
66,536,382 with `-m1`. zpaq-std shows no file over 64 MB to a codec: a larger
one goes as `-m` says.

## Numbers

zpaq-std 2.24.0, 2026-12-21, whole archives in bytes. The plugin columns are
`-sat:pmpa:pmpa1` with the `-m` named, which the files pmpa1 does not take
use:

| set | files | size | -m1 | -m5 | pmpa1, -m1 | pmpa1, -m5 |
|---|---|---|---|---|---|---|
| MP3 | 16 | 8,686,919 | 8,694,868 | 8,332,999 | 7,262,612 | 7,262,612 |
| MP2 | 27 | 4,833,409 | 4,840,719 | 4,408,955 | 3,616,501 | 3,616,501 |
| 12 MP3 among 51 texts and documents | 63 | 8,227,164 | 4,710,633 | 3,999,626 | 4,281,450 | 3,649,505 |

| speed | |
|---|---|
| Compress (plugin) | about 2.4 MB/s for MP3, 4.7 MB/s for MP2 |
| Extract (plugin) | about 2.9 MB/s for MP3, 4.1 MB/s for MP2 |
| Extract (ZPAQL, libzpaq's JIT) | about 200 to 300 KB/s |

Many nearly equal files are the case against it: PMPA's own 53 test samples
(1.2 MB, variants of the same few sounds and covers) take 893,558 bytes with
pmpa1 and 550,315 without, because each file is coded alone.

The ZPAQL decoder is 33771 bytes. zpaq-std puts several files pmpa1 takes
in one block (one segment each, up to 8 MB) so that the decoder travels
once, and a small file does not pay for it alone. It needs 16 MB for H, and
for M up to twice the size of the file and its segment.

## The stream

```
segment  = original size (u32 LE) + stream
stream   = 1 byte (log2 of the M bytes the decoder needs, $3)
           + the arithmetic coder's bytes
```

The coder is PMPA's stream version 12 ([CODEC.md](CODEC.md)) with three
differences: the whole file is one band; ID3v2 tags are coded as other
bytes; and a run of Layer III frames ends where the length of its
free-format frames changes. The decoder's config is `comp 0 0 22 $3 0`. Its
sources are in `pas/plugin/zpaql/` (a subset of Python), compiled by
`tools/zpaql/gen_pmpadec.py` with zpaqlc (from PJA, MIT) into
`pas/plugin/pmpa1zpaql.inc`.

**pmpa1 is frozen** since PMPA 0.9.2: its stream and its
decoder do not change. A better model is a new codec name, and pmpa1 stays
in the plugin to read what it wrote.

## Building

```
sh pas/plugin/build.sh <out dir>          # -> pmpa.so (pmpa.dll, pmpa.dylib)
python3 tools/zpaql/gen_pmpadec.py        # after changing pas/plugin/zpaql/
python3 tools/zpaql/gen_pmpadec.py --check
```

## Testing

```
test_pmpa1 -seg <dir> tests/mp1/* tests/mp2/* tests/mp3/*       # the stream, round trip
python3 tools/zpaql/test_pmpadec.py <dir> tests/mp1/* ...       # the ZPAQL on those segments
zpaq-std a test.zpaq <files> -sat:pmpa:pmpa1                    # every block, with libzpaq
```
