#!/bin/sh
# Builds nevabpf, the BPF loader installed as /system/bin/bpfloader (bug report 02).
# Needs clang and ld.lld (Apple clang + Homebrew lld work). Freestanding: no NDK, no libc.
#   ./build.sh                 # writes ../../../../bin/nevabpf
#   OUT=/tmp/nevabpf ./build.sh
# The shipped bin/nevabpf was built this way with Apple clang 21. Rebuilding with the same
# compiler gives identical .text/.rodata/.data; only the .comment section (compiler version) differs.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${OUT:-$HERE/../../../../bin/nevabpf}
LLD=${LLD:-$(command -v ld.lld)}
CLANG=${CLANG:-clang}
"$CLANG" -target aarch64-linux-gnu --ld-path="$LLD" -static -nostdlib \
    -O2 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic \
    "$HERE/nevabpf.c" -o "$OUT"
chmod 755 "$OUT"
echo "built $OUT"
