#!/usr/bin/env bash
# build.sh <vendor> <test> <build_id>
#
# Local build (no Docker, no CI): generates a project with slc from the
# vendor SDK's own example, overlays the test's main.c and the wrapper
# source on top of the generated copy, builds it with cmake+ninja, and
# copies the artifacts to out/<vendor>/<test>.{hex,elf,map}.
#
# Never modifies the SDK or the wrapper: everything is generated or
# copied into out/<vendor>/work/<test>/ (gitignored). Paths and the SDK
# pin come from verify/targets.yml. Does NOT flash or talk to HF·NODE.
#
# One-time setup (documented in docs/verification/efr32.md): the SDK
# must be trusted by slc once:
#   slc signature trust --sdk "<sdk_path>"
set -euo pipefail

if [ $# -ne 3 ]; then
    echo "usage: $0 <vendor> <test> <build_id>" >&2
    exit 1
fi

VENDOR="$1"
TEST="$2"
BUILD_ID="$3"

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

# Read one scalar from verify/targets.yml: target field, or test field.
cfg() {
    python -I -c "
import sys, yaml
with open('verify/targets.yml') as f:
    cfg = yaml.safe_load(f)
t = cfg['targets'].get('$VENDOR')
if t is None:
    sys.exit('vendor \"$VENDOR\" not in verify/targets.yml')
if '$1'.startswith('test.'):
    m = [x for x in t['tests'] if x['name'] == '$TEST']
    if not m:
        sys.exit('test \"$TEST\" not found for vendor \"$VENDOR\"')
    v = m[0]['${1#test.}']
else:
    v = t['$1']
# lists print one item per line
print('\n'.join(str(i) for i in v) if isinstance(v, list) else v)
"
}

if [ "$VENDOR" != "efr32" ]; then
    echo "error: only vendor 'efr32' is implemented" >&2
    exit 1
fi

SDK_PATH="$(cfg sdk_path)"
SDK_VERSION="$(cfg sdk_version)"
SLC_DIR="$(cfg slc_dir)"
TOOLCHAIN="$(cfg toolchain_path)"
CMAKE_DIR="$(cfg cmake_dir)"
NINJA_DIR="$(cfg ninja_dir)"
COMMANDER="$(cfg commander_path)"
TARGET_MACRO="$(cfg target_macro)"
BOARD="$(cfg board)"
TEST_DIR="$(cfg test.dir)"
BASE_PROJECT="$(cfg test.base_project)"
COMPONENTS="$(cfg test.components | paste -sd, -)"
WRAPPER_SOURCES="$(cfg test.wrapper_sources)"

# SDK pin check: the SDK on disk must be the pinned version.
SDK_TAG="$(git -C "$SDK_PATH" describe --tags 2>/dev/null || echo unknown)"
if [ "$SDK_TAG" != "v$SDK_VERSION" ]; then
    echo "error: SDK at $SDK_PATH is '$SDK_TAG', targets.yml pins v$SDK_VERSION" >&2
    exit 1
fi

export PATH="$SLC_DIR:$CMAKE_DIR:$NINJA_DIR:$TOOLCHAIN/bin:$PATH"
win() { cygpath -w "$1"; }

# Overrides read by the generated toolchain.cmake (it otherwise guesses
# paths relative to the home dir or via `slt where`).
export ARM_GCC_DIR="$(cygpath -m "$TOOLCHAIN")"
export NINJA_EXE_PATH="$(cygpath -m "$NINJA_DIR/ninja.exe")"
export POST_BUILD_EXE="$(cygpath -m "$COMMANDER")"

WORK="$ROOT/out/$VENDOR/work/$TEST"
OUT="$ROOT/out/$VENDOR"
rm -rf "$WORK"
mkdir -p "$WORK" "$OUT"

echo "== slc generate: $BOARD base=$BASE_PROJECT sdk=$SDK_VERSION =="
# The per-test component list (targets.yml) gives the test native vendor
# logging (SEGGER RTT via iostream), deliberately NOT the wrapper's UART.
slc.bat configuration --sdk="$(win "$SDK_PATH")" --gcc-toolchain="$(win "$TOOLCHAIN")" >/dev/null
slc.bat generate "$(win "$SDK_PATH/$BASE_PROJECT")" -np -d "$(win "$WORK")" \
    -name="$TEST" -o cmake \
    --with "${BOARD,,},$COMPONENTS" \
    | grep -iE "error|warning|fail|completed for" || true

[ -f "$WORK/cmake_gcc/CMakeLists.txt" ] || { echo "error: slc generate produced no cmake_gcc/CMakeLists.txt" >&2; exit 1; }

# Overlay (on the generated copy only): the test's own .c/.h files replace
# the generated example sources; the wrapper header/config and the adapter
# source(s) this test lists are copied alongside.
cp "$ROOT/$TEST_DIR"/*.c "$ROOT/$TEST_DIR"/*.h "$WORK/"
mkdir -p "$WORK/wrapper/include"
cp "$ROOT/include/"*.h "$WORK/wrapper/include/"
EXTRA_SOURCES=""
for src in $WRAPPER_SOURCES; do
    cp "$ROOT/$src" "$WORK/wrapper/"
    EXTRA_SOURCES="$EXTRA_SOURCES../wrapper/$(basename "$src")\n    "
done

# Hook into the generated CMakeLists. The example's own sources live in the
# generated "slc" library target, so the wrapper include path and the build
# defines are added to that target too.
CML="$WORK/cmake_gcc/CMakeLists.txt"
# Optional per-test "defines" list in targets.yml.
TEST_DEFS="$(cfg test.defines 2>/dev/null | paste -sd' ' - || true)"
DEFS="$TARGET_MACRO $TEST_DEFS BUILD_ID=\"$BUILD_ID\" BUILD_VENDOR=\"$VENDOR\" BUILD_TEST=\"$TEST\""
sed -i \
  -e "s|^include($TEST.cmake)|&\ntarget_include_directories(slc PUBLIC ../wrapper/include)\ntarget_compile_definitions(slc PUBLIC $DEFS)|" \
  -e "s|# Add additional sources here|${EXTRA_SOURCES}|" \
  -e "s|# Add additional include paths here|../wrapper/include|" \
  -e "s|# Add additional macros here|$DEFS|" \
  "$CML"

echo "== cmake configure/build (build_id=$BUILD_ID) =="
(cd "$WORK/cmake_gcc" && cmake --workflow --preset project)

# The generated project names the ELF <test>.out; publish it as .elf.
BUILD_DIR="$WORK/cmake_gcc/build/base"
for f in "$TEST.out" "$TEST.hex" "$TEST.map"; do
    [ -f "$BUILD_DIR/$f" ] || { echo "error: $BUILD_DIR/$f not produced" >&2; exit 1; }
done
cp "$BUILD_DIR/$TEST.out" "$OUT/$TEST.elf"
cp "$BUILD_DIR/$TEST.hex" "$OUT/$TEST.hex"
cp "$BUILD_DIR/$TEST.map" "$OUT/$TEST.map"

echo "== artifacts =="
ls -la "$OUT/$TEST".*
