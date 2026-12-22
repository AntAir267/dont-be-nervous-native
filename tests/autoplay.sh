#!/usr/bin/env bash
# Records a long route with the C build's autoplay (STAGES stages won, plus the side screens and
# one wrong answer, wrong phone number, pause, replay and quit prompt), then checks it in lockstep.
# Usage: tests/autoplay.sh [STAGES]
set -uo pipefail
cd "$(dirname "$0")/.."
[ -e game ] || ln -sfn "$HOME/.local/share/dontbenervous-native/game" game   # the player's copy
stages=${1:-4}
O=work/runs/autoplay
mkdir -p "$O"
make -j"${T7_JOBS:-4}" build/dbntg-test > "$O/build.log" 2>&1 || { grep -E "error|warning" "$O/build.log" | head -30; exit 1; }
rm -rf "$O/save"
build/dbntg-test --game game --autoplay "$O/stages.route" --stages "$stages" --frames 60000 --save "$O/save" > "$O/auto.log" 2>&1 || { tail "$O/auto.log"; exit 1; }
frames=$(sed -n 's/^# done at //p' "$O/stages.route")
echo "autoplay: $(grep -c '^[0-9]' "$O/stages.route") input changes, done at frame ${frames:-never}"
[ -n "$frames" ] || exit 1
tests/lockstep.sh "$O/stages.route" "$frames" stages
