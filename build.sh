#!/bin/sh
# Builds for the 3DS in devkitPro's container. Makes the app, build-3ds/podcast-3ds.3dsx, and a network test, podcast-probe.3dsx.
set -e
root=$(cd "$(dirname "$0")" && pwd)
docker run --rm --user "$(id -u):$(id -g)" -v "$root:$root" -w "$root" devkitpro/devkitarm:latest sh -ec "
    cmake -S . -B build-3ds -G Ninja -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/3DS.cmake >/dev/null
    cmake --build build-3ds -- -j 4"
for name in podcast-3ds podcast-probe; do # Luma3DS would refuse to start a program that fails this
    python3 "$root/tools/check3dsx.py" "$root/build-3ds/$name.3dsx"
done
