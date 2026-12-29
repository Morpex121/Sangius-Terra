# REPRODUCE — CPU-only offline reproduction

Environment used: Windows, Python 3.14.7, NumPy 2.5.2, SciPy 1.18.1. No UE, UBT,
UnrealEditor, RHI, GPU, lease or network access is required or used. All commands are
run from the worktree root:

`C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1`

The package directory is `Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/`.
All scripts write only under `Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/evidence/`
(plus `BENCHMARKS.csv` and `PHASE-TRANSFER-MATRIX.csv` at the package root); they never
write production source/config/assets or foreign worktrees.

## Exact rerun sequence

```powershell
$env:PYTHONIOENCODING='utf-8'
python -B Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/tools/run_rd.py `
  --outdir Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/evidence
python -B Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/tools/run_tests.py
python -B Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/tools/run_bench.py
python -B Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/tools/make_traces.py
python -B Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/tools/make_inventory.py
python -B Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/tools/make_manifest.py
Copy-Item Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/evidence/PHASE-TRANSFER-MATRIX.csv `
  Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/PHASE-TRANSFER-MATRIX.csv -Force
```

Expected wall time on the observed machine: `run_rd` ~14 s (D7 cycle benchmark ~9 s),
`run_tests` ~2.2 s, `run_bench` ~14 s, `make_traces` ~1 s, inventory ~1–3 s.

## Expected results (deterministic, pinned in manifest)

- `run_rd.py` exit 0; `evidence/run-rd-summary.json`:
  - Gate B: B1, B3, B5, B6, B7, B8, B9, B10, B11 `PASS_SCOPED`;
    **B2 `FAIL`** (resting SPH bath, known-red class);
    **B4 `FAIL`** (SPH dam break, front 75.5% error).
  - Gate C: C1–C6 `PASS_SCOPED` (C5 labelled `NOT_SMS_FRACTURE`).
  - Gate D: D1–D8 `PASS_SCOPED`.
  - Gate E: E1–E6 `PASS_SCOPED`; E7 `BLOCKED` (SMS ice load contract).
  - Gate F: F1–F5 `PASS_SCOPED`; F6 `BLOCKED` (WGS water shape unratified);
    F7 `NOT_RUN` (WMS native persistence; mock only).
- `run_tests.py` exit 0: `tests 18 / 18`, `mutations detected 9 / 9`
  (`evidence/tests.json`, `evidence/g-mutations.json`); each test is run 3 repeats.
- `run_bench.py` writes `BENCHMARKS.csv` and `evidence/benchmarks-raw.json`
  (SPH N=64/216/512, SWE N=200/800/3200, reservoir 1/10/100, adaptive 64/216;
  wall p50/p95, peak RAM, serialized bytes, neighbors, errors).
- Raw traces: `evidence/raw/` (B2 bath trace, B3 finest profile, B4 final particles,
  D2 boundary flux, E5 Stefan profile).
- `make_inventory.py`: `evidence/audit-current-state.json` (read-only worktree/foreign
  status, source pins, handoff hashes); it never writes foreign trees.
- `make_manifest.py`: `manifest.json` with base SHA, source git blob hashes, output
  file SHA-256 + git blob hashes.

## Isolation checks

```powershell
git -C C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1 status --short
git -C C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1 diff --stat edf378e7..HEAD -- Game/Source Game/Content Game/Config
```

Expected: only `Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/` files added; `diff --stat`
production source/content/config empty. No branch merge/push is performed.

## Notes on interpretation

- This is an offline Python/NumPy prototype and a mirror of `WaterSphCore.*`; it is not
  the UE binary and does not replace `GameEditor` automation or RHI evidence.
- `evidence/spec-freeze.json` records the frozen SPEC hash and time before the first
  run; `SPEC-CHANGES.md` preserves every post-run amendment with old values.
- Local `PASS_SCOPED` values in `evidence/` are the verdicts; owner acceptance and
  independent review are separate (`REVIEW_PENDING`).
