# PMPA

**packMediaPlayer Algorithm**: lossless recompression of **MPEG audio**
(MP1, MP2 and MP3) files, in FreePascal, with the models' hot loops in C
and some x86-64 assembly; no libraries to install (the deflate libraries
PPA uses for the PNG covers are vendored and built in). The successor of
[packMP3](https://github.com/YadeWira/packMP3) and
[packMP2](https://github.com/YadeWira/packMP2): a new codec and format of
its own (it does not read `.pm3` files), smaller and verified before
anything is written.

| Component | Status |
|---|---|
| CI | [![CI][ciBadge]][ciLink] |
| Latest release | [![Release][relBadge]][relLink] |

```sh
pmpa a song.mp3          # -> song.pmpa, about 19% smaller
pmpa x song.pmpa         # -> song.mp3, the same file byte for byte
```

The original comes back **byte for byte**, and nothing is written under an
output's name unless it verified: compressing decompresses the result and
compares it with the input before writing, and extracting checks the size
and the BLAKE3 hash stored in the `.pmpa`.

What a published release wrote opens in every later release, and since
0.9.0 the formats are frozen ([doc/STABILITY.md](doc/STABILITY.md)).

PMPA belongs to a family of recompressors that share that rule: the original
comes back byte for byte, and nothing is written unless it verified.

| Sibling | Formats | Successor of |
|---|---|---|
| [PJA](https://github.com/YadeWira/PJA) | JPEG, JPEG-LS and JPEG 2000 | [packJPG](https://github.com/YadeWira/packJPG) |
| **PMPA** | MPEG audio (MP1, MP2, MP3) | [packMP3](https://github.com/YadeWira/packMP3), [packMP2](https://github.com/YadeWira/packMP2) |
| [PRA](https://github.com/YadeWira/PRA) | raster images (PNM, BMP, TIFF, PSD, HDR, ...) | [packPNM](https://github.com/packjpg/packPNM) |
| [PPA](https://github.com/YadeWira/PPA) | the PNG family (PNG, APNG, MNG, JNG) | [packPNG](https://github.com/YadeWira/packPNG) |
| [PAIA](https://github.com/YadeWira/PAIA) | animated images (GIF, WebP, FLI/FLC, ANI, ...) | (new) |
| [POA](https://github.com/YadeWira/POA) | Ogg (Vorbis, Opus, FLAC, Speex, Theora) | (new) |
| [PDA](https://github.com/YadeWira/PDA) | documents (PDF, Office, OpenDocument, EPUB, CHM, ...) | (new) |
| [PZA](https://github.com/YadeWira/PZA) | deflate streams: zip, gzip, zlib | packZIP |
| [PEA](https://github.com/YadeWira/PEA) | executables (PE, ELF, Mach-O), UPX-packed or not | (new) |
| [PTA](https://github.com/YadeWira/PTA) | GPU block-compressed textures (BC1 to BC5, BC7) | (new) |
| [PM4A](https://github.com/YadeWira/PM4A) | M4A/MP4 audio (ALAC; AAC planned) | (new) |

| Cousin | What it does | Why a cousin |
|---|---|---|
| [PLZO](https://github.com/YadeWira/plzo) | LZO: a compressor (LZO1X) and a recompressor of LZO streams (lzop, kernels and initramfs, squashfs, ...) | a clean-room LZO, byte for byte with LZO 2.10; not a pack* successor |

## What it handles

- **Layer III** (MP3): MPEG-1, 2 and 2.5, every block type and channel
  mode, CBR, VBR, ABR and free format, with or without CRC, the bit
  reservoir; each granule's values decoded and modelled.
- **Layer II** (MP2) and **Layer I** (MP1): MPEG-1 and 2, every allocation
  table, with or without CRC, free format.
- **Tags**: ID3v2, ID3v1, APE and Lyrics3, kept as they are; the JPEG
  covers inside ID3v2 tags recompressed through PJA (since 0.2.0), the PNG
  ones through PPA (since 0.9.0).
- MPEG audio inside WAV, MP4/M4A and MPEG program streams: the frames
  modelled, the container's bytes kept.

Anything else in the file goes through as bytes; a file with no MPEG audio
frame is refused, and `pmpa a` says why ([details][wHandles]).

## Install

Download the command for your platform from the [latest release][relLink]:
Linux (x86-64, x86, arm64; glibc 2.34 or later) or Windows (x64, and x86
from XP on). macOS (Apple silicon) support is theoretical: not tested, and
with no files in the releases since 0.9.4. Each build is tested by CI on its own
platform, the Windows ones on Windows 10 and 7 too (x86 on XP as well),
and a `.pmpa` made on one opens on any other ([installing][wInstall],
[platforms][wPlat]).

```sh
pmpa a *.mp3 --output-dir=packed   # compress many
pmpa x packed/*.pmpa -o restored/  # and back
pmpa list packed/*.pmpa            # sizes and hashes
pmpa selftest                      # check this build on this machine
```

The command's manual is [doc/CLI.md](doc/CLI.md).

## Against other compressors

One file at a time, against the recompressors PMPA follows:
[packMP3](https://github.com/YadeWira/packMP3) 3.0m (which now takes
Layer I and II too) and [packMP2](https://github.com/YadeWira/packMP2)
0.8.5, and against [balrogg](https://github.com/iczelia/balrogg) 1.7.4
(`-20`, its strongest), which recompresses MP3 among other formats; each
tool's latest release, measured on 17/12/2026 (PMPA's sizes checked again
with 0.9.3 on 22/12/2026). Each set's whole output
against its input, every file extracted and compared; a file a tool does
not take, or gives back different, counts at its own size ([how, and the
details][wBench]).

| set | files | size | packMP3 3.0m | packMP2 0.8.5 (zpaq 5) | balrogg 1.7.4 -20 | PMPA 0.9.3 |
|---|---|---|---|---|---|---|
| Layer III (MP3), a public sample corpus | 11 | 24.2 MB | 84.36% | (does not take them) | 81.63% | **81.18%** |
| MP3 with a JPEG cover, from archive.org (the first MB of each) | 55 | 56.9 MB | 82.49% (refuses 4) | (does not take them) | 81.98% | **76.74%** |
| Layer II (MP2), from samples.ffmpeg.org | 53 | 42.9 MB | 80.49% | 77.14% (refuses 2) | (does not take them) | **72.16%** |
| Layer I (MP1), from samples.ffmpeg.org | 3 | 1.1 MB | 62.58% | 59.02% | (does not take them) | **51.58%** |

Speed, measured again on 22/12/2026 with PMPA 0.9.3 and the same releases
of the others, all in one session (two Xeon E5-2697A v4, with other work
running; "8 at once": `pmpa -th 8`, the others 8 processes). The best of
three rounds:

| | packMP3 3.0m, Layer III set | balrogg 1.7.4 -20, Layer III set | PMPA 0.9.3, Layer III set | packMP3 3.0m, Layer II set | packMP2 0.8.5 (zpaq 5), Layer II set | PMPA 0.9.3, Layer II set |
|---|---|---|---|---|---|---|
| compress, 1 thread | **9.0 s** | 20.9 s | 48.1 s | **34.3 s** | 162.8 s | 58.2 s |
| decompress, 1 thread | **10.0 s** | 21.2 s | 22.7 s | 38.2 s | 161.7 s | **29.5 s** |
| compress, 8 at once | **2.7 s** | 5.6 s | 7.9 s | **6.7 s** | 30.7 s | 7.8 s |
| decompress, 8 at once | **2.8 s** | 5.8 s | 3.8 s | 7.2 s | 30.3 s | **4.0 s** |

PMPA is the smallest on every set. Every tool gave back every file it took
byte for byte this time (packMP2 0.8 and packMP3 3.0f did not: [the
details][wBench]). balrogg comes closest on Layer III (82.60% at its
default `-8`), takes no Layer I or II, and on covers loses to PMPA's
recompressing them through PJA. The price of PMPA's model is time:
on one thread balrogg compresses MP3 about 2.3 times as fast, packMP3
about 5.3 times; on Layer II packMP3 compresses about 1.7 times as fast and PMPA
extracts faster, and packMP2 with zpaq is slower than both. PMPA checks
every file it writes by extracting it, which is part of its time; packMP3
does it only with `-ver`, packMP2 only in its `x` pipe with `--verify`.

## Safe by design

PMPA's first rule is that the original comes back byte for byte, or nothing
is written. Measured against packMP3 3.0f and packMP2 0.8 on the same 20
files (14 MP3, 6 MP2 and MP1; packMP2 takes only the latter) and the same
damage, PJA's method ([how][wSafe]):

| | PMPA | packMP3 | packMP2 |
|---|---|---|---|
| single-bit flips in the compressed file: a wrong file given back without an error | **0** of 4,000 | 1,581 of 3,600 (it exits 0 whatever happens) | 0 of 1,200 |
| stores a hash of the original | **yes** (BLAKE3) | no | no |
| checks its output before writing it, by default | **yes** | no | no |
| fuzzed inputs taken that do not come back | **0** of 948 | 58 of 810 | 159 of 261 |
| disk full: a truncated file under the output's name | **no** (an old file is kept) | no (but an old file is lost with `-o`) | yes (and exit 0) |
| writes through a symbolic link at the output's name | **no** | yes | yes |
| killed while writing: a partial file under the output's name | **no** | yes | yes |
| written promise that its files keep opening | **yes** ([STABILITY](doc/STABILITY.md)) | within a main version | no |

It is design, not luck: a stored hash and size, a decode-and-compare before
writing, a temporary that takes the output's name only when it is complete
and on the disk (and is deleted on Ctrl-C), and a clean refusal of anything
it does not understand. packMP3 exits 0 whatever happens, so a script
cannot tell its failures. What PMPA does not do: repair a damaged `.pmpa`
(keep backups, or use an archiver with recovery records) or authenticate it
(the hash catches accidents, not tampering).

## Against archivers

Here PMPA is the command, one `.pmpa` a file, and the same `.pmpa` files
put in a 7-Zip archive (its 7-Zip plugin is below), against
the archivers alone: 7-Zip 25.01 `-mx9`, zpaq-std 2.7.2 `-m5` and `-m1`,
and zstd 1.5.7 `-19` over a tar. One archive per set, 8 threads; every file
extracted and compared. Size, then the time to write / extract (PMPA's:
0.9.3 on 22/12/2026, the best of three rounds):

| set | PMPA | PMPA, then 7-Zip | 7-Zip | zpaq-std -m5 | zpaq-std -m1 | tar + zstd -19 |
|---|---|---|---|---|---|---|
| corpus: every MPEG audio file (24, 31.4 MB) | **80.54%**, 9.6 / 4.8 s | 80.55%, 11.4 / 5.0 s | 95.72%, 2.9 / 0.9 s | 93.55%, 136.7 / 140.9 s | 97.90%, 0.6 / 0.4 s | 95.44%, 6.7 / 0.0 s |
| MP3 with a cover (55, 56.9 MB) | **76.74%**, 15.2 / 6.4 s | 76.75%, 17.8 / 6.8 s | 95.01%, 5.8 / 1.4 s | 93.30%, 255.6 / 270.6 s | 96.14%, 0.7 / 0.5 s | 94.70%, 8.5 / 0.1 s |
| MP2 and MP1 from samples.ffmpeg.org (56, 43.9 MB) | 71.66%, 8.1 / 3.9 s | **68.22%**, 10.2 / 3.9 s | 87.35%, 5.1 / 1.3 s | 83.60%, 188.8 / 191.4 s | 94.12%, 0.4 / 0.2 s | 89.58%, 8.3 / 0.1 s |

MPEG audio is already compressed: the archivers save 2 to 16%, PMPA 19 to
28%. 7-Zip after PMPA gains nothing on the MP3 sets and 3.4 points on the
MP2 one. zpaq-std's strongest method comes closest, and is the slowest.

## In 7-Zip and zpaq-std

**7-Zip** and [7-Zip-zstd](https://github.com/mcmilk/7-Zip-zstd) (since
0.5.0): put `libpmpa`'s `pmpa.dll` (or `pmpa.so`; in each release, x64 for
64-bit 7-Zip, x86 for 32-bit) in the `Codecs` folder next to 7-Zip, and

```sh
7z a -m0=PMPA -m1=LZMA2 music.7z music/      # 7-Zip-zstd: -m1=zstd
```

(in 7-Zip's window: **Parameters** `0=PMPA 1=LZMA2`). PMPA goes first in
the chain as a filter: it recompresses the runs of MPEG audio frames in
the solid block, tags included, and passes every other byte on. Extracting
needs the plugin too. On the three sets above: 80.57%, 76.75% and 69.19%,
where 7-Zip alone makes 95.72%, 95.01% and 87.35% ([details][wLib]).

**With PJA's plugin too** (folders of MP3 and JPEG, or PDFs full of JPEG):
`-m0=PMPA -m1=PJA -m2=LZMA2`, or PJA first: since PMPA 0.7.0 and PJA
0.9.17 the order does not matter, as each passes the other's files on
uncut. On a set of 13 MP3 and a PDF of 95 JPEG (79.5 MB): 53.50 MB either
way (before, 57.8 MB with PMPA first and 54.2 MB with PJA first). With an
older plugin on either side, put PJA first.

**[zpaq-std](https://github.com/YadeWira/zpaq-std)**: the plugin's codec
`pmpa1` recompresses the MPEG audio files of an archive (`-sae:pmpa:pmpa1`),
and every block carries its decoder in ZPAQL, so any zpaq extracts them
without the plugin ([doc/ZPAQSTD.md](doc/ZPAQSTD.md),
[zpaq-std plugin][wPlugin]).

## Reporting a bug

```sh
pmpa report song.mp3 -o report.txt   # what happened, on which machine
```

It writes a plain-text report (PMPA's build, the system, the command line,
and the file's size, hash and structure, but no audio, no tag contents and
no folder names) and prints a link that opens a [new issue][issues] with it
filled in. `--with-file` puts a copy of the file beside it, to attach if
you choose to ([details][wBugs],
[doc/CLI.md](doc/CLI.md#checking-and-reporting)).

## More

The [wiki][wiki] has the rest: [benchmarks][wBench], [safety and
robustness][wSafe], [building and testing][wBuild], [how it works][wHow],
the [source layout][wLayout], [FreePascal pitfalls][wFpc], the [release
history][wRel] and the [FAQ][wFaq]. The codec's full notes are in
[doc/CODEC.md](doc/CODEC.md), the file format in
[doc/FORMAT.md](doc/FORMAT.md), what does not change in
[doc/STABILITY.md](doc/STABILITY.md).

## Building

FreePascal 3.2 and a C compiler (gcc or clang):

```sh
pas/build_c.sh build/c                       # the C part (PMPA's, the vendored PPA's and PJA's)
fpc -O3 -dPMPA_FAST -dPPA_FAST -dPJA_FAST -Fupas -Fipas -Fuvendor/ppa/pas -Fivendor/ppa/pas -Fuvendor/ppa/vendor/pja/pas -Fivendor/ppa/vendor/pja/pas \
    -Fobuild/c -FUbuild -opmpa pas/pmpacli.pas   # the command
./run_tests.sh                               # every test
```

## License

MIT, see `LICENSE`. The album covers' codecs are PPA (PNG) and PJA (JPEG),
vendored in `vendor/ppa` (PJA in `vendor/ppa/vendor/pja`); see `NOTICE` for
those and other credits.

[ciBadge]: https://github.com/YadeWira/PMPA/actions/workflows/ci.yml/badge.svg?branch=main "Continuous Integration"
[ciLink]: https://github.com/YadeWira/PMPA/actions/workflows/ci.yml
[relBadge]: https://img.shields.io/github/v/release/YadeWira/PMPA "Latest release"
[relLink]: https://github.com/YadeWira/PMPA/releases/latest
[wiki]: https://github.com/YadeWira/PMPA/wiki
[wBench]: https://github.com/YadeWira/PMPA/wiki/Benchmarks
[wSafe]: https://github.com/YadeWira/PMPA/wiki/Safety-and-robustness
[wHandles]: https://github.com/YadeWira/PMPA/wiki/What-PMPA-handles
[wInstall]: https://github.com/YadeWira/PMPA/wiki/Installing
[wPlat]: https://github.com/YadeWira/PMPA/wiki/Platforms
[wLib]: https://github.com/YadeWira/PMPA/wiki/Library-and-7-Zip
[wPlugin]: https://github.com/YadeWira/PMPA/wiki/The-zpaq-std-plugin
[wBuild]: https://github.com/YadeWira/PMPA/wiki/Building
[wHow]: https://github.com/YadeWira/PMPA/wiki/How-it-works
[wLayout]: https://github.com/YadeWira/PMPA/wiki/Source-layout
[wFpc]: https://github.com/YadeWira/PMPA/wiki/FreePascal-pitfalls
[wRel]: https://github.com/YadeWira/PMPA/wiki/Releases
[wBugs]: https://github.com/YadeWira/PMPA/wiki/Reporting-bugs
[wFaq]: https://github.com/YadeWira/PMPA/wiki/FAQ
[issues]: https://github.com/YadeWira/PMPA/issues
