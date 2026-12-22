#!/bin/sh
# Fetches melonDS and builds only its emulator core (no Qt/SDL front-end) and
# its network library, libslirp; tests/emu/emu_harness.cpp links against them.
#
#   tests/emu/build_melonds.sh [DIR]      (default: deps/melonDS)
#
# Needs git, cmake and a C++17 compiler. The revision is pinned so the
# emulator tests are repeatable.
set -eu
DIR=${1:-deps/melonDS}
REV=068ef39083b4983819ee4ee25c748ff4be59f049 # melonDS master, 2026-12-10

if [ ! -d "$DIR/.git" ]; then
    git clone https://github.com/melonDS-emu/melonDS.git "$DIR"
fi
git -C "$DIR" checkout -q "$REV"
cmake -S "$DIR" -B "$DIR/build" -DCMAKE_BUILD_TYPE=Release -DBUILD_QT_SDL=OFF \
    -DENABLE_JIT=ON -DENABLE_OGLRENDERER=OFF -DENABLE_GDBSTUB=OFF -DENABLE_LTO=OFF
cmake --build "$DIR/build" --target core -j "$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)"
# libslirp asks the harness where a connection goes
cmake -S "$DIR/src/net/libslirp" -B "$DIR/build/slirp" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_FLAGS=-Dconnect=harness_connect
cmake --build "$DIR/build/slirp" --target slirp -j "$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)"
