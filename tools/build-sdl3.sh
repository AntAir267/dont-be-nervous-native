#!/usr/bin/env bash
# Builds SDL3 3.4.18 from third_party/SDL3-3.4.18.tar.gz into third_party/native.
set -euo pipefail
cd "$(dirname "$0")/.."
NATIVE=$PWD/third_party/native
[ -f "$NATIVE/lib/libSDL3.so.0" ] && exit 0
B=work/build-sdl3
mkdir -p "$B"
tar -xzf third_party/SDL3-3.4.18.tar.gz -C "$B"
cmake -S "$B/SDL3-3.4.18" -B "$B/b" -G Ninja -DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX="$NATIVE" -DCMAKE_INSTALL_LIBDIR=lib -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF
cmake --build "$B/b" -j"${T7_JOBS:-$(nproc)}" && cmake --install "$B/b"
