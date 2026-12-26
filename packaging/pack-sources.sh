#!/usr/bin/env bash
# Packs the third-party sources collected by compliance.sh into one tar for
# the GitHub release. A GitHub release asset must be smaller than 2 GiB, so
# a larger tar is split into NAME.part00, NAME.part01, ... (join with cat).
#
# Usage: packaging/pack-sources.sh SOURCES_DIR OUTPUT.tar
set -euo pipefail

[ $# -eq 2 ] || { echo "usage: $0 SOURCES_DIR OUTPUT.tar" >&2; exit 1; }
src=$1
out=$2
limit=$((2000 * 1000 * 1000))

[ -f "$src/SOURCES.tsv" ] || { echo "$src/SOURCES.tsv missing; run compliance.sh --sources first" >&2; exit 1; }
# The source packages are already compressed.
tar -cf "$out" -C "$(dirname "$src")" "$(basename "$src")"
size=$(wc -c < "$out")
if [ "$size" -ge "$limit" ]; then
  split -d -a 2 -b 1900M "$out" "$out.part"
  rm "$out"
  ls -l "$out".part* >&2
else
  ls -l "$out" >&2
fi
