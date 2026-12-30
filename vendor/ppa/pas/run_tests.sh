#!/bin/bash
# The codec test suite (doc/CODEC.md), layer by layer.
#
#   pas/run_tests.sh                          what is in the repo
#   PNG_CORPUS=dir1:dir2 pas/run_tests.sh     plus the round trip over those directories
#   PREFLATE_CORPUS=dir pas/run_tests.sh      ppapreflate on the preflate corpus (tools/preflate):
#                                             default /mnt/IA_LAB/agentes/ppa/preflate/corpus when there
#
# Each test demands its own minimum count: one that runs zero cells is not green.
set -euo pipefail
FPC=${FPC:-fpc}
PAS=$(cd "$(dirname "$0")" && pwd); PPA=$(dirname "$PAS"); OUT=${PAS_OUT:-$PAS/build/tests}
mkdir -p "$OUT" "$OUT/cli"

echo "== source guards"
python3 "$PAS/collisions.py" "$PAS"
# the 7-Zip plugin's module version is the command's (0.9.4 -> 0.94)
V=$(sed -n "s/^  VERSION = '\(.*\)';/\1/p" "$PAS/ppasysinfo.pas")
MV=$(echo "$V" | awk -F. '{print $2*10+$3}'); MM=$(echo "$V" | cut -d. -f1)
grep -q "(${MM}u << 16) | ${MV}u;" "$PAS/lib/ppa7z.c" || { echo "FAIL: ppa7z.c's module version is not $V"; exit 1; }
# libppa's test knows the newest codec stream version (what is above it: a newer PPA's)
SV=$(sed -n "s/^  STREAM_VERSION = \([0-9]*\);/\1/p" "$PAS/ppacodec.pas")
grep -q "^#define STREAM_VERSION $SV\$" "$PAS/lib/test_lib.c" || { echo "FAIL: test_lib.c's STREAM_VERSION is not $SV"; exit 1; }

echo "== build"
# the C part (CC: the platform's C compiler)
sh "$PAS/build_c.sh" "$OUT/c"
for prog in test_png test_png_corrupt test_deflate test_deflate_corrupt test_zlib test_preflate test_pixels test_arith measure_model measure_fast measure_static test_blake3 test_codec test_format; do
  $FPC -O2 -g -gl -Fu"$PAS" -Fi"$PAS" -Fu"$PPA/vendor/pja/pas" -Fi"$PPA/vendor/pja/pas" -Fo"$OUT/c" -FU"$OUT" -FE"$OUT" "$PAS/tests/$prog.pas" > "$OUT/fpc.log" 2>&1 \
    || { cat "$OUT/fpc.log"; exit 1; }
done

echo "== layer 1: file <-> chunks and image streams"
"$OUT/test_png" "$PPA/tests/png" 14 | tail -1
# every bit of the first 512 bytes and every cut: no exception, the same bytes back
"$OUT/test_png_corrupt" "$PPA/tests/png" 512 | tail -1
IFS=: read -ra dirs <<< "${PNG_CORPUS:-}"
for d in "${dirs[@]}"; do "$OUT/test_png" "$d" 1 | tail -1; done

echo "== layer 2a: zlib stream <-> its bytes and its encoder's choices"
"$OUT/test_deflate" "$PPA/tests/png" 16 | tail -1
PPA_NOC=1 "$OUT/test_deflate" "$PPA/tests/png" 16 | tail -1
# what it decodes are the bytes zlib decodes
rm -rf "$OUT/zdump"; mkdir -p "$OUT/zdump"
"$OUT/test_deflate" "$PPA/tests/png" 1 -dump "$OUT/zdump" > "$OUT/zdump/list"
python3 "$PPA/tests/zcheck.py" "$OUT/zdump"
# every bit of the first 256 bytes of each stream and every cut: decoded or not, never different
"$OUT/test_deflate_corrupt" "$PPA/tests/png" 256 | tail -1
for d in "${dirs[@]}"; do
  "$OUT/test_deflate" "$d" 1 | tail -1
  rm -rf "$OUT/zdump"; mkdir -p "$OUT/zdump"
  "$OUT/test_deflate" "$d" 1 -dump "$OUT/zdump" > "$OUT/zdump/list"
  python3 "$PPA/tests/zcheck.py" "$OUT/zdump"
