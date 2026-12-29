# REPRODUCE — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1

Requirements: Windows, clang++ 23.1.1, Python 3.14+; no UE/GPU required.

From package directory `Game/docs/R&D/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1/`
(PowerShell; use backtick continuation or one line per command):

```
clang++ -std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter tools/adaptive_bench.cpp -o tools/bin/adaptive_bench.exe -lpsapi

clang++ -std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter tools/adaptive_mutations.cpp -o tools/bin/adaptive_mutations.exe

$lines = & tools/bin/adaptive_bench.exe
$lines | Set-Content -Encoding ascii evidence/bench-raw.ndjson
$mlines = & tools/bin/adaptive_mutations.exe
$mlines | Set-Content -Encoding ascii evidence/mutations-raw.ndjson
python tools/analyze_bench.py > evidence/analysis-summary.json
python tools/make_manifest.py
python tests/test_package.py
```

Single-experiment smoke run: `tools/bin/adaptive_bench.exe E2` (E1..E10;
without argument runs all 46 result rows + meta).
Expected: mutation summary 18/18 detected, 10/10 controls pass; acceptance
A5 energy clause false (recorded), A12 E2 adaptive negative; `tests/test_package.py`
prints `RESULT: PASS`.
Timings vary with host load; parity/determinism/hashes and conservation metrics
are the reproducibility anchors. No production command, UE build or GPU run is
part of reproduction.
