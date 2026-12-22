#!/usr/bin/env bash
# Builds scriptdump, reads the script from the folder and the package, and compares both with the
# ILSpy decompile (work/decomp, made by ref/make-ref.sh).
set -uo pipefail
cd "$(dirname "$0")/.."
O=work/runs/script
mkdir -p "$O"
make build/scriptdump > "$O/build.log" 2>&1 || { tail -30 "$O/build.log"; exit 1; }
build/scriptdump "$HOME/.local/share/dontbenervous-native/game" > "$O/folder.txt" 2> "$O/folder.err" || { cat "$O/folder.err"; exit 1; }
build/scriptdump "$HOME/.local/share/dontbenervous-native/package/"* > "$O/package.txt" 2> "$O/package.err" || { cat "$O/package.err"; exit 1; }
python3 -I tools/decomp_script.py work/decomp/Dont_Be_Nervous_Talking_To_Girls/Game1.cs > "$O/decomp.txt"
wc -l "$O/folder.txt" "$O/decomp.txt"
cmp -s "$O/folder.txt" "$O/package.txt" && echo "folder = package" || echo "folder != package"
if diff "$O/decomp.txt" "$O/folder.txt" > "$O/diff.txt"; then echo "script matches the decompile"; else echo "script DIFFERS from the decompile:"; head -20 "$O/diff.txt"; exit 1; fi