done

echo "== layer 2b: zlib's choices predicted"
"$OUT/test_zlib" "$PPA/tests/png" | tail -1
"$OUT/test_zlib" "$PPA/tests/png" | grep -q '16 told by their zlib parameters'

echo "== layer 2: one deflate stream <-> its bytes and its recipe (ppapreflate)"
# every stream kind 0 and back the same (on 1 and 4 threads), Compress's
# maxVersion, and the crafted streams (zlib's flows in each version
# included: kind 1) and damaged recipes; the C and Pascal code give the same
# recipes (the digest of their bytes). -flips: every field of a stream's
# blocks changed in turn, each still rebuilt (kind 3), and damaged kind-3
# recipes; -diffc: each kind-3 recipe made and rebuilt by the other code too
"$OUT/test_preflate" "$PPA/tests/png" 16 -all0 -codec -flips -diffc | tee "$OUT/pf_c.txt" | tail -1
PPA_NOC=1 "$OUT/test_preflate" "$PPA/tests/png" 16 -all0 -flips -diffc | tee "$OUT/pf_pas.txt" | tail -1
same_recipes() {
  [ "$(grep '^recipes ' "$1")" = "$(grep '^recipes ' "$2")" ] \
    || { echo "FAIL: the C and Pascal code give different recipes ($1, $2)"; exit 1; }
}
same_recipes "$OUT/pf_c.txt" "$OUT/pf_pas.txt"
# the golden vectors (tests/recipes, tools/preflate/mkgolden.py): each
# committed recipe gives its stream back, C and Pascal (.github/test.sh: on
# every platform, 32 and 64 bits)
"$OUT/test_preflate" "$PPA/tests/recipes" 98 -golden | tail -1
PPA_NOC=1 "$OUT/test_preflate" "$PPA/tests/recipes" 98 -golden | tail -1
# codec stream versions 3 to 7 (tests/png3: images other encoders wrote),
# with maxVersion 6 (by default a file with an image of the slow model is
# version 7): 2 of the 7 files are written in version 3, 1 (oxipng's:
# libdeflate) in version 4, 1 (zopflipng's) in version 5, 1 (oxipng
# --zopfli's: the Rust port) in version 6, each back, and in versions 2 to
# 5 too; zopfli tried up to 64 KiB, as the default level does
"$OUT/test_preflate" "$PPA/tests/png3" 8 -none0 -all013 -codec -minv3 2 -minv4 1 -minv5 1 -minv6 1 -zop 65536 | tail -1
PF_CORPUS=${PREFLATE_CORPUS-/mnt/IA_LAB/agentes/ppa/preflate/corpus}
if [ -d "$PF_CORPUS/png-zlib" ]; then
  # the regression set: all 392 streams kind 0; zlib alone does not write the
  # 24 others (ipad.png is zlib with a full flush, the 6 spider images zlib
  # built with TOO_FAR 32767: kind 1; the 12 miniz 1.x images and the 5
  # oxipng ones (libdeflate, codec stream version 4) kind 2, the same from
  # the C and the Pascal code)
  "$OUT/test_preflate" "$PF_CORPUS/png-zlib" 392 -all0 | tail -1
  "$OUT/test_preflate" "$PF_CORPUS/png-nonzlib" 24 -none0 -min1 7 -min2 17 -all013 -diffc -codec -minv3 16 -minv4 5 | tail -1
fi
if [ -d "$PF_CORPUS/hostile" ]; then
  # kind 3 (M3a): every stream that inflates has a recipe; the others are
  # refused cleanly (zeros64m.ldf12, libdeflate's, is kind 2 since M6)
  "$OUT/test_preflate" "$PF_CORPUS/hostile" 18 -all013 -min3 6 -min2 1 -diffc | tail -1
