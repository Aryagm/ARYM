#!/bin/sh
set -eu
src=.tools/ppm-src/pyppmd-1.3.3/src/lib/ppmd
cc -isysroot /Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk -O3 -mcpu=native -fno-strict-aliasing -I"$src" publish/ppm.c "$src"/Ppmd8*.c -o publish/bin/ppm
