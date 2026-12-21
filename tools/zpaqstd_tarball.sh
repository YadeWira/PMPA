#!/bin/bash
# The tarball zpaq-std vendors: the sources PMPA's zpaq-std plugin (codec
# pmpa1) is built from, at a commit, with VENDOR.md (pas/plugin/VENDOR.md,
# the commit, the tag and the decoder's size filled in) and SHA256SUMS of
# every file. As PPA's tools/zpaqstd_tarball.sh.
#
#   tools/zpaqstd_tarball.sh <out dir> [commit-ish]   -> <out dir>/pmpa-<tag or commit>-zpaqstd.tar.gz (+ .sha256)
set -euo pipefail
OUT=${1:?usage: zpaqstd_tarball.sh <out dir> [commit-ish]}
REV=${2:-HEAD}
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
cd "$(dirname "$0")/.."
C=$(git rev-parse --short=7 "$REV^{commit}")
TAG=$(git describe --tags --exact-match "$C" 2>/dev/null || true)
NAME=pmpa-${TAG:-$C}-zpaqstd
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
mkdir -p "$W/$NAME"
# PMPA's units (not the command's or the tests'), the plugin and its ZPAQL
# sources, the ZPAQL tools, the vendored PPA (with its PJA)
git archive "$C" LICENSE NOTICE pas/plugin tools/zpaql vendor/ppa \
  $(git ls-tree --name-only "$C" pas/ | grep -E '\.(pas|inc|c)$|build_c\.sh$') | tar -x -C "$W/$NAME"
PCOMP=$(git show "$C:pas/plugin/pmpa1zpaql.inc" | sed -n 's/.*PMPA1_PCOMP_BYTES = \([0-9]*\);.*/\1/p')
sed -e "s/@COMMIT@/$C/" -e "s/@TAG@/${TAG:+ (tag \`$TAG\`)}/" -e "s/@PCOMP@/${PCOMP:-?}/" \
  "$W/$NAME/pas/plugin/VENDOR.md" > "$W/$NAME/VENDOR.md"
rm "$W/$NAME/pas/plugin/VENDOR.md"
(cd "$W/$NAME" && find . -type f ! -name SHA256SUMS | sort | sed 's|^\./||' | xargs sha256sum > SHA256SUMS)
tar --owner=0 --group=0 --sort=name -czf "$OUT/$NAME.tar.gz" -C "$W" "$NAME"
(cd "$OUT" && sha256sum "$NAME.tar.gz" > "$NAME.tar.gz.sha256" && cat "$NAME.tar.gz.sha256")
