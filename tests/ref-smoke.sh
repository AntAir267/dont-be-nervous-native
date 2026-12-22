#!/usr/bin/env bash
# Builds the reference if needed (ref/make-ref.sh skips finished steps), then runs the smoke route
# with a few shots. Output: work/runs/smoke/{dump.txt,run.log,f*.png}.
set -uo pipefail
cd "$(dirname "$0")/.."
[ -e game ] || ln -sfn "$HOME/.local/share/dontbenervous-native/game" game   # the player's copy
O=work/runs/smoke
mkdir -p "$O"
ref/make-ref.sh > work/make-ref.log 2>&1 || { tail -30 work/make-ref.log; exit 1; }
tests/run-ref.sh tests/routes/smoke.route 3200 "$O" \
	--shot 150 "$O/f0150.png" --shot 450 "$O/f0450.png" --shot 560 "$O/f0560.png" \
	--shot 620 "$O/f0620.png" --shot 1300 "$O/f1300.png" > "$O/run.log" 2>&1
rc=$?
tail -20 "$O/run.log"
wc -l "$O/dump.txt" 2>/dev/null
exit $rc
