# REPRODUCE — AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1

Worktree: `C:/Users/Hasee/Desktop/projekt/Game-AdaptivePrecision`, branch `terralab/am-adaptive-numerical-precision-rd-1`, baseline `b9582e2bd83840fd21ba852cd843882cf9cf3415` (SPF-AM-UNIFIED-MATTER-CORE-1 handoff; parent lineage content `5ae0b88e`, SPEC freeze `4ded723f`, master `edf378e7`). Package dir: `Game/docs/R&D/AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1`.

## Environment observed

- Windows PowerShell, Python 3.14.7; `numpy 2.5.2`, `psutil 7.2.2` present (numpy used by read-only SPH-ADAPTIVE `awlib.sph` import; psutil for RSS). clang++ at `C:\Program Files\LLVM\bin\clang++.exe` (C++17; compile flags `-std=c++17 -O2 -Wall -Wextra -Werror`).
- Read-only external sources:
  - SPF-AM-UNIFIED-MATTER-CORE-1 package inside this worktree (`Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1/`).
  - `C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1/Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1` @ `1d30178d4d621edb0cf54ff137e4eed317d905ba` (content `1c703a00`): imported `tools/awlib/sph.py` read-only for E7 B2/B4; evidence JSON hashes recorded in `evidence/e7-sph.json`.
  - `C:/Users/Hasee/Desktop/projekt/Game-SMS-RD1-RD2-REMEDIATION-1/Game/docs/SMS-RD1-RD2-REMEDIATION-1` @ `0313e4ebf0d18251c3908dcce2105a9e6d46e231` (content `d2152ab1`): read-only formula check `src/structural_rd/damage_fem.py` (`exact_epsc`) recorded in E8; NOT executed as SMS verification.
  - `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework` @ `f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8`: `spf.matter_separation` read-only in E5 (module sha256 recorded).
- No UE/UBT/Editor/RHI/GPU/Monolith runs; no production/Config/Content edits; no merge/push; Codex and SPH-RD-2 locked worktrees untouched.

## Commands / expected exit codes

From `Game/docs/R&D/AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1`:

```powershell
python tools\run_all.py
# runs exp_core.py, exp_adaptive.py, exp_sph_sms.py, mutations_prec.py, compiles/runs cpp_prec (3 repeats),
# runs unit tests, writes evidence/summary.json, PRECISION-VERDICTS.json, BENCHMARKS.csv.
# exit 0 iff all computed criteria pass. Runtime ~1-2 min (E1 up to 1e6 steps ~25 s).
python tools\exp_core.py         # exit 0 (may take ~35 s); writes evidence/e1,e2,e3,e4,e5,e9
python tools\exp_adaptive.py     # exit 0; writes evidence/e6-adaptive.json
python tools\exp_sph_sms.py      # exit 0; writes evidence/e7-sph.json, e8-sms.json
python tools\mutations_prec.py   # exit 0; writes evidence/mutations.json
python -m unittest discover -s tests -v   # exit 0
```

C++ build/run manually:
```powershell
& "C:\Program Files\LLVM\bin\clang++.exe" -std=c++17 -O2 -Wall -Wextra -Werror -o tools\cpp_prec.exe tools\cpp_prec.cpp
tools\cpp_prec.exe --json     # JSON sizeof/bench/conversion; 3 repeats in run_all for determinism
```

Manifest: after manifest commit, verify:
```powershell
python tools\gen_manifest.py --verify   # exit 0 expected; checks raw/LF SHA-256, git blob ids, no production diff
```

## Raw/hash semantics and determinism

- `raw_sha256`: SHA-256 of stored bytes (CRLF preserved). `lf_sha256`: SHA-256 after CRLF→LF for text; `binary=true` files raw only. `git_blob_sha1`: `sha1("blob "+len+"\0"+raw)`.
- Determinism: experiments are deterministic (fixed seeds not needed; no randomness used); E6 3 repeats numeric invariants identical; mutations 3 repeats identical; C++ deterministic fields hashed over 3 runs (timings vary and are reported p50/p95 separately).
- FP16/BF16/fixed are CPU software emulations (Python struct/bit ops; C++ software structs/rounding). Emulation is not hardware acceleration; GPU NOT_RUN; no FPS/VRAM extrapolation.

## Limitations

- Scope is offline CPU R&D; local PASS_SCOPED is not independent acceptance; REVIEW_PENDING until external review of exact SHA.
- SPH B2/B4 known FAILs preserved; preview/optimized result is not a model fix; production SPH stepping OFF.
- SMS remains REVIEW_PENDING/Gate B FAIL; E8 is synthetic sensitivity only.
- E4 contact FP64-vs-analytic error 0.0223 K is explicit-Euler model error; not hidden, not attributed to precision; precision comparison is same-dt vs FP64.
- Pressure/EOS/pV/chemistry/universal bond strength not modeled; WMS/WGS/ARS/SAR scopes unchanged; SAR observe-only (no actuator).
