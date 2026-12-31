#!/usr/bin/env bash
# Cross-compiles Ruby for Windows Geometry Dash (also run through Proton) from Linux, into build/<version>/voduff.ruby.geode.
#   ./build.sh            for Geometry Dash 2.2081
#   ./build.sh --gd 2.209 for another version: 2.2081, 2.209 or 2.2091. Each needs its own Geode SDK, see README.md
#   ./build.sh --install  also copy it into the installed game
#   ./build.sh --verify   build build/<version>-verify, which checks every frame against the engine (for testing only)
#   ./build.sh --timing   build build/<version>-timing, which logs how long each step takes (for testing only)
#   ./build.sh --bench    build the benchmark mod in bench/ instead (for testing only)
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
export CPM_SOURCE_CACHE="${CPM_SOURCE_CACHE:-$HOME/.cache/cpm}"
CROSS="${CROSS_TOOLS:-$HOME/.local/share/Geode/cross-tools}"
LLVM_BIN="${LLVM_BIN:-$HOME/.local/opt/llvm21/usr/lib/llvm-21/bin}"
export PATH="$LLVM_BIN:$PATH"
# No cmake/ninja installed? DEPS can point to an unpacked copy of them.
DEPS="${DEPS:-$HOME/dcode/gd/.deps/usr}"
if ! command -v cmake >/dev/null && [ -x "$DEPS/bin/cmake" ]; then
  export PATH="$DEPS/bin:$PATH" LD_LIBRARY_PATH="$DEPS/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi

src=. cli= kind= gd=2.2081 install=0 extra=()
while [ $# -gt 0 ]; do case "$1" in
  --gd) gd="${2:?--gd needs a version}"; shift ;;
  --install) install=1 ;;
  --bench) src=bench ;;
  --verify) kind=-verify extra=(-DRUBY_VERIFY=ON) ;;
  --timing) kind=-timing extra=(-DRUBY_TIMING=ON) ;;
  *) echo "unknown option: $1" >&2; exit 2 ;;
esac; shift; done
out=build/$gd$kind

case "$gd" in
  2.2081) sdk=geode-sdk bindings=geode-bindings ;;
  2.209) sdk=geode-sdk-5.11 bindings=geode-bindings-new extra+=(-DGEODE_GD_VERSION=2.209 -DGEODE_COMP_GD_VERSION=22090) ;;
  2.2091) sdk=geode-sdk-6 bindings=geode-bindings-new cli="$HOME/.local/share/geode-cli-4/geode" ;;
  *) echo "Ruby doesn't know Geometry Dash $gd" >&2; exit 2 ;;
esac
export GEODE_SDK="${GEODE_SDK:-$HOME/.local/share/$sdk}"
export GEODE_BINDINGS_REPO_PATH="${GEODE_BINDINGS_REPO_PATH:-$HOME/.cache/$bindings}"
[ -x "$cli" ] && extra+=("-DGEODE_CLI=$cli")  # Geode 6 needs version 4 of its command line tool
if [ "$gd" = 2.209 ]; then
  cmake/prepare-2.209.sh "$GEODE_SDK" "$GEODE_BINDINGS_REPO_PATH" "$PWD/build/for-2.209"
  GEODE_SDK="$PWD/build/for-2.209/sdk" GEODE_BINDINGS_REPO_PATH="$PWD/build/for-2.209/bindings"
fi

# Compilers write the paths of source files into the result. This leaves out the home folder and with it the user's name.
private="-ffile-prefix-map=$HOME=~"

if [ ! -f "$src/$out/build.ninja" ]; then
  cmake -S "$src" -B "$src/$out" "${extra[@]}" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_TOOLCHAIN_FILE="$CROSS/clang-msvc-sdk/clang-msvc.cmake" -DSPLAT_DIR="$CROSS/splat" -DHOST_ARCH=x86_64 \
    -DCMAKE_C_FLAGS="$private" -DCMAKE_CXX_FLAGS="$private" -DCMAKE_SHARED_LINKER_FLAGS="-Wl,/pdbaltpath:%_PDB%" \
    -DGEODE_DISABLE_PRECOMPILED_HEADERS=OFF -DGEODE_DONT_INSTALL_MODS=ON \
    -DSKIP_BUILDING_CODEGEN=OFF  # the prebuilt generator only fits the newest Geode; build the one matching the bindings
fi
cmake --build "$src/$out"
if [ $install = 1 ]; then
  cp -v "$src/$out"/*.geode "$HOME/.local/share/Steam/steamapps/common/Geometry Dash/geode/mods/"
fi
