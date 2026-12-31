#!/bin/sh
# Builds for the 3DS in devkitPro's container. Until phase 3 brings the app, this only proves that the modules compile.
set -e
root=$(cd "$(dirname "$0")" && pwd)
docker run --rm --user "$(id -u):$(id -g)" -v "$root:$root" -w "$root" devkitpro/devkitarm:latest sh -ec "
    cmake -S . -B build-3ds -G Ninja -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/3DS.cmake >/dev/null
    cmake --build build-3ds -- -j 4"
