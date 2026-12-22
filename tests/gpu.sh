#!/usr/bin/env bash
# The program on this PC's GPU: a headless route with shots (Vulkan validation on when the
# helper sets --vk-validate), then, where the driver can present off-screen (Mesa: RADV, lavapipe),
# the off-screen window + sound + virtual-controller run. Prints validation message counts and the
# window run's timing. Output: work/runs/gpu-<card>/.
set -uo pipefail
cd "$(dirname "$0")/.."
[ -e game ] || ln -sfn "$HOME/.local/share/dontbenervous-native/game" game   # the player's copy
card=${T7_GPU:-unknown}
O="work/runs/gpu-$card"
mkdir -p "$O"
make -j"${T7_JOBS:-4}" build/dbntg > "$O/build.log" 2>&1 || { grep -E "error" "$O/build.log" | head -20; tail -5 "$O/build.log"; exit 1; }
build/dbntg --test --game game --route tests/routes/smoke.route --frames 2100 --save "$O/save" \
	--shot 450 "$O/450.png" --shot 620 "$O/620.png" --shot 1300 "$O/1300.png" --shot 2000 "$O/2000.png" > "$O/headless.log" 2>&1
echo "headless: rc=$? on $(grep -o 'headless on .*' "$O/headless.log" | head -1)"
echo "  validation messages: $(grep -c -i 'validation' "$O/headless.log")"
grep -i -m3 'validation' "$O/headless.log" | cut -c1-200
if [ "$card" = nvidia ]; then
	echo "window run: skipped (NVIDIA can't present an off-screen surface)"
	exit 0
fi
SDL_VIDEODRIVER=offscreen SDL_AUDIO_DRIVER=dummy build/dbntg --window --input-test --game game --frames 700 \
	--dump "$O/window-dump.txt" --save "$O/save-window" --shot 520 "$O/window-520.png" > "$O/window.log" 2>&1
echo "window: rc=$? $(grep -o 'window on .*' "$O/window.log" | head -1)"
echo "  validation messages: $(grep -c -i 'validation' "$O/window.log")"
grep -E 'timing over|pad [12]' "$O/window.log" | cut -c1-220
