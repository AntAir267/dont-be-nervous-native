#!/usr/bin/env bash
# Builds audiocheck, decodes every wave of the game's banks, writes WAVs to work/runs/audio.
set -uo pipefail
cd "$(dirname "$0")/.."
O=work/runs/audio
mkdir -p "$O"
make build/audiocheck > "$O/build.log" 2>&1 || { tail -30 "$O/build.log"; exit 1; }
build/audiocheck "$HOME/.local/share/dontbenervous-native/game" "$O" | tee "$O/audio.txt"
