#!/bin/sh
set -eu
cd "$(dirname "$0")"
sdk=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk
if test -d "$sdk"; then set -- -isysroot "$sdk"; fi
c++ "$@" -std=c++20 -O3 -mcpu=native codec.cpp -lz -pthread -o codec