fi
if [ -d "$PF_CORPUS/zflow" ]; then
  # kind 1 (M2): zlib's flushes and deflateParams. zlib 1.3.1, 1.2.5 and 1.2.3,
  # all but the 3 streams of 1.2.3's own RLE (not emulated: kind 3); the text ones
  # through the Pascal code too, the same recipes
  "$OUT/test_preflate" "$PF_CORPUS/zflow" 129 -minok 129 -all013 | tail -1
  "$OUT/test_preflate" "$PF_CORPUS/zflow" 43 -minok 42 -only text. > "$OUT/pfz_c.txt"; tail -1 "$OUT/pfz_c.txt"
  PPA_NOC=1 "$OUT/test_preflate" "$PF_CORPUS/zflow" 43 -minok 42 -only text. > "$OUT/pfz_pas.txt"; tail -1 "$OUT/pfz_pas.txt"
  same_recipes "$OUT/pfz_c.txt" "$OUT/pfz_pas.txt"
  # every PNG zlib wrote with flushes or parameter changes (zfl): kind 1
  "$OUT/test_preflate" "$PF_CORPUS/png-synth" 288 -all01 -min1 288 -only .zfl- | tail -1
  # every PNG miniz 1.14 and 3.x wrote (levels 1, 6, 9, 10): kind 2 (M5)
  "$OUT/test_preflate" "$PF_CORPUS/png-synth" 55 -min2 55 -only .miniz | tail -1
  # every PNG libdeflate 1.23 wrote (levels 1, 6, 9, 12) and oxipng -o2
  # (libdeflate's 11): kind 2's libdeflate (M6), but for s33's noise (stored
  # blocks only, over 64 KB: libdeflate is not tried; kind 3) and one oxipng
  # stream zlib's parameters give (kind 0)
  "$OUT/test_preflate" "$PF_CORPUS/png-synth" 51 -min2 49 -all013 -only .libdeflate- | tail -1
  "$OUT/test_preflate" "$PF_CORPUS/png-synth" 34 -min2 32 -all013 -only .oxipng-o2. | tail -1
  # every PNG zopflipng wrote (15 iterations, 5 over 200,000 bytes), zopfli
  # tried up to 64 KiB as the default level does: those 8 kind 2's zopfli (M9)
  "$OUT/test_preflate" "$PF_CORPUS/png-synth" 34 -min2 8 -all013 -only .zopflipng. -zop 65536 | tail -1
  # every PNG oxipng -o2 --zopfli wrote (the Rust port of zopfli), zopfli
  # tried up to 64 KiB: those 9 kind 2 (one, s23, its variant 1)
  "$OUT/test_preflate" "$PF_CORPUS/png-synth" 34 -min2 9 -all013 -only .oxipng-o2-zopfli. -zop 65536 | tail -1
  # the PDA sample: at least the 568 streams the census's zlib with flushes
  # rebuilt kind 0 or 1 (595), all 742 with a recipe (one miniz's, two
  # libdeflate's and 31 zlib-ng's kind 2, kind 3 the rest)
  "$OUT/test_preflate" "$PF_CORPUS/pda" 742 -minok 742 -all013 -min2 34 -min3 113 -diffc | tail -1
  # every PNG the study's zlib-ng 2.3.3 wrote (python-zlib-ng, levels 1, 6
  # and 9): 35 kind 2's zlib-ng (M7; the other 5 zlib's, kinds 0 and 1)
  "$OUT/test_preflate" "$PF_CORPUS/png-synth" 40 -min2 35 -all013 -only .zlibng- -nocrafted | tail -1
fi
if [ -d "$PF_CORPUS/raw" ]; then
  # bare deflate of the study's samples by 33 encoder settings: all with a
  # recipe (miniz's 12, libdeflate's 48 and zlib-ng's 9: kind 2)
  "$OUT/test_preflate" "$PF_CORPUS/raw" 101 -all013 -min2 69 -min3 15 | tail -1
