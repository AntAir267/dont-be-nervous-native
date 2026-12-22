#!/usr/bin/env bash
# Builds the FNA reference build: .NET SDK + ilspycmd in the
# project's own folders, SDL3 + FNA3D + FAudio from third_party sources, the game's program
# decompiled from the player's own copy (game/584E07D1) and patched by ref/patch.py.
# Usage: ref/make-ref.sh            (idempotent; each step skips when its output exists)
set -euo pipefail
cd "$(dirname "$0")/.."
P=$PWD
JOBS=${T7_JOBS:-$(nproc)}
GAME=$P/game/584E07D1
DOTNET_DIR=$P/work/dotnet
export DOTNET_ROOT=$DOTNET_DIR PATH=$DOTNET_DIR:$PATH DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
export NUGET_PACKAGES=$P/work/nuget

[ -e game ] || ln -sfn "$HOME/.local/share/dontbenervous-native/game" game   # the player's copy
[ -f "$GAME/Don't Be Nervous Talking To Girls.exe" ] || { echo "no game program at $GAME" >&2; exit 2; }

# 1. .NET SDK (Microsoft's official install script) and ILSpy's command-line decompiler.
if [ ! -x "$DOTNET_DIR/dotnet" ]; then
	mkdir -p work/dl
	curl -fsSL -o work/dl/dotnet-install.sh https://dot.net/v1/dotnet-install.sh
	bash work/dl/dotnet-install.sh --channel 10.0 --install-dir "$DOTNET_DIR"
fi
ILSPY=$P/work/tools/ilspy/ilspycmd
[ -x "$ILSPY" ] || dotnet tool install --tool-path work/tools/ilspy ilspycmd --version 11.2.0.10050

# 2. Native libraries: SDL3 3.4.18, FNA3D, FAudio (installed into third_party/native).
NATIVE=$P/third_party/native
if [ ! -f "$NATIVE/lib/libSDL3.so.0" ]; then
	rm -rf work/build-sdl3 && mkdir -p work/build-sdl3
	tar -xzf third_party/SDL3-3.4.18.tar.gz -C work/build-sdl3
	cmake -S work/build-sdl3/SDL3-3.4.18 -B work/build-sdl3/b -G Ninja -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="$NATIVE" -DCMAKE_INSTALL_LIBDIR=lib -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF
	cmake --build work/build-sdl3/b -j"$JOBS" && cmake --install work/build-sdl3/b
	rm -rf work/build-sdl3/SDL3-3.4.18
fi
for lib in FNA3D FAudio; do
	if [ ! -f "$NATIVE/lib/lib$lib.so.0" ]; then
		cmake -S third_party/FNA/lib/$lib -B work/build-$lib -G Ninja -DCMAKE_BUILD_TYPE=Release \
			-DCMAKE_PREFIX_PATH="$NATIVE" -DBUILD_SDL3=ON -DCMAKE_INSTALL_PREFIX="$NATIVE" \
			-DCMAKE_INSTALL_LIBDIR=lib
		cmake --build work/build-$lib -j"$JOBS"
		mkdir -p "$NATIVE/lib"
		find work/build-$lib -maxdepth 1 -name "lib$lib.so*" -exec cp -a {} "$NATIVE/lib/" \;
	fi
done

# 3. Game source: decompile the player's program, then swap the Xbox-only APIs for ref/shim.
DOTNET_ROLL_FORWARD=Major "$ILSPY" -p -o work/decomp "$GAME/Don't Be Nervous Talking To Girls.exe" > work/decomp.log
python3 -I ref/patch.py work/decomp work/ref-src

# 4. Build.
dotnet build ref/DBNTG.Ref.csproj -c Release -nologo -v quiet
cp -a "$NATIVE"/lib/lib{SDL3,FNA3D,FAudio}.so* work/ref-build/bin/
echo "built: work/ref-build/bin/dbntg-ref"
