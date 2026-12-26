#!/bin/sh
# Builds the ldndroid daemon (native/ldndroid) for Android ABIs and stages it into the app's
# jniLibs as libldndroid.so, so the APK ships it and MainActivity can run it via "su" from
# nativeLibraryDir. MPL-2.0/AGPL-3.0 (see native/ldndroid/LICENSE.md).
#
# Usage:
#   scripts/build-ldndroid.sh [abi ...]   default: arm64-v8a (abi: arm64-v8a, armeabi-v7a, x86_64)
#   scripts/build-ldndroid.sh --host      quick host build for development (gcc/clang)
# Env:
#   ANDROID_HOME (or ANDROID_SDK_ROOT) + NDK (26.3.11579264 expected, like the app)
#   NDK_HOME overrides the NDK directory; LDND_CC overrides the compiler entirely.
set -e

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SRC="$HERE/../native/ldndroid"
APP="$HERE/../android/app"

# M5 modules are compiled in with their self-tests, so `ldndroid selftest [module]` works on
# the phone: each layer can be validated on its own, without a console.
ZSTD_SOURCES="third_party/zstd/lib/common/debug.c third_party/zstd/lib/common/entropy_common.c \
third_party/zstd/lib/common/error_private.c third_party/zstd/lib/common/fse_decompress.c \
third_party/zstd/lib/common/pool.c third_party/zstd/lib/common/threading.c \
third_party/zstd/lib/common/xxhash.c third_party/zstd/lib/common/zstd_common.c \
third_party/zstd/lib/decompress/huf_decompress.c third_party/zstd/lib/decompress/zstd_ddict.c \
third_party/zstd/lib/decompress/zstd_decompress.c \
third_party/zstd/lib/decompress/zstd_decompress_block.c"
TEST_SOURCES="test_ldn_keys.c test_ldn_appdata.c test_ldn_pia_crypto.c test_ldn_pia_modules.c \
test_ldn_pia_bridge.c"
SOURCES="main.c dispatch.c ldn_wire.c transport.c wifi_probe.c wifi.c ldn_crypto.c ldn_keys.c \
ldn_room.c ldn_appdata.c ldn_pia_crypto.c ldn_pia_message.c ldn_pia_link.c ldn_pia_session.c \
ldn_pia_bridge.c ldn_selftest.c ldn_advert_real.c $TEST_SOURCES $ZSTD_SOURCES"
# the vendored decoder only needs decompression, single-threaded, no legacy formats
DEFS="-I. -DZSTD_LEGACY_SUPPORT=0 -DZSTD_MULTITHREAD=0 -DZSTD_DISABLE_ASM"

