#!/usr/bin/env bash
# Builds videocheck, plays every clip on a 60 Hz clock, writes one frame (Library 1 at 3 s).
set -uo pipefail
cd "$(dirname "$0")/.."
O=work/runs/video
mkdir -p "$O"
make build/videocheck > "$O/build.log" 2>&1 || { tail -30 "$O/build.log"; exit 1; }
build/videocheck "$HOME/.local/share/dontbenervous-native/game" --ppm "Library 1.xnb" 3000 "$O/library1-3s.ppm" > "$O/video.txt" 2> "$O/video.err"
rc=$?
tail -1 "$O/video.txt"; grep -c "ended early" "$O/video.txt"; grep FAIL "$O/video.txt" | head
exit $rc