fi

echo "== layer 3: filtered lines <-> each line's filter and the image's bytes"
"$OUT/test_pixels" "$PPA/tests/png" 16 | tail -1
PPA_NOC=1 "$OUT/test_pixels" "$PPA/tests/png" 16 | tail -1
# what it unfilters are the pixels ImageMagick decodes
rm -rf "$OUT/pxdump"; mkdir -p "$OUT/pxdump"
"$OUT/test_pixels" "$PPA/tests/png" 1 -dump "$OUT/pxdump" > "$OUT/pxdump/list"
python3 "$PPA/tests/pxcheck.py" "$OUT/pxdump"
for d in "${dirs[@]}"; do
  "$OUT/test_pixels" "$d" 1 | tail -1
  rm -rf "$OUT/pxdump"; mkdir -p "$OUT/pxdump"
  "$OUT/test_pixels" "$d" 1 -dump "$OUT/pxdump" > "$OUT/pxdump/list"
  python3 "$PPA/tests/pxcheck.py" "$OUT/pxdump"
done

echo "== layer 4: arithmetic coder"
"$OUT/test_arith" | tail -1

echo "== layer 5: the model (every image coded and decoded back)"
"$OUT/measure_model" "$PPA/tests/png" | tail -1 | tee "$OUT/model_c.txt"
# the Pascal pixel loop gives the same streams as the C one
PPA_NOC=1 "$OUT/measure_model" "$PPA/tests/png" | tail -1 > "$OUT/model_pas.txt"
[ "$(sed 's/, [0-9.]* s,/,/' "$OUT/model_c.txt")" = "$(sed 's/, [0-9.]* s,/,/' "$OUT/model_pas.txt")" ] \
  || { echo "FAIL: the C and Pascal pixel loops give different streams"; cat "$OUT/model_pas.txt"; exit 1; }
# and its SSE2 copy the same as its SSE4.1 one (x86-64, where the processor has it)
PPA_NOSSE41=1 "$OUT/measure_model" "$PPA/tests/png" | tail -1 > "$OUT/model_sse2.txt"
[ "$(sed 's/, [0-9.]* s,/,/' "$OUT/model_c.txt")" = "$(sed 's/, [0-9.]* s,/,/' "$OUT/model_sse2.txt")" ] \
  || { echo "FAIL: the SSE2 and SSE4.1 pixel loops give different streams"; cat "$OUT/model_sse2.txt"; exit 1; }
# the fast model (ppafast): every 8-bit image back, the same streams from C and Pascal
"$OUT/measure_fast" "$PPA/tests/png" | tail -1 | tee "$OUT/fast_c.txt"
PPA_NOC=1 "$OUT/measure_fast" "$PPA/tests/png" | tail -1 > "$OUT/fast_pas.txt"
[ "$(sed 's/, encode .*, \([0-9]* failures\)/, \1/' "$OUT/fast_c.txt")" = "$(sed 's/, encode .*, \([0-9]* failures\)/, \1/' "$OUT/fast_pas.txt")" ] \
  || { echo "FAIL: the C and Pascal fast models give different streams"; cat "$OUT/fast_pas.txt"; exit 1; }
for d in "${dirs[@]}"; do "$OUT/measure_fast" "$d" | tail -1; done
# the static model (ppastatic): the same, C and Pascal
"$OUT/measure_static" "$PPA/tests/png" | tail -1 | tee "$OUT/static_c.txt"
PPA_NOC=1 "$OUT/measure_static" "$PPA/tests/png" | tail -1 > "$OUT/static_pas.txt"
[ "$(sed 's/, encode .*, \([0-9]* failures\)/, \1/' "$OUT/static_c.txt")" = "$(sed 's/, encode .*, \([0-9]* failures\)/, \1/' "$OUT/static_pas.txt")" ] \
  || { echo "FAIL: the C and Pascal static models give different streams"; cat "$OUT/static_pas.txt"; exit 1; }
