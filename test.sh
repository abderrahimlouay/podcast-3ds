#!/bin/sh
# Builds the modules for the PC, with memory checks, and runs every test. Needs CMake, GCC and Python 3.
set -e
cd "$(dirname "$0")"
python3 tests/check_layers.py
cmake -S . -B build-pc -DSANITIZE=ON >/dev/null
cmake --build build-pc -j 6 >build-pc/build.log 2>&1 || { cat build-pc/build.log; exit 1; }
grep -E 'warning:' build-pc/build.log || true
build-pc/core_test build-pc/core_test.db
