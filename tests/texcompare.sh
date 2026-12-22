#!/usr/bin/env bash
# Every texture and font sheet as the C loader decodes it (assetcheck) against the bytes FNA uploads
# in the reference (--texhash): same size, format, levels and (for uncompressed ones) the same hash.
# FNA can't read DXT back, so DXT textures are checked on size/format/levels here and by the frame
# comparisons (tests/pixels.sh). Idea and method from babymaker-native's tests/texcompare.sh.
set -uo pipefail
cd "$(dirname "$0")/.."
[ -e game ] || ln -sfn "$HOME/.local/share/dontbenervous-native/game" game   # the player's copy
O=work/runs/texcompare
mkdir -p "$O"
make -j"${T7_JOBS:-4}" build/assetcheck > "$O/build.log" 2>&1 || { tail -30 "$O/build.log"; exit 1; }
ref/make-ref.sh > work/make-ref.log 2>&1 || { tail -n 30 work/make-ref.log; exit 1; }
build/assetcheck "$HOME/.local/share/dontbenervous-native/game" > "$O/c.txt"
tests/run-ref.sh tests/routes/smoke.route 2 "$O/ref" --texhash > "$O/ref.log" 2>&1
python3 -I tools/texcompare.py "$O/c.txt" "$O/ref.log"
