set -e
export SDKROOT="${SDKROOT:-$(xcrun --show-sdk-path)}"
mkdir -p extraobj
cd extraobj
clang -O3 -mcpu=native -DNDEBUG -c ../fl2/*.c
clang++ -std=c++17 -O3 -mcpu=native -DNDEBUG -fno-strict-aliasing -I../ham/include -I../ham/lzhamdecomp -I../ham/lzhamcomp -c ../ham/lzhamdecomp/*.cpp ../ham/lzhamcomp/lzham_{lz*,match*,pthread*}.cpp ../ham/lzhamlib/*.cpp
clang++ -std=c++17 -O3 -mcpu=native ../extra.cpp *.o -o ../extra