for d in "${dirs[@]}"; do "$OUT/measure_static" "$d" | tail -1; done
# the Adam7 model (CodeImageAdam): every interlaced sample back (tests/adam7: each
# colour type of 8 and 16 bits, sizes with empty passes), the same streams from C and Pascal
"$OUT/measure_model" "$PPA/tests/adam7" -a | tail -1 | tee "$OUT/adam_c.txt"
grep -q '^11 images:.* 0 failures' "$OUT/adam_c.txt" || { echo "FAIL: the Adam7 model did not code the 11 samples"; exit 1; }
PPA_NOC=1 "$OUT/measure_model" "$PPA/tests/adam7" -a | tail -1 > "$OUT/adam_pas.txt"
[ "$(sed 's/, [0-9.]* s,/,/' "$OUT/adam_c.txt")" = "$(sed 's/, [0-9.]* s,/,/' "$OUT/adam_pas.txt")" ] \
  || { echo "FAIL: the C and Pascal Adam7 models give different streams"; cat "$OUT/adam_pas.txt"; exit 1; }
PPA_NOSSE41=1 "$OUT/measure_model" "$PPA/tests/adam7" -a | tail -1 > "$OUT/adam_sse2.txt"
[ "$(sed 's/, [0-9.]* s,/,/' "$OUT/adam_c.txt")" = "$(sed 's/, [0-9.]* s,/,/' "$OUT/adam_sse2.txt")" ] \
  || { echo "FAIL: the SSE2 and SSE4.1 Adam7 models give different streams"; cat "$OUT/adam_sse2.txt"; exit 1; }

echo "== layer 6: the codec (every file compressed, verified, decompressed)"
"$OUT/test_codec" "$PPA/tests/png" 14 | tail -1
# codec stream version 3: images other encoders wrote (tests/png3)
"$OUT/test_codec" "$PPA/tests/png3" 8 | tail -1
PPA_TEST_BAND_BYTES=4096 PPA_TEST_BANDS_REVERSE=1 PPA_TEST_THREADS=4 "$OUT/test_codec" "$PPA/tests/png3" 8 | tail -1
# bands: 4 KB ones, so that the samples have several, decoded last first
PPA_TEST_BAND_BYTES=4096 PPA_TEST_BANDS_REVERSE=1 "$OUT/test_codec" "$PPA/tests/png" 14 | tail -1
# --max (-5): every image with the slow model
PPA_TEST_MAX=1 "$OUT/test_codec" "$PPA/tests/png" 14 | tail -1
# --fast (-1): no image with the slow model that the fast or the static one takes;
# -2: the same on a smaller sample; -4: the slow model where it gains less
PPA_TEST_LEVEL=2 "$OUT/test_codec" "$PPA/tests/png" 14 | tail -1
PPA_TEST_LEVEL=2 "$OUT/test_codec" "$PPA/tests/png3" 8 | tail -1
PPA_TEST_LEVEL=1 "$OUT/test_codec" "$PPA/tests/png" 14 | tail -1
PPA_TEST_LEVEL=1 "$OUT/test_codec" "$PPA/tests/png3" 8 | tail -1
PPA_TEST_LEVEL=4 "$OUT/test_codec" "$PPA/tests/png" 14 | tail -1
# each deflate stream rebuilt in segments on 4 threads (ppazlib's ParallelSlow), the small samples too
PPA_TEST_PAR_BYTES=512 PPA_TEST_THREADS=4 "$OUT/test_codec" "$PPA/tests/png" 14 | tail -1
PPA_TEST_MAX=1 PPA_TEST_BAND_BYTES=4096 PPA_TEST_BANDS_REVERSE=1 "$OUT/test_codec" "$PPA/tests/png" 14 | tail -1
# interlaced images (tests/adam7): the default, --max (the Adam7 model where it takes
# the image), --fast (never), and every one with it
"$OUT/test_codec" "$PPA/tests/adam7" 11 | tail -1
PPA_TEST_MAX=1 "$OUT/test_codec" "$PPA/tests/adam7" 11 | tail -1
PPA_TEST_LEVEL=2 "$OUT/test_codec" "$PPA/tests/adam7" 11 | tail -1
PPA_TEST_LEVEL=1 "$OUT/test_codec" "$PPA/tests/adam7" 11 | tail -1
PPA_TEST_MODEL=adam "$OUT/test_codec" "$PPA/tests/adam7" 11 | tail -1
# palettes of more than 16 colours (tests/pal): their PLTE as differences (stream version 9)
"$OUT/test_codec" "$PPA/tests/pal" 2 | tail -1
PPA_TEST_LEVEL=1 "$OUT/test_codec" "$PPA/tests/pal" 2 | tail -1
PPA_TEST_MAX=1 "$OUT/test_codec" "$PPA/tests/pal" 2 | tail -1
for d in "${dirs[@]}"; do "$OUT/test_codec" "$d" 1 | tail -1; done

