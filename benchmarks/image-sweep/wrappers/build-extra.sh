#!/bin/bash
# Builds extra lossless baselines into ./bin. Sources pinned in ./src; no system installs; <=3 jobs.
set -euo pipefail
cd "$(dirname "$0")"
if [ -z "${SDKROOT:-}" ]; then   # MacOSX27 SDK breaks the linker on this machine (see ../baselines/README.md)
  for s in /Library/Developer/CommandLineTools/SDKs/MacOSX26.sdk "$(xcrun --sdk macosx --show-sdk-path 2>/dev/null || true)"; do
    [ -d "$s" ] && { export SDKROOT=$s; break; }; done
fi
CC=${CC:-/usr/bin/cc}; CXX=${CXX:-/usr/bin/c++}
OPT="-O3 -mcpu=apple-m1 -DNDEBUG"
mkdir -p src bin build/obj build/inc/zstd
clone() { [ -d "src/$1" ] || git clone -q https://github.com/$2 "src/$1"; git -C "src/$1" fetch -q --depth 1 origin "$3" 2>/dev/null || true; git -C "src/$1" checkout -q "$3"; }
clone fpng richgel999/fpng 925796543b9d26b8edfcdcecd94c1dac280f29fc &
clone zstd facebook/zstd   f8745da6ff1ad1e7bab384bd1f9d742439278e99 &
clone lz4  lz4/lz4         ebb370ca83af193212df4dcbadcc5d87bc0de2f0 &
wait
clone zpng catid/Zpng      ead281baeaf83bfc45fc5eac61bd0e41a57b007a
# libzstd (single-threaded, no x86 asm) + liblz4 as static archives from source
ZS=$(ls src/zstd/lib/common/*.c src/zstd/lib/compress/*.c src/zstd/lib/decompress/*.c)
printf '%s\n' $ZS src/lz4/lib/lz4.c src/lz4/lib/lz4hc.c | xargs -P3 -I{} sh -c \
  'o=build/obj/$(echo {} | tr / _).o; '"$CC $OPT"' -DZSTD_DISABLE_ASM -Isrc/zstd/lib -Isrc/zstd/lib/common -c {} -o $o'
rm -f build/libzstd.a build/liblz4.a
ar rcs build/libzstd.a build/obj/src_zstd_*.o; ar rcs build/liblz4.a build/obj/src_lz4_*.o
# Zpng: build from a copy so "zstd/zstd.h" resolves to zstd 1.5.7, not Zpng's bundled 2018 copy
cp src/zstd/lib/zstd.h src/zstd/lib/zstd_errors.h build/inc/zstd/; cp src/zpng/zpng.cpp src/zpng/zpng.h build/
$CXX $OPT -std=c++17 -DFPNG_NO_SSE=1 -Iwrappers -Isrc/fpng/src wrappers/fpng_cli.cc src/fpng/src/fpng.cpp -o bin/fpng_cli &
$CXX $OPT -std=c++17 -Iwrappers -Ibuild/inc -Ibuild wrappers/zpng_cli.cc build/zpng.cpp build/libzstd.a -o bin/zpng_cli &
$CC  $OPT -std=c11 -Iwrappers -Isrc/zstd/lib -Isrc/lz4/lib wrappers/flz_cli.c build/libzstd.a build/liblz4.a -o bin/flz_cli &
wait
for b in fpng_cli zpng_cli flz_cli; do [ -x bin/$b ] || { echo "missing bin/$b" >&2; exit 1; }; done
echo "built: $(ls bin | tr "\n" " ")"
