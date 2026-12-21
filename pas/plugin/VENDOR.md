# PMPA: the zpaq-std plugin, codec `pmpa1`

PMPA (https://github.com/YadeWira/PMPA), commit `@COMMIT@`@TAG@. Only the
sources the plugin is built from, made by `tools/zpaqstd_tarball.sh`. MIT
(`LICENSE`); `NOTICE` has the third-party notes (PPA and PJA, MIT, same
author, for cover art, and the deflate libraries PPA brings; PJA's ZPAQL
compiler, MIT). Nothing GPL.

## The codec

One codec, index 0 of `zpaqstd_codecs_v1` (and `zpaqstd_codec_v1`), ABI 1:

| codec | takes | stream | ZPAQL |
|---|---|---|---|
| `pmpa1` | a file of MPEG audio (MPEG-1, 2 and 2.5, Layers I, II and III), up to 63 MB; tags and anything between frames ride as bytes | 1 byte (`$3`, log2 of M), then PMPA's coder: each frame read down to its quantized values and coded with the model of PMPA's own stream version 12, in one band; ID3v2 tags as bytes, no cover recompression | `PMPA1_ZPAQL` (`pas/plugin/pmpa1zpaql.inc`), @PCOMP@ bytes, `comp 0 0 22 $3 0` |

- `query(ZS_QUERY_ZPAQL_ARGS)` gives `$3`, the stream's first byte: log2 of
  M, which holds the segment and then the file (at most 2^27).
  `query(ZS_QUERY_SEGMENTS)` = 1 (the decoder starts afresh after each
  segment), `query(ZS_QUERY_WEIGHT)` = the file's size,
  `query(ZS_QUERY_GROUP_WEIGHT)` = 8 MiB.
- `zpaqstd_detect_v1`: 1 if pmpa1 takes the file (a run of frames starts in
  the first 64 KB after its ID3v2 tags, and frames are at least half of what
  is not such a tag; a free-format run must be most of the file by itself),
  2 for MPEG audio that is too large, 0 for anything else. By the bytes
  only; no global state. Its search is bounded.
- compress() refuses (ZS_ERR_DATA) only an empty or too large input. It does
  not verify: zpaq-std decodes every block.
- The ZPAQL is handed out as `ZS_DATA_ZPAQL_ARGS` only; `ZS_DATA_ZPAQL` is
  NULL.
- `pmpa1` is frozen since PMPA 0.9.2: its stream, what it takes and its ZPAQL
  byte for byte. A change to any is a new codec name; `pmpa1` stays in the
  plugin to read.
- The ZPAQL is compiled from `pas/plugin/zpaql/*.zl` by PJA's zpaqlc (pinned
  copy in `tools/zpaql`, PJA commit `9b20b8d`, opt=3) with
  `tools/zpaql/gen_pmpadec.py`; the `.inc` is committed and PMPA's CI checks
  it is current.
- No library and no C runtime. On Windows it takes its memory from the
  process heap (PJA's `pjaheap.pas`).

## Building

FreePascal 3.2.2 and a C compiler for the same target. From this directory,
one target a call:

```sh
sh pas/plugin/build.sh out                                              # out/pmpa.so
FPC="fpc -Twin64 -Px86_64" CC=x86_64-w64-mingw32-gcc sh pas/plugin/build.sh out   # out/pmpa.dll
FPC="ppc386 -Twin32 -n -Fu<rtl>" CC=i686-w64-mingw32-gcc sh pas/plugin/build.sh out  # out/pmpa32.dll
FPC="ppc386 -n -Fu<rtl>" CC="gcc -m32" sh pas/plugin/build.sh out       # out/pmpa.so, 32 bits
FPC="ppca64 -n -Fu<rtl>" CC=aarch64-linux-gnu-gcc sh pas/plugin/build.sh out      # out/pmpa.so, arm64
```

`FPC` may carry its own options (units, `-n`); `FPCFLAGS` adds more.
zpaq-std loads `codecs/pmpa.so` (`codecs\pmpa.dll`) next to its binary.
The 32-bit one is `pmpa32` in `-sae:pmpa32:pmpa1`, unless renamed.

## Checked

See `doc/ZPAQSTD.md` in PMPA's repository for the numbers. zpaq-std 2.24.0
`-sat:pmpa:pmpa1` (2026-12-21): every block decoded by the plugin and by the
ZPAQL (libzpaq's JIT), and zpaq 7.15 extracting without the plugin, byte for
byte.

## SHA-256 of the files

`SHA256SUMS` beside this file.