echo "== layer 7: the .ppa file and the command"
"$OUT/test_blake3" "$PAS/tests/kat.txt" | tail -1
"$OUT/test_format" "$PPA/tests/png" | tail -1
# the same damaged files through the release build (range checks off)
mkdir -p "$OUT/fu"
$FPC -O3 -dPPA_FAST -dPJA_FAST -Fu"$PAS" -Fi"$PAS" -Fu"$PPA/vendor/pja/pas" -Fi"$PPA/vendor/pja/pas" -Fo"$OUT/c" -FU"$OUT/fu" -o"$OUT/test_format_fast" "$PAS/tests/test_format.pas" > "$OUT/fpc.log" 2>&1 \
  || { cat "$OUT/fpc.log"; exit 1; }
"$OUT/test_format_fast" "$PPA/tests/png" > "$OUT/damaged.txt" 2>&1 || { cat "$OUT/damaged.txt"; exit 1; }
tail -1 "$OUT/damaged.txt"; grep -q ', 0 failures' "$OUT/damaged.txt"
"$OUT/test_format_fast" "$PPA/tests/png3" > "$OUT/damaged3.txt" 2>&1 || { cat "$OUT/damaged3.txt"; exit 1; }
tail -1 "$OUT/damaged3.txt"; grep -q ', 0 failures' "$OUT/damaged3.txt"
# the Adam7 model's decoder on damaged streams (tests/adam7, each sample with it)
PPA_TEST_MODEL=adam "$OUT/test_format_fast" "$PPA/tests/adam7" > "$OUT/damaged7.txt" 2>&1 || { cat "$OUT/damaged7.txt"; exit 1; }
tail -1 "$OUT/damaged7.txt"; grep -q ', 0 failures' "$OUT/damaged7.txt"
# the palettes' differences (stream version 9) on damaged streams
"$OUT/test_format_fast" "$PPA/tests/pal" > "$OUT/damaged9.txt" 2>&1 || { cat "$OUT/damaged9.txt"; exit 1; }
tail -1 "$OUT/damaged9.txt"; grep -q ', 0 failures' "$OUT/damaged9.txt"
$FPC -O3 -dPPA_FAST -dPJA_FAST -Fu"$PAS" -Fi"$PAS" -Fu"$PPA/vendor/pja/pas" -Fi"$PPA/vendor/pja/pas" -Fo"$OUT/c" -FU"$OUT/cli" -o"$OUT/ppa" "$PAS/ppacli.pas" > "$OUT/fpc.log" 2>&1 \
  || { cat "$OUT/fpc.log"; exit 1; }
