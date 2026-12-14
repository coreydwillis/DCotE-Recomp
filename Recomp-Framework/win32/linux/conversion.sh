#!/bin/sh
# Makes the conversion folder of an app (runtime/convert32.h). From the folder win32:
#   linux/conversion.sh PROGRAM FOLDER CLANG_RESOURCES [PATCHES]
set -eu
program=$1 out=$2 clang=$3 patches=${4-}
rm -rf "$out"
mkdir -p "$out/gen_include" "$out/runtime" "$out/clang/include"
nm -D --defined-only "$program" | awk '$3 ~ /^I_/ { print $3 }' | sort > "$out/provided.txt"
test -s "$out/provided.txt"
if [ -n "$patches" ]; then cp "$patches" "$out/patches.txt"; fi
cp gen_include/*.h "$out/gen_include/"
cp runtime/cpu32.h runtime/tables32.h "$out/runtime/"
cp "$clang"/include/stddef.h "$clang"/include/stdint.h "$clang"/include/__stddef_*.h "$out/clang/include/"
# the flags of win32.mk (GEN_FLAGS), for this kind of processor
printf '%s\n' -O2 --target=x86_64-linux-gnu -fPIC -nostdlibinc -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-label \
    -Wno-parentheses-equality -Wno-tautological-constant-out-of-range-compare > "$out/cflags"
printf '%s\n' -shared > "$out/ldflags"
# the conversion ID: a hash of everything that changes the result. A new one makes the app convert the game again
id=$({ cat convert/translate32.c convert/translate32.h; find "$out" -type f | LC_ALL=C sort | xargs -d '\n' cat; } | sha256sum | cut -c1-16)
echo "$id" > "$out/id"
