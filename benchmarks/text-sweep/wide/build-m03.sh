set -e
cd "$(dirname "$0")"
cmake -S m03 -B m03-build -DCMAKE_OSX_SYSROOT="${SDKROOT:-$(xcrun --show-sdk-path)}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=17
cmake --build m03-build -j 1
