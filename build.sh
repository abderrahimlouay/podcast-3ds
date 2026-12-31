#!/bin/sh
# Builds for the 3DS in devkitPro's container. Until phase 3 brings the app, it makes a network test: build-3ds/podcast-probe.3dsx.
set -e
root=$(cd "$(dirname "$0")" && pwd)
docker run --rm --user "$(id -u):$(id -g)" -v "$root:$root" -w "$root" devkitpro/devkitarm:latest sh -ec "
    cmake -S . -B build-3ds -G Ninja -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/3DS.cmake >/dev/null
    cmake --build build-3ds -- -j 4"
python3 "$root/tools/check3dsx.py" "$root/build-3ds/podcast-probe.3dsx" # Luma3DS would refuse to start a program that fails this
