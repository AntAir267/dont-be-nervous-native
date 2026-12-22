#!/usr/bin/env bash
# The renderer against the reference: the same route through the FNA reference (llvmpipe) and
# dbntg --test (Vulkan, headless; run with --gpu soft for lavapipe), screenshots at FRAMES, PSNR per
# shot (ImageMagick). Usage: tests/pixels.sh ROUTE "F1 F2 ..." [NAME]
set -uo pipefail
cd "$(dirname "$0")/.."
[ -e game ] || ln -sfn "$HOME/.local/share/dontbenervous-native/game" game   # the player's copy
route=$1 frames=$2 name=${3:-$(basename "$route" .route)}
O="work/runs/pixels-$name"
mkdir -p "$O/ref" "$O/c"
rm -f "$O"/ref/*.png "$O"/c/*.png "$O"/diff-*.png
ref/make-ref.sh > work/make-ref.log 2>&1 || { tail -30 work/make-ref.log; exit 1; }
make -j"${T7_JOBS:-4}" build/dbntg > "$O/build.log" 2>&1 || { grep -E "error|warning" "$O/build.log" | head -40; exit 1; }
last=0; rs=(); cs=()
for f in $frames; do rs+=(--shot "$f" "$O/ref/$f.png"); cs+=(--shot "$f" "$O/c/$f.png"); [ "$f" -gt "$last" ] && last=$f; done
tests/run-ref.sh "$route" $((last + 2)) "$O/ref" "${rs[@]}" > "$O/ref.log" 2>&1 || { tail -20 "$O/ref.log"; exit 1; }
build/dbntg --test --game game --route "$route" --frames $((last + 2)) --save "$O/c/save" "${cs[@]}" > "$O/c.log" 2>&1 || { tail -20 "$O/c.log"; exit 1; }
for f in $frames; do
	psnr=$(compare -metric PSNR "$O/ref/$f.png" "$O/c/$f.png" "$O/diff-$f.png" 2>&1 | cut -d' ' -f1)
	ae=$(compare -metric AE -fuzz 3% "$O/ref/$f.png" "$O/c/$f.png" null: 2>&1 | cut -d' ' -f1)
	echo "frame $f: PSNR $psnr dB, pixels off by more than 3%: $ae"
done
