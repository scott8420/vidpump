#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# uninstall.sh -- remove what install.sh installed, by its manifest.
#
#   ./uninstall.sh               from ~/.local
#   ./uninstall.sh --system      from /usr/local
#   ./uninstall.sh --prefix DIR
#   ./uninstall.sh --purge       also Vidpump's settings and cache
#                                (never your videos)
#
# Only paths listed in the manifest AND inside the prefix are removed.
# ─────────────────────────────────────────────────────────────────────────────
set -euo pipefail

APP=vidpump
APP_ID=io.github.scott8420.Vidpump
PREFIX="$HOME/.local"
PURGE=0
while [ $# -gt 0 ]; do
    case "$1" in
        --system) PREFIX=/usr/local ;;
        --prefix) PREFIX="${2:?--prefix needs a directory}"; shift ;;
        --purge)  PURGE=1 ;;
        -h|--help) sed -n '2,13p' "$0"; exit 0 ;;
        *) echo "Unknown option: $1" >&2; exit 1 ;;
    esac
    shift
done

MANIFEST="$PREFIX/share/$APP/install-manifest.txt"
[ -f "$MANIFEST" ] || { echo "No manifest at $MANIFEST -- nothing installed there." >&2; exit 1; }
SUDO=""
[ -w "$PREFIX" ] || SUDO=sudo

PREFIX_REAL="$(cd "$PREFIX" && pwd -P)"
while IFS= read -r p; do
    [ -n "$p" ] || continue
    case "$p" in
        "$PREFIX"/*|"$PREFIX_REAL"/*) $SUDO rm -f -- "$p" && echo "removed $p" ;;
        *) echo "skipped (outside $PREFIX): $p" >&2 ;;
    esac
done < "$MANIFEST"
$SUDO rmdir "$PREFIX/share/$APP" 2>/dev/null || true

command -v update-desktop-database >/dev/null && $SUDO update-desktop-database -q "$PREFIX/share/applications" || true
command -v gtk-update-icon-cache  >/dev/null && $SUDO gtk-update-icon-cache -qtf "$PREFIX/share/icons/hicolor" || true

if [ "$PURGE" = 1 ]; then
    rm -rf "${XDG_CONFIG_HOME:-$HOME/.config}/$APP" "${XDG_CACHE_HOME:-$HOME/.cache}/$APP"
    echo "purged settings and cache"
fi
echo "Vidpump uninstalled from $PREFIX."
