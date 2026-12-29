# CODEX-HANDOFF — AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1

Status: **`RESEARCH_PASS_SCOPED / REVIEW_PENDING`**. Offline CPU-only R&D; not production acceptance, not contract ratification, no UE/GPU run, no GPU FPS/VRAM claim, no production SPH/SMS claim.

## 1. Location and commits

- Package: `Game/docs/R&D/AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1/` in worktree `C:/Users/Hasee/Desktop/projekt/Game-AdaptivePrecision`, branch `terralab/am-adaptive-numerical-precision-rd-1`.
- Baseline: `b9582e2bd83840fd21ba852cd843882cf9cf3415` (SPF-AM-UNIFIED-MATTER-CORE-1 handoff; content `5ae0b88e`, SPEC freeze `4ded723f`, master `edf378e7`).
- Frozen SPEC commit: `9fcdf7ca79c18d6fd2c2a53ea40949c949285d05` (pre-implementation; only SPEC files). Content/manifest/handoff SHAs are in `HANDOFF-COMMIT.txt` and `manifest.json`.
- Only package files changed; no production/Config/Content edits. Foreign worktrees (Codex CentralIntegration, AM-SPH candidate, SPH-ADAPTIVE `1d30178d`/content `1c703a00`, locked Game-SPH-HYDRODYNAMIC-CORRECTION-RD-2, SMS `0313e4eb`/content `d2152ab1`, SPF `f57118e`, SAR `20b3162`, ARS, WGS, WMS) read-only.

## 2. Reproduce offline

```powershell
Set-Location Game/docs/R&D/AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1
python tools\run_all.py                 # exit 0 iff all computed criteria pass; writes evidence/*.json, BENCHMARKS.csv, PRECISION-VERDICTS.json
python -m unittest discover -s tests -v # exit 0
python tools\gen_manifest.py --verify   # after manifest commit, exit 0
```
Requirements: Python 3.14.7, numpy/psutil installed (used by read-only SPH-ADAPTIVE awlib import and RSS), clang++ (`C:\Program Files\LLVM\bin\clang++.exe`) for `tools/cpp_prec.cpp` (`-std=c++17 -O2 -Wall -Wextra -Werror`). No GPU, no UE. Runtime ~1–2 min (E1 weak heat up to 1e6 steps takes ~25 s). See `REPRODUCE.md`.

## 3. Read first

1. `REPORT.md` (RU summary, findings, recommendations, owner decisions).
2. `SPEC.md` / `SPEC.json` (frozen budgets, reps, criteria, change log).
3. `PRECISION-MATRIX.csv` (36 fields/paths src types + recommendations) and `ERROR-BUDGET.md` (measured margins).
4. `CONTRACT-CANDIDATE.md` (hysteresis/residual/single owner/transactions/metadata/microstate loss; existing vs proposed vs BLOCKED).
5. `evidence/summary.json`, `evidence/e1..e9-*.json`, `evidence/cpp-native.json`, `evidence/mutations.json`, `BENCHMARKS.csv`.
6. `OPEN-BLOCKERS.json`, `manifest.json`, `HANDOFF-COMMIT.txt`.

## 4. Key engineering takeaways

- Storing absolute thermal T/H in FP32 fails the 1e-3 K weak-heat budget (same-sign 0.037 K/step: FP32 error 140 K at 1e6, fails at N=100; FP64 err 2.19e-7). FP32+FP64RES or FP64 passes; FP16/BF16/KEEP as general formats fail. FP32 is acceptable for contact intermediate arithmetic (2.24e-4 K precision vs FP64) and diffusion field (7.23e-6 rel L2), not for energy/mass ledgers.
- Mass ledger: FP32 loses 0.008 kg grains on 800000 kg (4.096 kg total error); FP64/INT64 fixed 1e-3 kg pass; `FVolume/FLedgerEntry` doubles must stay double; `FLedgerEntry.EnergyJ/DeltaEnergyJ` float and `MagicInjectionJBySource` float map are risk accumulators → KEEP_FP64.
- Rune field deltas are exact integers (QUANTIZED_CANDIDATE INT32 1e-3 K exact; FP32 absolute T err 2e-5 K violates exact field budget though R2 T stays within 1e-4 K); resonance cost FP32 plain fails 1e-6 (8.47e-6), FP32+FP64RES passes (9.96e-9); material thermal state stays FP64.
- Coordinates: FP32 world separation error 0.00234 cm at 512/2000 m passes 0.01 cm budget; fails at 100000 m (0.1 cm); local frame (FP32 local + FP64 origin) 4.7e-9 cm; INT32 fixed overflows at 1e7 cm * 1000; INT64 ok.
- Adaptive hysteresis: max err 4.01e-4 K ≤budget, 3 transitions vs 5 no-hysteresis; transactions commit/replay/conflict/stale/abort/reload pass; 50 refine/coarsen: FP64 exact, MIXED H/mass exact and COM 4.0e-10 m, FP32 H err 0.0506 J fail; MIXED metadata 2176 B/cycle vs FP64 1024 B, serialized 122 vs 105 B, slower p50 (Python) — MIXED not a proven speed win here. Microstate loss declared; no hidden copy.
- SPH/SMS known FAILs preserved: all precision variants of SPH B2/B4 remain FAIL; SMS stays REVIEW_PENDING / Gate B FAIL; E8 only synthetic elastic/damage sensitivity. Precision cannot fix model/CFL/REST or fracture objectivity.
- 9/9 real-path mutations detected, 3 deterministic repeats. C++17 native CPU compiles clean; real sizeofs 168/84/20/48/56 B; benchmarks on CPU only. GPU NOT_RUN; emulation != hardware acceleration.

## 5. Integration rules / next steps

- Do NOT merge, ratify or enable production changes from this package. Independent review of exact final SHA is mandatory (`REVIEW_PENDING`).
- Keep `mc.state.v1` candidate; adopt precision descriptor only after owner ratification; default remains FP64.
- Do not change production/SPH/SMS/WMS/WGS/ARS/SAR in this package scope; never rewrite WMS tree IDs; no actuator (SAR observe-only).
- Rollback: remove `Game/docs/R&D/AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1/` to return to baseline `b9582e2b`.