host_build() {
    mkdir -p "$SRC/bin/host"
    # LDND_STATIC=1 links everything statically: the binary then runs on any x86_64 Linux,
    # including a live USB whose glibc is older than the one it was built against. That is what
    # makes a live session possible without a compiler on the stick (see host/live-usb.md).
    HOST_EXTRA=
    [ "${LDND_STATIC:-0}" = "1" ] && HOST_EXTRA=-static
    ( cd "$SRC" && ${LDND_CC:-cc} -O2 -Wall -Wextra $DEFS $HOST_EXTRA -o "$SRC/bin/host/ldndroid" $SOURCES )
    echo "ldndroid (host): $SRC/bin/host/ldndroid"
    # self-tests, one binary per module (the daemon runs the same functions on the phone)
    ( cd "$SRC" && ${LDND_CC:-cc} -O2 -Wall -Wextra $DEFS $HOST_EXTRA -DLDN_TEST_STANDALONE \
        -o "$SRC/bin/host/test_ldn_keys" test_ldn_keys.c ldn_keys.c ldn_crypto.c \
        ldn_appdata.c && \
      "$SRC/bin/host/test_ldn_keys" && \
      ${LDND_CC:-cc} -O2 -Wall -Wextra $DEFS $HOST_EXTRA -DLDN_TEST_STANDALONE \
        -o "$SRC/bin/host/test_ldn_appdata" test_ldn_appdata.c ldn_appdata.c && \
      "$SRC/bin/host/test_ldn_appdata" && \
      ${LDND_CC:-cc} -O2 -Wall -Wextra $DEFS $HOST_EXTRA -DLDN_TEST_STANDALONE \
        -o "$SRC/bin/host/test_ldn_pia_crypto" test_ldn_pia_crypto.c ldn_pia_crypto.c \
        ldn_crypto.c $ZSTD_SOURCES && "$SRC/bin/host/test_ldn_pia_crypto" )
    ( cd "$SRC" && ${LDND_CC:-cc} -O2 -Wall -Wextra $DEFS $HOST_EXTRA -DLDN_TEST_STANDALONE \
        -o "$SRC/bin/host/test_ldn_pia_modules" test_ldn_pia_modules.c ldn_pia_message.c \
        ldn_pia_link.c ldn_pia_session.c ldn_pia_crypto.c ldn_crypto.c $ZSTD_SOURCES \
        && "$SRC/bin/host/test_ldn_pia_modules" )
    # the bridge touches the room and the wire, so this test links them (still no radio)
    ( cd "$SRC" && ${LDND_CC:-cc} -O2 -Wall -Wextra $DEFS $HOST_EXTRA -DLDN_TEST_STANDALONE \
        -o "$SRC/bin/host/test_ldn_pia_bridge" test_ldn_pia_bridge.c ldn_pia_bridge.c \
        ldn_pia_session.c ldn_pia_message.c ldn_pia_link.c ldn_pia_crypto.c ldn_crypto.c \
        ldn_room.c ldn_appdata.c ldn_keys.c ldn_wire.c transport.c wifi.c wifi_probe.c \
        $ZSTD_SOURCES -lpthread && "$SRC/bin/host/test_ldn_pia_bridge" )
}

find_cc() {
    if [ -n "$LDND_CC" ]; then
        echo "$LDND_CC"
        return 0
    fi
    NDK="${NDK_HOME:-}"
    if [ -z "$NDK" ]; then
        SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
        if [ -n "$SDK" ] && [ -d "$SDK/ndk" ]; then
            NDK=$(ls -1d "$SDK"/ndk/* 2>/dev/null | sort -V | tail -1)
        fi
    fi
    if [ -z "$NDK" ] || [ ! -d "$NDK" ]; then
        echo "NDK non trovato: imposta ANDROID_HOME (con ndk/ dentro), NDK_HOME o LDND_CC." >&2
        return 1
    fi
    case "$1" in
        arm64-v8a)   TRIPLET=aarch64-linux-android26 ;;
        armeabi-v7a) TRIPLET=armv7a-linux-androideabi26 ;;
        x86_64)      TRIPLET=x86_64-linux-android26 ;;
        *) echo "ABI sconosciuta: $1" >&2; return 1 ;;
    esac
    ls "$NDK"/toolchains/llvm/prebuilt/*/bin/$TRIPLET-clang 2>/dev/null | head -1
}

if [ "$1" = "--host" ]; then
    host_build
    exit 0
fi

if [ $# -eq 0 ]; then set -- arm64-v8a; fi

for ABI in "$@"; do
    CC=$(find_cc "$ABI")
    [ -n "$CC" ] || exit 1
    mkdir -p "$SRC/bin/$ABI" "$APP/src/main/jniLibs/$ABI"
    ( cd "$SRC" && "$CC" -O2 -Wall -Wextra -o "$SRC/bin/$ABI/ldndroid" $SOURCES )
    cp "$SRC/bin/$ABI/ldndroid" "$APP/src/main/jniLibs/$ABI/libldndroid.so"
    echo "ldndroid ($ABI): $APP/src/main/jniLibs/$ABI/libldndroid.so"
done

echo "done: il demone viaggerà nell'APK (MainActivity lo lancia con 'su' da nativeLibraryDir)"
