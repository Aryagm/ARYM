#!/bin/sh
set -eu
cd "$(dirname "$0")"
: "${BSC_INCLUDE:?directory containing libbsc.h}" "${BSC_LIB:?path to libbsc.a}" "${OMP_LIB:?path to OpenMP library}"
obj=$(mktemp -d)
trap 'rm -rf "$obj"' EXIT
for f in ppmd/Ppmd8*.c; do
  "${CC:-clang}" -O3 -mcpu=native -fno-strict-aliasing -DNDEBUG -c "$f" -o "$obj/$(basename "$f").o"
done
"${CXX:-clang++}" -std=gnu++20 -mcpu=native -O3 -DNDEBUG -DARYM_BSC -Ippmd -I. -I"$BSC_INCLUDE" codec.cpp "$obj"/*.o "$BSC_LIB" "$OMP_LIB" -lz -o "${OUT:-arym}"
