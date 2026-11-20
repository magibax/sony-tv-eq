#!/usr/bin/env bash
# Build and run the PC simulation of the bench test (needs only g++).
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
# The bench uses remote code 0xA5 (12 bits), the code fake_tv sends.
sed -e 's/IR_TOGGLE_CODE = 0x000;/IR_TOGGLE_CODE = 0xA5;/' \
    -e 's/IR_TOGGLE_BITS = 0;/IR_TOGGLE_BITS = 12;/' \
    ../../sony_tv_eq/sony_tv_eq.ino > build/eq_bench.ino
grep -q 'IR_TOGGLE_CODE = 0xA5;' build/eq_bench.ino
grep -q 'IR_TOGGLE_BITS = 12;' build/eq_bench.ino
g++ -std=c++17 -Wall -Wextra -Wno-unused-parameter -I. -Ibuild -o build/bench_sim bench_sim.cpp
./build/bench_sim "$@"
