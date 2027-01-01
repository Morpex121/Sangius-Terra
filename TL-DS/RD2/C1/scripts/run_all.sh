#!/usr/bin/env bash
# One-command reproduction relative to the unpacked base (MODEL_ONLY: base absent).
# From the directory that contains C1/ (or from inside C1/):
#   bash scripts/run_all.sh
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p out RESULTS
g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/main.cpp -o out/c1_sim
g++ -std=c++20 -O2 -Wall -Wextra -Iinclude -Itests tests/test_negative.cpp -o out/test_negative
./out/c1_sim --json RESULTS/minimal.json > /dev/null
python3 ref/reference.py > RESULTS/python_reference.json
python3 scripts/crosscheck.py
./out/test_negative | tee RESULTS/negative_control.log
echo "OK"
