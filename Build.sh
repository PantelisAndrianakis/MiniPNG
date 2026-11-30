#!/bin/sh
# Builds MiniPNG and Tests into the Bin folder.
# Debian/Ubuntu packages: build-essential cmake
set -e
cd "$(dirname "$0")"
cmake -S . -B Build -DCMAKE_BUILD_TYPE=Release
cmake --build Build --parallel
./Bin/Tests
echo "Build complete. Output: $(pwd)/Bin"
