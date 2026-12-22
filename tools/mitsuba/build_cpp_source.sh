#!/usr/bin/env bash
# Build Mitsuba 3.9.1 from source for the C++ embed backend.
#
# The no-JIT scalar_rgb configuration needs two upstream CMake fixes:
#   - ext/drjit already adds nanothread when MI_ENABLE_JIT is off;
#   - mitsuba-core/render still reference drjit-core/drjit-extra symbols.
# The patch in tools/mitsuba/patches/ applies those fixes and is applied
# idempotently. A future clean JIT build should remove the need for it.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SRC="${MITSUBA_SRC:-$ROOT/build/mitsuba3-src}"
BUILD="${MITSUBA_BUILD:-$ROOT/build/mitsuba3-scalar}"
PATCH="$ROOT/tools/mitsuba/patches/0001-no-jit-link-fixes.patch"
if [ ! -d "$SRC/.git" ]; then
  git clone --recursive --depth 1 --branch v3.9.1 \
    https://github.com/mitsuba-renderer/mitsuba3.git "$SRC"
fi
if ! git -C "$SRC" apply --reverse --check "$PATCH" >/dev/null 2>&1; then
  git -C "$SRC" apply "$PATCH"
fi
cmake -S "$SRC" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DMI_ENABLE_PYTHON=OFF -DMI_ENABLE_LLVM=OFF -DMI_ENABLE_CUDA=OFF \
  -DMI_ENABLE_METAL=OFF -DMI_ENABLE_EMBREE=ON \
  -DMI_DEFAULT_VARIANTS=scalar_rgb \
  -DCMAKE_CXX_FLAGS="-I$SRC/ext/nanobind/include"
cmake --build "$BUILD" -j "${MITSUBA_JOBS:-$(nproc)}"
echo "Mitsuba source build: $BUILD"
echo "Configure SketchCAD with:"
echo "  -DSKETCHCAD_BUILD_MITSUBA_EMBED=ON \\"
echo "  -DSKETCHCAD_MITSUBA_SOURCE=$SRC -DSKETCHCAD_MITSUBA_BUILD=$BUILD"
