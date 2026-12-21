#!/bin/bash
# Builds the baseline codec CLIs into ./bin from sources in ./src (cloned by fetch step below).
# No system installs; everything stays under images/next/baselines. Max 3 parallel jobs.
set -euo pipefail
cd "$(dirname "$0")"
B=$PWD
# The default MacOSX27 SDK's .tbd files break the Apple linker on this machine
# ("unknown architecture arm64e.x1-macos"); pin an older SDK unless overridden.
if [ -z "${SDKROOT:-}" ]; then
  for s in /Library/Developer/CommandLineTools/SDKs/MacOSX26.sdk "$(xcrun --sdk macosx --show-sdk-path 2>/dev/null || true)"; do
    [ -d "$s" ] && { export SDKROOT=$s; break; }
  done
fi
CC=${CC:-/usr/bin/cc}; CXX=${CXX:-/usr/bin/c++}
OPT="-O3 -mcpu=apple-m1 -DNDEBUG"
mkdir -p src bin build
clone() { [ -d "src/$1" ] || git clone -q https://github.com/$2 "src/$1"; git -C "src/$1" checkout -q "$3"; }
clone charls team-charls/charls      9c0a42b0d89432dbc4880b1e574711c9559198d8 &
clone qoi    phoboslab/qoi           ffb2d2cb74a1de60819b21b939f7209aa53e91c1 &
clone qoir   nigeltao/qoir           ce7b583beb123d897c4f20e436a2cb9d6d40e477 &
wait
clone fpnge  veluca93/fpnge          731e17d30e48f6cf0661e481dd5e519a775d5ab1 &
clone stb    nothings/stb            21866938dc8288aec83f31bb02e655a0d3847cd7 &
clone simde  simd-everywhere/simde   71814ef81bb2ea6b20e6d69d5874beafb34b3ae6 &
wait

# CharLS static lib
cmake -S src/charls -B build/charls -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
  -DCHARLS_BUILD_TESTS=OFF -DCHARLS_BUILD_SAMPLES=OFF -DCHARLS_BUILD_FUZZ_TEST=OFF -DCHARLS_INSTALL=OFF \
  -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" -DCMAKE_OSX_SYSROOT="$SDKROOT" >/dev/null
ninja -C build/charls -j3 >/dev/null

# FPNGE: upstream is x86-only (#error without SSE4.1). Build-time copy swaps <immintrin.h>
# for SIMDe and enables the SSE4.1 + PCLMUL path; algorithm and bitstream unchanged.
mkdir -p build/fpnge
sed -e 's|^#if defined(__AVX2__) \|\| defined(__SSE4_1__)$|#if 1 /* arm64: SIMDe */|' \
    -e 's|^#include <immintrin.h>$|#include "fpnge_simde_shim.h"|' \
    -e 's|^#ifdef __PCLMUL__$|#if 1 /* arm64: SIMDe clmul */|' \
    src/fpnge/fpnge.cc > build/fpnge/fpnge.cc
grep -q fpnge_simde_shim.h build/fpnge/fpnge.cc || { echo "fpnge patch failed" >&2; exit 1; }

$CC  $OPT -std=c99 -Isrc/qoi wrappers/qoi_cli.c -o bin/qoi_cli &
$CC  $OPT -std=c11 -Isrc/qoir/src wrappers/qoir_cli.c -o bin/qoir_cli &
$CXX $OPT -std=c++17 -Isrc/charls/include -DCHARLS_STATIC wrappers/charls_cli.cc build/charls/libcharls.a -o bin/charls_cli &
wait
$CXX $OPT -std=c++17 -Wno-deprecated-declarations -Iwrappers -Isrc/simde -Isrc/fpnge -Isrc/stb \
  build/fpnge/fpnge.cc wrappers/fpnge_cli.cc -o bin/fpnge_cli
echo "built: $(ls bin | tr '\n' ' ')"
