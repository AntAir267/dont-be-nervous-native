#!/usr/bin/env bash
# The Steam Deck. In its container:  tests/deck.sh routes   builds, then plays the routes; prints the dumps'
# checksums, to compare with the same routes on a PC where tests/lockstep.sh passed.
# On SteamOS itself (no container):  tests/deck.sh screen   starts the program as a player would, with empty
# settings, on a 1280x800 screen that isn't shown (gamescope), and takes a picture of that screen.
set -uo pipefail
cd "$(dirname "$0")/.."
[ -e game ] || ln -sfn "$HOME/.local/share/dontbenervous-native/game" game   # the player's copy
O=work/runs/deck
mkdir -p "$O"
rc=0
case "${1:-}" in
routes)
	make -j"${JOBS:-8}" build/dbntg build/dbntg-test build/padcheck > "$O/build.log" 2>&1 || { tail -20 "$O/build.log"; exit 1; }
	rm -rf work/runs/deck/{smoke,unplug,stages4}.save   # every run starts as a new player
	for r in "smoke 3200" "unplug 1900" "stages4 13503"; do set -- $r
		( timeout 400 build/dbntg-test --game game --route "tests/routes/$1.route" --frames "$2" --dump "$O/$1.txt" \
			--drawlog "$O/$1.draws" --save "$O/$1.save" > "$O/$1.log" 2>&1 || echo "$1: failed to run" ) &
	done; wait
	(cd "$O" && sha256sum {smoke,unplug,stages4}.{txt,draws}) || rc=1 ;;
screen)
	export XDG_CONFIG_HOME="$PWD/$O/config" XDG_DATA_HOME="$PWD/$O/data"
	rm -rf work/runs/deck/config work/runs/deck/data work/runs/deck/screen.png
	mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
	ldd build/dbntg | grep 'not found' && rc=1
	SDL_AUDIO_DRIVER=dummy timeout -k 5 40 gamescope --backend headless -W 1280 -H 800 -w 1280 -h 800 -r 60 -- \
		bash -c 'build/dbntg --mute --game game & p=$!; sleep 12; gamescopectl screenshot "$PWD/work/runs/deck/screen.png"
			sleep 3; kill -0 $p && echo "game still running after 15 s"; kill $p; wait $p' > "$O/screen.log" 2>&1
	grep -E 'still running|graphics:|SDL:' "$O/screen.log"
	grep -q 'still running' "$O/screen.log" || { tail -20 "$O/screen.log"; rc=1; }
	[ -s "$O/screen.png" ] || { echo "no picture of the screen"; rc=1; } ;;
*) echo "usage: tests/deck.sh routes|screen" >&2; exit 2 ;;
esac
exit $rc
