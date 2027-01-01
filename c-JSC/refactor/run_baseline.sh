#!/bin/sh
set -e
cd "$(dirname "$0")/.."
gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/xcjs xcjs.c -lm 2>&1 | tee /tmp/kkbuild.log | grep -E "error" | head -20 || true
./tests/run_tests.sh
for f in tests/probes/probe*.js; do ./build/xcjs "$f" >/tmp/probe_out.txt 2>&1; echo "PROBE $f"; done
echo BASELINE_OK
