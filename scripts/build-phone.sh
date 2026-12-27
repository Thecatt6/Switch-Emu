#!/bin/sh
# Builds ldndroid ON THE PHONE (Termux + clang), so a change costs one command instead of a
# download, an extraction and a chmod. The binary lands where the daemon is already run from.
#
# Usage (from the repository root, inside Termux):
#   sh scripts/build-phone.sh            build and install into /data/local/tmp/ldndroid
#   sh scripts/build-phone.sh --test     also run the self-tests that need no radio
# Env:
#   LDND_OUT   destination (default /data/local/tmp/ldndroid)
#   LDND_CC    compiler (default: first of clang, cc, gcc)
#
# Why clang and not the NDK: Termux's clang targets Android/bionic directly, which is exactly what
# this daemon needs (netlink, nl80211, AF_PACKET). The NDK is only required for the APK build.
set -e

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SRC="$HERE/../native/ldndroid"
OUT=${LDND_OUT:-/data/local/tmp/ldndroid}
# Termux (app user) cannot write /data/local/tmp: build next to the home directory and print the
# one command that installs it as root, instead of failing on a permission error.
INSTALL_LATER=""
if ! ( : > "$OUT.writecheck" ) 2>/dev/null; then
    rm -f "$OUT.writecheck"
    OUT="${PREFIX:-$HOME}/tmp/ldndroid"
    mkdir -p "$(dirname -- "$OUT")"
    INSTALL_LATER="1"
else
    rm -f "$OUT.writecheck"
fi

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
DEFS="-I. -DZSTD_LEGACY_SUPPORT=0 -DZSTD_MULTITHREAD=0 -DZSTD_DISABLE_ASM"

if [ -n "$LDND_CC" ]; then
    CC=$LDND_CC
else
    for candidate in clang cc gcc; do
        if command -v "$candidate" >/dev/null 2>&1; then CC=$candidate; break; fi
    done
fi
if [ -z "$CC" ]; then
    echo "build-phone: nessun compilatore. In Termux: pkg install clang" >&2
    exit 1
fi

echo "build-phone: compilatore $CC, destinazione $OUT"
cd "$SRC"
$CC -O2 -Wall -Wextra $DEFS -o "$OUT.new" $SOURCES
chmod 755 "$OUT.new"
mv "$OUT.new" "$OUT"
echo "build-phone: $OUT aggiornato ($(ls -l "$OUT" | awk '{print $5}') byte)"
if [ -n "$INSTALL_LATER" ]; then
    echo "build-phone: per installarlo nel percorso del demone:"
    echo "  su -c \"cp '$OUT' /data/local/tmp/ldndroid && chmod 755 /data/local/tmp/ldndroid\""
fi

if [ "$1" = "--test" ]; then
    for test in test_ldn_keys test_ldn_appdata test_ldn_pia_crypto test_ldn_pia_modules \
                test_ldn_pia_bridge; do
        $CC -O2 $DEFS -DLDN_TEST_STANDALONE -o "$OUT.$test" "$test.c" \
            ldn_crypto.c ldn_keys.c ldn_appdata.c ldn_pia_crypto.c ldn_pia_message.c \
            ldn_pia_link.c ldn_pia_session.c ldn_pia_bridge.c ldn_wire.c $ZSTD_SOURCES
        "$OUT.$test" >/dev/null && echo "build-phone: $test OK"
        rm -f "$OUT.$test"
    done
fi
