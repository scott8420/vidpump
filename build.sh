#!/usr/bin/env bash
# Vidpump build. Fedora deps: gtkmm4.0-devel spdlog-devel cmake gcc-c++
# (ninja-build, ccache, mold are used when present). Runtime: ffmpeg with
# libx264 -- RPM Fusion's (sudo dnf swap ffmpeg-free ffmpeg --allowerasing).
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"
gen=()
if [ ! -d build ] && command -v ninja >/dev/null; then gen=(-G Ninja); fi
cmake -B build "${gen[@]}"
cmake --build build -j"$(nproc)"
echo ""
echo "Built: ./build/vidpump  and  ./build/vidpump_selftest"
