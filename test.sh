#!/bin/sh
# Builds the modules for the PC, with memory checks, and runs every test. Needs CMake, GCC, Python 3, ffmpeg, curl (libcurl4-openssl-dev) opusfile (libopusfile-dev), libpng-dev and libjpeg-dev (with libjpeg-progs).
set -e
cd "$(dirname "$0")"
python3 tests/check_layers.py
python3 tests/check_words.py
cmake -S . -B build-pc -DSANITIZE=ON $CMAKE_ARGS >/dev/null
cmake --build build-pc -j 6 >build-pc/build.log 2>&1 || { cat build-pc/build.log; exit 1; }
grep -E 'warning:' build-pc/build.log || true
python3 tests/check_net.py build-pc/podcast & # half a minute, because one server stays silent
net=$!
python3 tests/check_audio.py build-pc/audio_test &
audio=$!
python3 tests/check_stream.py build-pc/stream_test &
stream=$!
python3 tests/check_picture.py build-pc/picture_test &
picture=$!
build-pc/page_test || { wait; exit 1; }
build-pc/sd_test build-pc/sd_test.db || { wait; exit 1; }
build-pc/core_test build-pc/core_test.db || { wait; exit 1; }
wait $stream || { wait; exit 1; }
wait $picture || { wait; exit 1; }
wait $audio || { wait; exit 1; }
wait $net
