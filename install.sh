#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# install.sh -- install Vidpump.
#
#   ./install.sh                 into ~/.local (no sudo)
#   ./install.sh --system        into /usr/local (sudo)
#   ./install.sh --prefix DIR    anywhere
#   ./install.sh --build         build first (otherwise build/ must exist)
#
# Installs bin/vidpump, the .desktop entry (Open With for videos), the app
# icon and its symbolic, and share/vidpump/install-manifest.txt -- the list
# uninstall.sh removes, and nothing else. sudo only if the prefix isn't
# writable.
# ─────────────────────────────────────────────────────────────────────────────
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"

APP=vidpump
APP_ID=io.github.scott8420.Vidpump
PREFIX="$HOME/.local"
BUILD=0
while [ $# -gt 0 ]; do
    case "$1" in
        --system) PREFIX=/usr/local ;;
        --prefix) PREFIX="${2:?--prefix needs a directory}"; shift ;;
        --build)  BUILD=1 ;;
        -h|--help) sed -n '2,15p' "$0"; exit 0 ;;
        *) echo "Unknown option: $1" >&2; exit 1 ;;
    esac
    shift
done

[ "$BUILD" = 1 ] && ./build.sh
[ -x "build/$APP" ] || { echo "No build/$APP -- run ./build.sh (or ./install.sh --build)." >&2; exit 1; }

SUDO=""
mkdir -p "$PREFIX" 2>/dev/null || true
if [ ! -w "$PREFIX" ]; then SUDO=sudo; echo "$PREFIX isn't writable: using sudo."; fi

BIN="$PREFIX/bin"
SHARE="$PREFIX/share"
APPS="$SHARE/applications"
ICONS="$SHARE/icons/hicolor"
MANIFEST="$SHARE/$APP/install-manifest.txt"

$SUDO mkdir -p "$BIN" "$APPS" "$ICONS/scalable/apps" "$ICONS/symbolic/apps" "$SHARE/$APP"

# Copy beside, then rename: a running Vidpump keeps its old file.
$SUDO install -m 755 "build/$APP" "$BIN/.$APP.new"
$SUDO mv -f "$BIN/.$APP.new" "$BIN/$APP"
sed "s|@BINDIR@|$BIN|g" "data/$APP_ID.desktop.in" | $SUDO tee "$APPS/$APP_ID.desktop" >/dev/null
$SUDO install -m 644 "data/$APP_ID.svg" "$ICONS/scalable/apps/$APP_ID.svg"
$SUDO install -m 644 "resources/icons/scalable/apps/vidpump-logo-symbolic.svg" \
                     "$ICONS/symbolic/apps/$APP_ID-symbolic.svg"

printf '%s\n' "$BIN/$APP" "$APPS/$APP_ID.desktop" "$ICONS/scalable/apps/$APP_ID.svg" \
              "$ICONS/symbolic/apps/$APP_ID-symbolic.svg" "$MANIFEST" | $SUDO tee "$MANIFEST" >/dev/null

command -v update-desktop-database >/dev/null && $SUDO update-desktop-database -q "$APPS" || true
command -v gtk-update-icon-cache  >/dev/null && $SUDO gtk-update-icon-cache -qtf "$ICONS" || true

echo "Installed Vidpump into $PREFIX:"
sed 's/^/  /' "$MANIFEST"
case ":$PATH:" in *":$BIN:"*) ;; *) echo "Note: $BIN is not on your PATH (the app grid doesn't need it)." ;; esac
