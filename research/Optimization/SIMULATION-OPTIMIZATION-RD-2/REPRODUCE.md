# REPRODUCE — SIMULATION-OPTIMIZATION-RD-2

Requirements: Windows, clang++ (LLVM 23.1.1) on PATH, Python 3.14+, no UE/GPU needed.

From package directory `Game/docs/R&D/SIMULATION-OPTIMIZATION-RD-2/` (PowerShell):

```
clang++ -std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math `
  -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter `
  tools/sph_opt_bench.cpp -o tools/bin/sph_opt_bench.exe -lpsapi

clang++ -std=c++17 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra `
  -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter `
  tools/sph_mutations.cpp -o tools/bin/sph_mutations.exe

$lines = & tools/bin/sph_opt_bench.exe
$lines | Set-Content evidence/sph-opt-raw.ndjson -Encoding ascii
$mlines = & tools/bin/sph_mutations.exe
$mlines | Set-Content evidence/sph-mutations-raw.ndjson -Encoding ascii
python tools/analyze_bench.py > evidence/analysis-summary.json
python tools/make_manifest.py
python tests/test_package.py
```

Expected: golden bitwise true; all static/dynamic `parity` true; mutation summary
`14/14` with `controls_pass=true`; `tests/test_package.py` prints `RESULT: PASS`.
Timings vary with host load; ratios and parity are the reproducibility anchors.

Note: if replacing an already committed `evidence/analysis-summary.json` with
PowerShell redirection on Windows PowerShell 5, write ASCII/UTF-8 explicitly
(`Set-Content -Encoding ascii`) so JSON parsers do not see UTF-16 BOM.
