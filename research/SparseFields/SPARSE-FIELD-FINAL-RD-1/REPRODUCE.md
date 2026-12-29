# REPRODUCE — SPARSE-FIELD-FINAL-RD-1

Requirements: Windows, clang++ 23.1.1, Python 3.14+; no UE/GPU required.

From package directory `Game/docs/R&D/SPARSE-FIELD-FINAL-RD-1/` (PowerShell;
put each command on one line):

```
clang++ -std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter tools/sparse_bench.cpp -o tools/bin/sparse_bench.exe -lpsapi
clang++ -std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter tools/sparse_mutations.cpp -o tools/bin/sparse_mutations.exe
$lines = & tools/bin/sparse_bench.exe
$lines | Set-Content -Encoding ascii evidence/bench-raw.ndjson
$mlines = & tools/bin/sparse_mutations.exe
$mlines | Set-Content -Encoding ascii evidence/mutations-raw.ndjson
python tools/analyze_bench.py | Set-Content -Encoding ascii evidence/analysis-summary.json
python tools/make_mutation_doc.py
python tools/make_manifest.py
python tests/test_package.py
```

Single-experiment smoke: `tools/bin/sparse_bench.exe E1` (E1..E12; E5 and E11
share the E5 emitter). Expected: 58 result rows + meta; 20/20 mutants detected;
18/18 positive controls pass; acceptance S1–S12 PASS; `tests/test_package.py`
prints `RESULT: PASS`.
Timings vary with host load; parity/determinism/hashes and conservation/residual
metrics are the reproducibility anchors. No production or UE/GPU command is
part of reproduction.
