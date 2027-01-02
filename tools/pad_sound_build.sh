#!/bin/sh
# Makes src/pad_sound_code.h out of tools/pad_sound_code.c. Needs clang 18 and its tools.
set -e
cd "$(dirname "$0")/.."
t=$(mktemp -d)
${CLANG:-clang-18} --target=x86_64-unknown-freebsd -O2 -ffreestanding -fPIC -mno-sse -fno-stack-protector \
    -fno-jump-tables -fno-vectorize -fno-slp-vectorize -fno-builtin -fno-asynchronous-unwind-tables \
    -fcf-protection=none -Wall -Wextra -c tools/pad_sound_code.c -o "$t/o"
${OBJDUMP:-llvm-objdump-18} -r "$t/o" | grep -q R_X86 && { echo "it refers to something outside"; exit 1; }
{
    echo "/* Made by tools/pad_sound_build.sh out of tools/pad_sound_code.c. */"
    for f in set create out outs; do
        ${OBJCOPY:-llvm-objcopy-18} -O binary --only-section=.text.ps_$f "$t/o" "$t/$f"
        echo "static const unsigned char ps_${f}_code[] = {"
        od -An -v -tx1 "$t/$f" | sed 's/ \([0-9a-f][0-9a-f]\)/ 0x\1,/g; s/^/   /'
        echo "};"
    done
} > src/pad_sound_code.h
