#!/bin/sh
# libpmpa: PMPA as a shared library (pmpa.h) and 7-Zip codec plugin, from
# pmpalib.pas, the C part (pas/build_c.sh, with PJA's for the covers), the
# filter (pmpafilter.c) and the 7-Zip side (pmpa7z.c), all position-
# independent. From PPA's pas/lib/build.sh (itself PJA's).
#
#   pas/lib/build.sh <out dir>     -> <out dir>/pmpa.so (pmpa.dll, pmpa.dylib)
#
# FPC picks the FreePascal compiler and its target options (fpc by default:
# "fpc -Twin64 -Px86_64" cross-compiles), CC the C compiler for the same
# target (pas/build_c.sh).
set -eu
OUT=${1:?usage: build.sh <out dir>}
# a folder's absolute path; on Windows (MSYS, Git Bash) in Windows' form,
# since FreePascal gets it glued to an option (-Fu...), which MSYS does not
# translate
apath() {
  p=$(cd "$1" && pwd)
  case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) p=$(echo "$p" | sed -E 's|^/([A-Za-z])/|\1:/|') ;; esac
  echo "$p"
}
HERE=$(apath "$(dirname "$0")"); PAS=$(dirname "$HERE"); VEND=$(apath "$PAS/../vendor/ppa/vendor/pja/pas"); VPPA=$(apath "$PAS/../vendor/ppa/pas")
FPC=${FPC:-fpc}
CC=${CC:-cc}
mkdir -p "$OUT/c" "$OUT/u"
OUT=$(apath "$OUT")
# Windows: a native build (MSYS, Git Bash: by uname, as .github/test.sh)
# or a cross one
WIN=; case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) WIN=1 ;; esac
case "$CC $FPC" in *mingw*|*-Twin*) WIN=1 ;; esac
if [ -n "$WIN" ]; then PIC=; EXT=dll; else PIC=-fPIC; EXT=so; fi
# macOS: the install name is @rpath/pmpa.dylib, not the path it was built
# at, so that a program linked against it finds it by its own rpath
LDN=
if [ -z "$WIN" ] && [ "$(uname -s)" = Darwin ]; then EXT=dylib; LDN="-k-install_name -k@rpath/pmpa.dylib"; fi
# shellcheck disable=SC2086
CC="$CC" "$PAS/build_c.sh" "$OUT/c" $PIC
FLAGS="-O3 -fwrapv -ffp-contract=off -fno-stack-protector"
# no memset or memcpy calls, as build_c.sh: the DLL has no C runtime
if $CC --version 2>/dev/null | grep -qi clang; then
  FLAGS="$FLAGS -fno-builtin"
else
  FLAGS="$FLAGS -fno-tree-loop-distribute-patterns"
fi
# 32-bit x86: any 686, as build_c.sh
case "$CC $($CC -dumpmachine 2>/dev/null)" in
  *-m32*|*i686*|*i386*|*i586*) FLAGS="$FLAGS -march=i686" ;;
esac
# shellcheck disable=SC2086
for f in pmpafilter pmpa7z; do
  $CC $FLAGS $PIC -c "$HERE/$f.c" -o "$OUT/c/$f.o"
done
CG=; [ -n "$PIC" ] && CG=-Cg
echo "units from $PAS, objects in $OUT/c"
# MSYS would take "-Fud:/..." for a list of paths (the colon) and rewrite
# it: no conversion for FreePascal's arguments
# shellcheck disable=SC2086
MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*' $FPC -O3 -dPMPA_FAST -dPPA_FAST -dPJA_FAST $CG $LDN -Fu"$PAS" -Fi"$PAS" -Fu"$VPPA" -Fi"$VPPA" -Fu"$VEND" -Fi"$VEND" -Fo"$OUT/c" -FU"$OUT/u" -o"$OUT/pmpa.$EXT" "$HERE/pmpalib.pas" \
  > "$OUT/fpc.log" 2>&1 || { cat "$OUT/fpc.log"; exit 1; }
echo "$OUT/pmpa.$EXT"
