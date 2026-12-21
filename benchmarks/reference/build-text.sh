#!/bin/sh
set -eu
cd "$(dirname "$0")"
src=../escape/ppmd
if [ -d /Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk ]; then
  set -- -isysroot /Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk "$@"
fi
mkdir -p obj
for f in "$src"/Ppmd8.c Ppmd8Enc.c Ppmd8Dec.c; do cc -I../refine -I"$src" "$@" -O3 -flto=thin -mcpu=native -fno-strict-aliasing -c "$f" -o obj/$(basename "$f" .c).o; done
c++ "$@" -I../refine -I"$src" -std=c++20 -O3 -flto=thin -mcpu=native codec.cpp obj/Ppmd8*.o -lz -pthread -o codec