(cd "$PPA" && sh pas/tests/cli.sh "$OUT/ppa" "$OUT/clitest")
# the slow model's budget of tables at its least (PPA_TEST_TABLES_MB=1: one
# band's tables at a time, the other threads waiting): the same .ppa as
# without it, and every file back, on 4 threads
rm -rf "$OUT/budget"; mkdir -p "$OUT/budget/a" "$OUT/budget/b" "$OUT/budget/x"
"$OUT/ppa" a -3 -q -th 4 -o "$OUT/budget/a/" "$PPA"/tests/png/* > /dev/null 2>&1 || true
PPA_TEST_TABLES_MB=1 "$OUT/ppa" a -3 -q -th 4 -o "$OUT/budget/b/" "$PPA"/tests/png/* > /dev/null 2>&1 || true
diff -r "$OUT/budget/a" "$OUT/budget/b"
PPA_TEST_TABLES_MB=1 "$OUT/ppa" x -q -th 4 -o "$OUT/budget/x/" "$OUT/budget/b/"*.ppa
nb=0
for f in "$OUT/budget/b/"*.ppa; do
  n=$(basename "$f" .ppa); o=$(ls "$PPA/tests/png/$n".* | head -1)
  cmp -s "$o" "$OUT/budget/x/$(basename "$o")" || { echo "budget: $n not back"; exit 1; }
  nb=$((nb + 1))
done
echo "budget of tables at 1 MiB, 4 threads: $nb files, the same .ppa, every one back"
# tests/pal: written as stream version 9 (PAL_VERSION) at every level, and back;
# tests/png's 16-colour palette stays an older version (nothing to gain)
rm -rf "$OUT/pal"; mkdir -p "$OUT/pal/x"
for lv in 1 3 5; do
  "$OUT/ppa" a -$lv -q -f -o "$OUT/pal/" "$PPA"/tests/pal/*.png "$PPA/tests/png/palette.png"
  "$OUT/ppa" x -q -f -o "$OUT/pal/x/" "$OUT/pal/"*.ppa
  for f in "$PPA"/tests/pal/*.png "$PPA/tests/png/palette.png"; do
    b=$(basename "$f" .png)
    cmp -s "$f" "$OUT/pal/x/$b.png" || { echo "pal: $b not back at -$lv"; exit 1; }
    v=$("$OUT/ppa" info "$OUT/pal/$b.ppa" | sed -n 's/.*stream_version: //p')
    case $b in palette) [ "$v" -lt 9 ] ;; *) [ "$v" = 9 ] ;; esac || { echo "pal: $b at -$lv is stream version $v"; exit 1; }
  done
done
echo "palettes: tests/pal as stream version 9 at -1, -3 and -5, palette.png (16 colours) older, every file back"
# the samples inside the binary (ppa selftest) are this code's .ppa
python3 "$PPA/tools/gen_selftest.py" --check "$OUT/ppa"

echo "== the zpaq-std plugin (codecs ppa1, ppa2 and ppa3): their ZPAQL decoders, the query's memory, the library"
# the decoder compiled from pas/plugin/zpaql/ is the .inc's; zpaqlc's own tests
python3 "$PPA/tools/zpaql/gen_ppadec.py" --check
python3 "$PPA/tools/zpaql/test_zpaqlc.py" | tail -1
# the query (ppazpaqlargs) on images of many sizes built there and on tests/png,
# and the detection's refusals; then the decoder itself with exactly that H
# and M (the file back) and one word or byte less (error()), the smallest
# also compiled, in zpaqlvm
$FPC -O2 -g -gl -Fu"$PAS" -Fi"$PAS" -Fu"$PAS/plugin" -Fi"$PAS/plugin" -Fu"$PPA/vendor/pja/pas" -Fi"$PPA/vendor/pja/pas" \
  -Fu"$PPA/vendor/pja/pas/plugin" -Fi"$PPA/vendor/pja/pas/plugin" \
  -Fo"$OUT/c" -FU"$OUT" -FE"$OUT" "$PAS/tests/test_zpaqlargs.pas" > "$OUT/fpc.log" 2>&1 || { cat "$OUT/fpc.log"; exit 1; }
rm -rf "$OUT/zpaqlargs"
"$OUT/test_zpaqlargs" "$OUT/zpaqlargs" "$PPA/tests/png" | tail -1
python3 "$PAS/tests/check_zpaqlargs.py" "$OUT/zpaqlargs" --vm 1 --jobs 8
# the library as zpaq-std loads it (ctypes): its codec, what it takes and
# refuses, compress, query, decompress
mkdir -p "$OUT/pu"
sh "$PAS/build_c.sh" "$OUT/pc" -fPIC
$FPC -O3 -dPPA_FAST -dPJA_FAST -Cg -Fu"$PAS" -Fi"$PAS" -Fu"$PAS/plugin" -Fi"$PAS/plugin" -Fu"$PPA/vendor/pja/pas" -Fi"$PPA/vendor/pja/pas" \
  -Fu"$PPA/vendor/pja/pas/plugin" -Fi"$PPA/vendor/pja/pas/plugin" -Fo"$OUT/pc" -FU"$OUT/pu" -o"$OUT/ppa_plugin.so" "$PAS/plugin/ppa_zpaqstd.pas" > "$OUT/fpc.log" 2>&1 || { cat "$OUT/fpc.log"; exit 1; }
python3 "$PAS/tests/probe_plugin.py" "$OUT/ppa_plugin.so" --need-refusals "$PPA/tests/png" | tail -1
for d in "${dirs[@]}"; do python3 "$PAS/tests/probe_plugin.py" "$OUT/ppa_plugin.so" "$d" | tail -1; done
# ppa2: the JNGs and the MNGs holding one, through the plugin and its ZPAQL
python3 "$PAS/tests/probe_ppa2.py" "$OUT/ppa_plugin.so" "$PPA"/tests/png/*.jng "$PPA"/tests/jng/* --vm 2
# the plugin on zpaq-std's short-lived threads: what a thread keeps (PJA's
# models of a JNG) given back, the memory flat round after round
python3 "$PAS/tests/check_plugin_threads.py" "$OUT/ppa_plugin.so" 1 "$PPA/tests/jng/alpha8.jng"
python3 "$PAS/tests/check_plugin_threads.py" "$OUT/ppa_plugin.so" 0 "$PPA/tests/png/rgb8.png"
# and with little memory left: an error, never the end of the process
# (PJA's pjareserve; ppa1 and ppa2)
python3 "$PAS/tests/check_low_memory.py" "$OUT/ppa_plugin.so" "$PPA/tests/png/rgba8.png"
python3 "$PAS/tests/check_low_memory.py" "$OUT/ppa_plugin.so" "$PPA/tests/png/color.jng"
# ppa3: the files ppa1 takes, each image static or fast, through the plugin
# and its ZPAQL; the fast model's ZPAQL against PPA's own decoder, image by
# image (dump_streams with every image of the fast model)
python3 "$PAS/tests/probe_ppa3.py" "$OUT/ppa_plugin.so" "$PPA"/tests/png/{gray8,rgb8,rgba8,interlaced,idat_split,apng3,bad_crc_trailer}.png --vm 3
$FPC -O2 -Fu"$PAS" -Fi"$PAS" -Fu"$PPA/vendor/pja/pas" -Fi"$PPA/vendor/pja/pas" -Fo"$OUT/c" -FU"$OUT" -FE"$OUT" \
  "$PAS/tests/dump_streams.pas" > "$OUT/fpc.log" 2>&1 || { cat "$OUT/fpc.log"; exit 1; }
rm -rf "$OUT/dumpfast"
PPA_DUMP_MODEL=fast "$OUT/dump_streams" "$OUT/dumpfast" "$PPA"/tests/png/{gray8,rgb8,rgba8,interlaced,apng3}.png | tail -1 | cut -c1-80
python3 "$PPA/tools/zpaql/test_model_zl.py" py "$OUT/dumpfast" --fast | tail -1

echo "all green"
