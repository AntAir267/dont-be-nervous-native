#!/usr/bin/env bash
# Runs the FNA reference build off-screen on a route (after ref/make-ref.sh).
# Usage: tests/run-ref.sh ROUTE FRAMES OUTDIR [more dbntg-ref arguments, e.g. --shot 600 OUT/600.png]
set -euo pipefail
cd "$(dirname "$0")/.."
[ -e game ] || ln -sfn "$HOME/.local/share/dontbenervous-native/game" game   # the player's copy
route=$1 frames=$2 out=$3; shift 3
mkdir -p "$out"
rm -rf "$out/save"
export DOTNET_ROOT=$PWD/work/dotnet PATH=$PWD/work/dotnet:$PATH
[ -n "${REF_WINDOW:-}" ] || export SDL_VIDEODRIVER=offscreen
# The reference draws through FNA3D's OpenGL on Mesa's software renderer (llvmpipe): the same
# pixels on every PC, and NVIDIA can't present an off-screen Vulkan surface anyway.
if [ -z "${REF_GPU:-}" ]; then
	export FNA3D_FORCE_DRIVER=OpenGL LIBGL_ALWAYS_SOFTWARE=1 __GLX_VENDOR_LIBRARY_NAME=mesa
	# llvmpipe threads race FNA's render-target read-back (random undrawn strips): Games/FIXES.md.
	export LP_NUM_THREADS=0
	export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
fi
work/ref-build/bin/dbntg-ref --game game/584E07D1 --route "$route" --frames "$frames" \
	--dump "$out/dump.txt" --drawlog "$out/draws.txt" --hash-draw --save "$out/save" "$@"
