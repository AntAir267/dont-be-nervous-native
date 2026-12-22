#!/usr/bin/env bash
# Controllers, with SDL's virtual ones: tools/padcheck.c checks src/input.c by itself (every button, stick
# values, several at once, plugged in late, unplugged); then whole routes are played on a controller plugged
# in late beside a silent one (dbntg --pads), and every frame and draw call must be the same as when the
# route is handed straight to the game. Usage: tests/pads.sh
set -uo pipefail
cd "$(dirname "$0")/.."
[ -e game ] || ln -sfn "$HOME/.local/share/dontbenervous-native/game" game   # the player's copy
O=work/runs/pads
rm -rf work/runs/pads
mkdir -p "$O"
make -j"${JOBS:-4}" build/dbntg build/padcheck > "$O/build.log" 2>&1 || { grep -E "error" "$O/build.log"; exit 1; }
rc=0
build/padcheck || rc=1
run() { timeout 300 build/dbntg --test --game game --route "tests/routes/$1.route" --frames "$2" --save "$O/$1$3.save" \
	--dump "$O/$1$3.txt" --drawlog "$O/$1$3.draws" ${4:-} > "$O/$1$3.log" 2>&1 || echo "$1$3: failed to run"; }
for r in "smoke 3200" "unplug 1900"; do set -- $r; run "$1" "$2" "" & run "$1" "$2" -pads --pads & done; wait
for r in smoke unplug; do
	if [ -s "$O/$r.txt" ] && cmp "$O/$r.txt" "$O/$r-pads.txt" && cmp "$O/$r.draws" "$O/$r-pads.draws"; then
		echo "$r: the same on a controller ($(grep -c '^F ' "$O/$r.draws") frames)"
	else rc=1; fi
done
grep -q 'DISCONNECTED' "$O/unplug-pads.txt" || { echo "unplug: no DISCONNECTED message"; rc=1; }
[ $rc = 0 ] && echo "pads: ok"
exit $rc
