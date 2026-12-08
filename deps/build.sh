#!/usr/bin/env bash
# Fetch, pin, patch and build the host library the Opal C1 firmware requires:
#
#   depthai-core   v2.15.1                      (luxonis)
#   depthai-shared d4200a64ff24af040dec089168377c4e9e12e020  (Opal-Camera fork)
#
# The firmware parses graph properties positionally, so the shared headers
# must be exactly that revision (docs/knowledge-base/05-host-protocol.md).
# patches/ holds the changes to upstream files; overlay/ holds added files
# (the host-side node classes for UVC, PDAF, AudioMic, UAC).
#
# Result: deps/src/depthai-core/build/, which the top-level CMakeLists finds.
# Safe to re-run: an existing checkout is reset, re-patched and rebuilt. Network is needed
# on the first run (sources, Hunter packages, cmake 3.31 from PyPI).
set -euo pipefail

DEPS="$(cd "$(dirname "$0")" && pwd)"
SRC="$DEPS/src"
CORE="$SRC/depthai-core"
SHARED="$SRC/depthai-shared"
CORE_TAG=v2.15.1
SHARED_REV=d4200a64ff24af040dec089168377c4e9e12e020
mkdir -p "$SRC"

# depthai-core 2.15.1 and its Hunter packages predate CMake 4.
VENV="$DEPS/.venv"
if [ ! -x "$VENV/bin/cmake" ]; then
  python3 -m venv "$VENV"
  "$VENV/bin/pip" install --quiet "cmake==3.31.6"
fi
CMAKE="$VENV/bin/cmake"

if [ ! -d "$CORE/.git" ]; then
  git clone --quiet --depth 1 --branch "$CORE_TAG" https://github.com/luxonis/depthai-core.git "$CORE"
  git -C "$CORE" submodule update --quiet --init --depth 1 shared/depthai-bootloader-shared
fi
if [ ! -d "$SHARED/.git" ]; then
  git clone --quiet https://github.com/Opal-Camera/depthai-shared.git "$SHARED"
fi

# Return both trees to their pinned, pristine state, then apply our changes.
git -C "$CORE" reset --quiet --hard "$CORE_TAG"
git -C "$CORE" clean --quiet -fd -e build
# depthai-core's generated toolchain file refuses to be configured twice
# ("Internal error"), so every run starts from an empty build directory.
rm -rf "$CORE/build"
git -C "$SHARED" reset --quiet --hard
git -C "$SHARED" clean --quiet -fd
git -C "$SHARED" -c advice.detachedHead=false checkout --quiet "$SHARED_REV"

git -C "$CORE" apply "$DEPS/patches/depthai-core-2.15.1.patch"
git -C "$SHARED" apply "$DEPS/patches/depthai-shared-d4200a6.patch"
cp -r "$DEPS/overlay/depthai-core/." "$CORE/"
cp -r "$DEPS/overlay/depthai-shared/." "$SHARED/"

"$CMAKE" -S "$CORE" -B "$CORE/build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DDEPTHAI_SHARED_LOCAL="$SHARED" \
  -DDEPTHAI_OPENCV_SUPPORT=OFF -DDEPTHAI_ENABLE_BACKWARD=OFF \
  -DDEPTHAI_BUILD_TESTS=OFF -DDEPTHAI_BUILD_EXAMPLES=OFF -DDEPTHAI_CLANG_FORMAT=OFF
"$CMAKE" --build "$CORE/build" --target depthai-core

echo
echo "host library ready: $CORE/build"
