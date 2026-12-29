# REPRODUCE — AM-ARITHMETIC-THROUGHPUT-RD-1

Offline CPU reproduction only. No UE/UBT/Editor/Monolith/GPU invocation. Expected environment:
Windows, clang++ 23.1.1 (LLVM at `C:\Program Files\LLVM\bin\clang++.exe`), Python 3.14+ with
numpy/mpmath (only mpmath/Decimal used by oracles; numpy used by pinned SPH known-fail mirror).

## One-command run (from package directory)

```powershell
Set-Location Game/docs/R&D/AM-ARITHMETIC-THROUGHPUT-RD-1
python tools\run_all.py
python -m unittest discover -s tests -v
```

`run_all.py` compiles into `tools/bin/` (ignored by git), runs:
- `arithmetic_bench.cpp` as `base`/`vec`/`fast` (`-O2 -fno-vectorize` / `-O3` / `-O3 -ffast-math`,
  `-march=native -mfma -mf16c -ffp-contract=off -fno-fast-math` for base/vec) -> `evidence/arith_*_raw.json`;
- `gravity_bench.cpp` as `base`/`vec` -> `evidence/gravity_*_raw.json`;
- `solver_bench.cpp` as `base` -> `evidence/solver_base_raw.json`;
- `mutations.cpp` guarded and `-DMUT_NO_SINK` DCE probe -> `evidence/mutations*_raw.json`;
- assembly excerpts `evidence/asm/*`;
- metadata/pins `evidence/hardware.json`, `evidence/pins.json`;
- pinned SPH known-fail check `tools/run_known_fails.py` (read-only import from
  `C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1/.../tools/awlib`) ->
  `evidence/known-fails.json`;
- `tools/analyze.py` -> CSV artifacts and `evidence/*-summary.json`.

Tests assert frozen SPEC hashes/commit, Python bigint/Decimal/mpmath oracles, mutation
detection (11/11), gravity separate verdicts/convergence, SPH known-fail preservation, structural
BLOCKED status, and no optimistic reinterpretation.

## Notes
- Timings are machine/run dependent; `run_all.py` overwrites raw JSON/CSVs. After a fresh run
  regenerate `manifest.json`: `python tools\make_manifest.py --content-sha <content commit>`.
- `tools/bin/` and `__pycache__/` are git-ignored; they are not part of manifest.
- C++ flags and commands are logged in `evidence/build_commands.txt`; hardware/compiler metadata
  in `evidence/hardware.json`; exact pin/blob IDs in `evidence/pins.json`.
- No GPU/UE/FPS claims: run_all never launches UE/UBT/Monolith; GPU is NOT_RUN.
- Independent review of the exact final commit is required (`REVIEW_PENDING`).
