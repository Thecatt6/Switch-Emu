#!/bin/sh
# Builds mGBA's core (the same sources as the desktop build, including the RFU driver and the
# ESP32 backend) as a static library per Android ABI, into android/core/<abi>/
# (libmgba.a plus the generated include/mgba/flags.h that the app compiles against).
#
# POSIX port of upstream src/platform/android-ldn/build-core-android.cmd.
#
# Usage:
#   scripts/build-core-android.sh [abi ...]        default: arm64-v8a
# Env:
#   ANDROID_HOME (or ANDROID_SDK_ROOT)  the Android SDK folder (required)
#   NDK_VERSION                         default 26.3.11579264
#   CMAKE_VERSION                       default 3.22.1 (SDK component that also ships ninja)
set -e

SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
if [ -z "$SDK" ]; then
    echo "Set ANDROID_HOME to the Android SDK folder (or ANDROID_SDK_ROOT)." >&2
    exit 1
fi
NDK_VERSION="${NDK_VERSION:-26.3.11579264}"
CMAKE_VERSION="${CMAKE_VERSION:-3.22.1}"

CMAKE="$SDK/cmake/$CMAKE_VERSION/bin/cmake"
NINJA="$SDK/cmake/$CMAKE_VERSION/bin/ninja"
NDK="$SDK/ndk/$NDK_VERSION"

for tool in "$CMAKE" "$NINJA" "$NDK/build/cmake/android.toolchain.cmake"; do
    if [ ! -e "$tool" ]; then
        echo "Missing: $tool" >&2
        echo "Install the SDK components first, e.g.:" >&2
        echo "  sdkmanager \"ndk;$NDK_VERSION\" \"cmake;$CMAKE_VERSION\" \"platforms;android-34\" \"build-tools;34.0.0\"" >&2
        exit 1
    fi
done

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SRC="$HERE/../mgba"
OUT="$HERE/../android"

if [ $# -eq 0 ]; then set -- arm64-v8a; fi

case "$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)" in
    ''|*[!0-9]*) JOBS=4 ;;
    *) JOBS=$(getconf _NPROCESSORS_ONLN) ;;
esac

for ABI in "$@"; do
    echo "=== $ABI"
    "$CMAKE" -S "$SRC" -B "$OUT/core-build/$ABI" -G Ninja \
        -DCMAKE_MAKE_PROGRAM="$NINJA" \
        -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI="$ABI" -DANDROID_PLATFORM=android-26 -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_QT=OFF -DBUILD_SDL=OFF -DBUILD_LIBRETRO=OFF -DBUILD_SHARED=OFF -DBUILD_STATIC=ON \
        -DBUILD_GL=OFF -DBUILD_GLES2=OFF -DBUILD_GLES3=OFF -DBUILD_HEADLESS=OFF -DBUILD_EXAMPLE=OFF \
        -DBUILD_TEST=OFF -DBUILD_SUITE=OFF -DBUILD_PERF=OFF -DBUILD_UPDATER=OFF \
        -DUSE_LDND=OFF -DUSE_PNG=OFF -DUSE_ZLIB=ON -DUSE_LIBZIP=OFF -DUSE_MINIZIP=OFF \
        -DUSE_SQLITE3=OFF -DUSE_LZMA=OFF -DUSE_ELF=OFF -DUSE_EDITLINE=OFF -DUSE_DISCORD_RPC=OFF \
        -DUSE_JSON_C=OFF -DUSE_FFMPEG=OFF -DENABLE_SCRIPTING=OFF -DBUILD_PYTHON=OFF \
        -DM_CORE_GB=ON -DM_CORE_GBA=ON -DDISABLE_FRONTENDS=ON
    "$CMAKE" --build "$OUT/core-build/$ABI" -j "$JOBS"
    mkdir -p "$OUT/core/$ABI/include/mgba"
    cp "$OUT/core-build/$ABI/libmgba.a" "$OUT/core/$ABI/libmgba.a"
    cp "$OUT/core-build/$ABI/include/mgba/flags.h" "$OUT/core/$ABI/include/mgba/flags.h"
done

echo "done: $(ls -d "$OUT"/core/*/ | tr '\n' ' ')"
