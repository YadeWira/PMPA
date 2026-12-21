#!/bin/sh
# pmpa1, PMPA's zpaq-std plugin (pmpa_zpaqstd.pas), as a shared library for
# one target a call:
#   pas/plugin/build.sh <out dir>   -> <out dir>/pmpa.so
# FPC and CC choose the target (both for the same one), and FPC may carry
# its own options (units, -n), as zpaq-std's cross builds pass them:
#   FPC="fpc -Twin64 -Px86_64"  CC=x86_64-w64-mingw32-gcc  -> pmpa.dll
#   FPC="ppc386 -Twin32 -n -Fu..."  CC=i686-w64-mingw32-gcc -> pmpa32.dll
#   FPC="ppc386 -n -Fu..."  CC="gcc -m32"                    -> pmpa.so (32 bits)
#   FPC="ppca64 -n -Fu..."  CC=aarch64-linux-gnu-gcc         -> pmpa.so (arm64)
#   macOS: pmpa.dylib
# FPCFLAGS: more options for FPC. zpaq-std loads the library from the
# codecs folder next to its binary. PMPA_COMMIT (the card's commit) is the
# repository's HEAD when not given.
set -eu
OUT=${1:?usage: build.sh <out dir>}
apath() {
  p=$(cd "$1" && pwd)
  case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) p=$(echo "$p" | sed -E 's|^/([A-Za-z])/|\1:/|') ;; esac
  echo "$p"
}
HERE=$(apath "$(dirname "$0")"); PAS=$(dirname "$HERE"); VEND=$(apath "$PAS/../vendor/ppa/vendor/pja/pas"); VPPA=$(apath "$PAS/../vendor/ppa/pas")
FPC=${FPC:-fpc}
CC=${CC:-cc}
PMPA_COMMIT=${PMPA_COMMIT:-$(git -C "$PAS" rev-parse --short HEAD 2>/dev/null || echo)}
export PMPA_COMMIT
mkdir -p "$OUT/c" "$OUT/u"
OUT=$(apath "$OUT")
WIN=; case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) WIN=1 ;; esac
case "$CC $FPC" in *mingw*|*-Twin*) WIN=1 ;; esac
NAME=pmpa
if [ -n "$WIN" ]; then PIC=; EXT=dll; else PIC=-fPIC; EXT=so; fi
if [ -n "$WIN" ]; then case "$CC $FPC" in *i686*|*i386*|*ppc386*|*-Twin32*|*-m32*) NAME=pmpa32 ;; esac; fi
LDN=
if [ -z "$WIN" ] && [ "$(uname -s)" = Darwin ]; then EXT=dylib; LDN="-k-install_name -k@rpath/pmpa.dylib"; fi
CC="$CC" sh "$PAS/build_c.sh" "$OUT/c" $PIC
CG=; [ -n "$PIC" ] && CG=-Cg
MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*' $FPC ${FPCFLAGS:-} -O3 -dPMPA_FAST -dPJA_FAST -dPPA_FAST $CG $LDN -Fu"$PAS" -Fi"$PAS" -Fu"$HERE" -Fi"$HERE" -Fu"$VEND" -Fi"$VEND" -Fu"$VPPA" -Fi"$VPPA" -Fo"$OUT/c" -FU"$OUT/u" -o"$OUT/$NAME.$EXT" "$HERE/pmpa_zpaqstd.pas" \
  > "$OUT/fpc.log" 2>&1 || { cat "$OUT/fpc.log"; exit 1; }
echo "$OUT/$NAME.$EXT"
