#!/bin/bash
# Gets what the Linux version needs that a distribution doesn't have, into a folder: SDL 3 and FFmpeg (built here),
# DXVK, and the compiler that the app runs on the player's computer. deps.sh FOLDER
# Needs cmake, ninja, nasm, curl, zstd, and the headers that SDL 3 lists in docs/README-linux.md.
set -euo pipefail
out=$(mkdir -p "$1" && cd "$1" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
get() {   # <file> <SHA-256> <address>
    curl -fsSL --retry 3 --connect-timeout 20 -o "$1" "$3"
    echo "$2  $1" | sha256sum -c
}

if [ ! -f "$out/lib/libSDL3.so.0" ]; then
    get sdl.tar.gz 60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427 \
        https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
    tar -xf sdl.tar.gz
    cmake -G Ninja -S SDL3-3.4.22 -B sdl -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$out" -DCMAKE_INSTALL_LIBDIR=lib \
        -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_STATIC=OFF -DSDL_INSTALL_DOCS=OFF
    ninja -C sdl install
    cp SDL3-3.4.22/LICENSE.txt "$out/SDL3-license.txt"
fi

# the same FFmpeg and the same parts of it as on macOS (ffmpeg.mk)
if [ ! -f "$out/lib/libavcodec.so" ]; then
    git init -q ffmpeg
    git -C ffmpeg fetch -q --depth 1 https://github.com/FFmpeg/FFmpeg 3a0867c2bfda4a4d4309ca1a8cbdc6175e67f587
    git -C ffmpeg checkout -q FETCH_HEAD
    mkdir ffmpeg-build
    (cd ffmpeg-build && ../ffmpeg/configure --prefix="$out" --enable-shared --disable-static --enable-pic --disable-programs --disable-doc \
        --disable-network --disable-autodetect --disable-everything --disable-avdevice --disable-avfilter --enable-demuxer=asf \
        --enable-decoder=wmv1,wmv2,wmv3,wmv3image,vc1,vc1image,msmpeg4v3,wmav1,wmav2,wmapro,wmavoice,wmalossless,pcm_s16le \
        --enable-parser=vc1 --enable-swscale --enable-swresample && make -s -j"$(nproc)" install)
    cp ffmpeg/COPYING.LGPLv2.1 "$out/FFmpeg-license.txt"
fi

if [ ! -d "$out/dxvk" ]; then
    get dxvk.tar.gz 506fa1ea5bb6ce9a89e11436f7ab5191bc0196e8a577e0cf0b16a45bbc9991b7 \
        https://github.com/doitsujin/dxvk/releases/download/v3.1.1/dxvk-native-3.1.1-steamrt-sniper.tar.gz
    mkdir dxvk && tar -xf dxvk.tar.gz -C dxvk
    curl -fsSL --retry 3 -o dxvk/LICENSE https://raw.githubusercontent.com/doitsujin/dxvk/v3.1.1/LICENSE
    mv dxvk "$out/dxvk"
fi

# clang and lld of LLVM's own release, the version that the macOS app has
if [ ! -x "$out/llvm/bin/clang" ]; then
    get llvm.tar.zst 59e14234f145927f982b50627e8bafaf2fca50151b7d973d6a0b40796ddcfe9a \
        https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.6/LLVM-23.1.6-Linux-X64.tar.zst
    mkdir llvm "$work/release"
    tar -I 'zstd --long=31' -xf llvm.tar.zst -C release --strip-components=1 --wildcards '*/bin/clang' '*/bin/clang-23' '*/bin/lld' '*/bin/ld.lld' '*/lib/clang/23/include/*'
    mkdir -p "$out/llvm/bin" "$out/llvm/lib/clang/23"
    cp -L release/bin/clang "$out/llvm/bin/clang"
    cp -L release/bin/ld.lld "$out/llvm/bin/ld.lld"
    strip "$out/llvm/bin/"*
    cp -R release/lib/clang/23/include "$out/llvm/lib/clang/23/"
    curl -fsSL --retry 3 -o "$out/llvm/LICENSE.TXT" https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-23.1.6/llvm/LICENSE.TXT
fi
ldd "$out/llvm/bin/clang" "$out/llvm/bin/ld.lld"
ls -lh "$out/llvm/bin"
