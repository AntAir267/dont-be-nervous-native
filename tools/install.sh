#!/usr/bin/env bash
# Installs build/dbntg into ~/.local/opt/dontbenervous-native
# with an apps-menu entry. The game itself stays where it is (~/.local/share/dontbenervous-native/game,
# found at start-up); the icon is the player's own copy's dashboard icon.
set -euo pipefail
cd "$(dirname "$0")/.."
[ -x build/dbntg ] || { echo "no build/dbntg: run make first" >&2; exit 1; }
DEST="$HOME/.local/opt/dontbenervous-native"
GAME="$HOME/.local/share/dontbenervous-native/game"
mkdir -p "$DEST/lib" "$HOME/.local/share/applications"
install -m 755 build/dbntg "$DEST/dbntg"
[ -e build/lib/libSDL3.so.0 ] && cp -a build/lib/libSDL3.so* "$DEST/lib/"   # when built with its own SDL3
[ -f "$GAME/DashboardIcon.png" ] && install -m 644 "$GAME/DashboardIcon.png" "$DEST/dbntg.png"
cat > "$HOME/.local/share/applications/dontbenervous-native.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=Don't Be Nervous Talking To Girls
Comment=The 2009 Xbox Live Indie Game, rebuilt for Linux on Vulkan, with controller support
Exec=$DEST/dbntg
Icon=$DEST/dbntg.png
Categories=Game;
StartupWMClass=dontbenervous-native
Terminal=false
DESKTOP
command -v update-desktop-database > /dev/null && update-desktop-database "$HOME/.local/share/applications" 2> /dev/null || true
echo "installed: $DEST/dbntg ($(git rev-parse --short HEAD))"
