#!/usr/bin/env bash
# Controllers as Linux itself presents them (tools/padlive.c): plug-in and every control's layout for an
# Xbox 360 pad, a DualSense and a Switch Pro Controller made through /dev/uinput, which this account must be able
# to write. EVERY program running sees their presses, so only on a PC nobody is using. Usage: tests/pads-live.sh
set -uo pipefail
cd "$(dirname "$0")/.."
[ -w /dev/uinput ] || { echo "no access to /dev/uinput here"; exit 1; }
mkdir -p work
make build/padlive > work/padlive-build.log 2>&1 || { grep -E "error" work/padlive-build.log; exit 1; }
timeout 60 build/padlive
