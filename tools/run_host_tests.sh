#!/usr/bin/env bash
# Runs the hardware-free checks (message formats, timer state machine, crossing
# detector, battery levels, display encoding) on this computer. Needs a C++17 compiler.
set -euo pipefail
cd "$(dirname "$0")/.."
out="$(mktemp -d)/host_tests"
c++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Ilib/gate_protocol -Ilib/timing_core -Ilib/device_status -Ilib/tm1637_display \
    tools/host_tests/host_tests.cpp -o "$out"
"$out"
