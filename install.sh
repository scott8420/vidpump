#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# install.sh -- install Vidpump.
#
#   ./install.sh                 into ~/.local (no sudo)
#   ./install.sh --release   build an optimised copy in build-release/, install that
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

# --release (see above) may go anywhere on the line: note it, drop it from the
# options the rest of this script reads.
RELEASE=0
BUILD_TREE=build
rel_args=()
for a in "$@"; do
    if [ "$a" = --release ]; then RELEASE=1; BUILD_TREE=build-release; else rel_args+=("$a"); fi
done
set -- ${rel_args[@]+"${rel_args[@]}"}

# A build-release/ made in another folder (the project moved) makes CMake refuse.
# It is only a build folder: start it fresh.
if [ "$RELEASE" = 1 ] && [ -f build-release/CMakeCache.txt ]; then
    was="$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' build-release/CMakeCache.txt)"
    if [ "$(realpath -m "$was")" != "$(realpath .)" ]; then
        echo "build-release/ was made for $was -- starting it fresh"
        rm -rf build-release
    fi
fi

APP=vidpump
APP_ID=io.github.scott8420.Vidpump
PREFIX="$HOME/.local"
BUILD=0
while [ $# -gt 0 ]; do
    case "$1" in
        --system) PREFIX=/usr/local ;;
        --prefix) PREFIX="${2:?--prefix needs a directory}"; shift ;;
        --build)  BUILD=1 ;;
        -h|--help) sed -n '2,16p' "$0"; exit 0 ;;
        *) echo "Unknown option: $1" >&2; exit 1 ;;
    esac
    shift
done

if [ "$RELEASE" = 1 ]; then
    [ "${SKIP_DEPS:-0}" = 1 ] || ./build.sh --deps
    cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
    cmake --build build-release --target vidpump -j"$(nproc)"
else
    [ "$BUILD" = 1 ] && ./build.sh
fi
[ -x "$BUILD_TREE/$APP" ] || { echo "No $BUILD_TREE/$APP -- run ./build.sh (or ./install.sh --build)." >&2; exit 1; }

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
$SUDO install -m 755 "$BUILD_TREE/$APP" "$BIN/.$APP.new"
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
