#!/usr/bin/env bash
# Builds assetcheck and loads every content file from the unpacked folder and from the original
# package file; writes texture PNGs to work/runs/assets/png.
set -uo pipefail
cd "$(dirname "$0")/.."
O=work/runs/assets
mkdir -p "$O"
make -j"${T7_JOBS:-4}" build/assetcheck > "$O/build.log" 2>&1 || { tail -30 "$O/build.log"; exit 1; }
build/assetcheck "$HOME/.local/share/dontbenervous-native/game" --png "$O/png" > "$O/folder.txt"; a=$?
build/assetcheck "$HOME/.local/share/dontbenervous-native/package/"* > "$O/package.txt"; b=$?
tail -1 "$O/folder.txt"; tail -1 "$O/package.txt"
grep FAIL "$O/folder.txt" "$O/package.txt" | head -20
sort "$O/folder.txt" > "$O/f.sorted"; sort "$O/package.txt" > "$O/p.sorted"
cmp -s "$O/f.sorted" "$O/p.sorted" && echo "folder and package agree" || echo "folder and package DIFFER"
exit $((a | b))
