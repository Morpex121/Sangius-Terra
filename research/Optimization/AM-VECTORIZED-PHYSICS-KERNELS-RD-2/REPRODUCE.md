# REPRODUCE — AM-VECTORIZED-PHYSICS-KERNELS-RD-2

Offline CPU only; no UE/UBT/Editor/Monolith/GPU required or invoked.

## One-command run (from package directory)
```powershell
Set-Location Game/docs/R&D/AM-VECTORIZED-PHYSICS-KERNELS-RD-2
python tools\run_all.py
python -m unittest discover -s tests -v
```

`run_all.py`:
1. Compiles into git-ignored `tools/bin/` with clang++ 23.1.1:
   `vec_bench.cpp` (forced scalar `-O3 -fno-vectorize -fno-slp-vectorize -ffp-contract=off
   -fno-fast-math`; O3 autovec `-O3 -ffp-contract=off -fno-fast-math`; fast-math `-O3 -ffast-math`
   separate), `gravity_rd2.cpp` (scalar/O3), `loads_rd2.cpp` (scalar/O3), `e2e_bench.cpp`
   (scalar/O3), `mutations_rd2.cpp` (+`-DMUT_NO_SINK` DCE), `kernel_tests.cpp` (+ASan build
   using LLVM runtime DLL directory on PATH); common `-std=c++17 -march=native -mfma -mf16c`.
2. Writes vectorization reports (clang `-Rpass=loop-vectorize/-missed/-analysis`) to
   `evidence/vectorization_reports.txt` and asm excerpts to `evidence/asm/`.
3. Collects `evidence/hardware.json` (CPU/clocks/power scheme/thermal-zone attempt; thermal
   sensor may be NOT_RUN) and `evidence/pins.json` (real git object checks, RD1 manifest
   blob/hash verification, production diff empty, source blob pins).
4. Runs vec/gravity/loads raw JSON, e2e base/o3 3 repeats, mutations 3 repeats + DCE repeats,
   kernel_tests, pinned SPH known-fail check (`run_known_fails.py`, read-only import from
   `Game-SPH-ADAPTIVE-WATER-RD-1/.../tools/awlib`), and `tools/analyze_rd2.py`.
5. Writes `KERNEL-BENCHMARKS.csv`, `GRAVITY-BENCHMARKS.csv`, `ACCURACY-MATRIX.csv`,
   `END-TO-END-BENCHMARKS.csv`, and `evidence/*-summary.json`, `evidence/verdicts.json`.

Timings are machine/run dependent; run_all overwrites evidence/CSVs. After a fresh run
regenerate manifest: `python tools\make_manifest.py --content-sha <content commit>`, then
commit manifest and handoff record. Tests assert SPEC freeze/hashes, pins/RD1 manifest real
blobs, Gate A reproduction/anomaly resolution, tail/unaligned/kernel guard tests, sanitizer
PASS, Gate D strict/candidate separation and known-red preservation, gravity RD1 verdicts +
local-frame/rebase/rsqrt/BH, e2e determinism/sizes/holdout/AVX/stages, 12 mutations x3 runs,
and required deliverables. No FPS/GPU/UE claims; status `REVIEW_PENDING`.
