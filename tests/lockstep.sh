#!/usr/bin/env bash
# Lockstep: runs the FNA reference and the C game on the same route and compares, frame by frame,
# the game state (+ cue/video events) and the exact SpriteBatch calls.
# Usage: tests/lockstep.sh ROUTE FRAMES [NAME]
set -uo pipefail
cd "$(dirname "$0")/.."
[ -e game ] || ln -sfn "$HOME/.local/share/dontbenervous-native/game" game   # the player's copy
route=$1 frames=$2 name=${3:-$(basename "$route" .route)}
O=work/runs/lockstep-$name
mkdir -p "$O"
if [ -z "${BUILT:-}" ]; then   # BUILT=1: both are built already, so several routes can run at once
ref/make-ref.sh > work/make-ref.log 2>&1 || { tail -30 work/make-ref.log; exit 1; }
make -j"${JOBS:-4}" build/dbntg-test > "$O/build.log" 2>&1 || { grep -E "error|warning" "$O/build.log" | head -30; exit 1; }
fi
tests/run-ref.sh "$route" "$frames" "$O/ref" > "$O/ref.log" 2>&1 || { tail -20 "$O/ref.log"; exit 1; }
rm -rf "$O/c" && mkdir -p "$O/c"
build/dbntg-test --game game --route "$route" --frames "$frames" --dump "$O/c/dump.txt" --drawlog "$O/c/draws.txt" \
	--save "$O/c/save" > "$O/c.log" 2>&1 || { tail -20 "$O/c.log"; exit 1; }
sed 's/ draw=[0-9a-f]*$//' "$O/ref/dump.txt" > "$O/ref-dump.txt"
python3 -I tools/lockdiff.py "$O/ref-dump.txt" "$O/c/dump.txt" "$O/ref/draws.txt" "$O/c/draws.txt" | tee "$O/result.txt"
