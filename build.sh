#!/usr/bin/env bash
# Cross-compiles Ruby for Windows Geometry Dash 2.2081 (run through Proton) from Linux.
#   ./build.sh            build build/voduff.ruby.geode
#   ./build.sh --install  also copy it into the installed game
#   ./build.sh --verify   build build-verify/voduff.ruby.geode, which checks every frame against the engine (for testing only)
#   ./build.sh --timing   build build-timing/voduff.ruby.geode, which logs how long each step takes (for testing only)
#   ./build.sh --bench    build the benchmark mod in bench/ instead (for testing only)
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
export GEODE_SDK="${GEODE_SDK:-$HOME/.local/share/geode-sdk}"
export CPM_SOURCE_CACHE="${CPM_SOURCE_CACHE:-$HOME/.cache/cpm}"
export GEODE_BINDINGS_REPO_PATH="${GEODE_BINDINGS_REPO_PATH:-$HOME/.cache/geode-bindings}"
CROSS="${CROSS_TOOLS:-$HOME/.local/share/Geode/cross-tools}"
LLVM_BIN="${LLVM_BIN:-$HOME/.local/opt/llvm21/usr/lib/llvm-21/bin}"
export PATH="$LLVM_BIN:$PATH"
# No cmake/ninja installed? DEPS can point to an unpacked copy of them.
DEPS="${DEPS:-$HOME/dcode/gd/.deps/usr}"
if ! command -v cmake >/dev/null && [ -x "$DEPS/bin/cmake" ]; then
  export PATH="$DEPS/bin:$PATH" LD_LIBRARY_PATH="$DEPS/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi

src=. out=build install=0 extra=()
for arg in "$@"; do case "$arg" in
  --install) install=1 ;;
  --bench) src=bench ;;
  --verify) out=build-verify extra=(-DRUBY_VERIFY=ON) ;;
  --timing) out=build-timing extra=(-DRUBY_TIMING=ON) ;;
  *) echo "unknown option: $arg" >&2; exit 2 ;;
esac; done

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
