#!/bin/sh
# Builds the wakelock shims for arm64 Android without an NDK:
#   libhardware_legacy.so  (wakelocks + uevent functions)
#   libpower.so            (wakelocks only)
# Needs: LLVM clang + ld.lld (e.g. Homebrew llvm, lld) and the phone libc.so and liblog.so
# (adb pull /system/lib64/libc.so; adb pull /system/lib64/liblog.so) in $SYSROOT.
#   SYSROOT=/path/to/pulled/libs OUTDIR=/path/to/out ./build.sh
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
LLVM=${LLVM:-/opt/homebrew/opt/llvm/bin}
LLD=${LLD:-$(command -v ld.lld)}
: "${SYSROOT:?set SYSROOT to a directory holding the phone libc.so and liblog.so}"
OUTDIR=${OUTDIR:-$HERE/out}
mkdir -p "$OUTDIR"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

build() { # $1 = soname, $2 = extra cflags
    "$LLVM/clang" -target aarch64-linux-android30 -O2 -fPIC -ffreestanding -fno-builtin \
        -fno-stack-protector -fvisibility=hidden -Wall -Wextra -Werror $2 \
        -c "$HERE/wlshim.c" -o "$TMP/$1.o"
    "$LLD" -shared --soname="$1" -z now -z relro -z noexecstack \
        --hash-style=both --build-id=sha1 --no-undefined -z max-page-size=4096 \
        -o "$OUTDIR/$1" "$TMP/$1.o" "$SYSROOT/libc.so" "$SYSROOT/liblog.so"
    echo "built $OUTDIR/$1"
}
build libhardware_legacy.so ""
build libpower.so "-DWLSHIM_NO_UEVENT"
