# REPRODUCE — RD-2 offline CPU reproduction

Worktree: `C:/Users/Hasee/Desktop/projekt/Game-SPH-HYDRODYNAMIC-CORRECTION-RD-2`
Package: `Game/docs/SPH-HYDRODYNAMIC-CORRECTION-RD-2/`
Base RD-1 final: `1d30178d4d621edb0cf54ff137e4eed317d905ba`
Environment: Python 3.14.7, NumPy 2.5.2, SciPy 1.18.1; no UE/UBT/editor/RHI/GPU/
Monolith/lease/network. Run from worktree root with `PYTHONIOENCODING=utf-8`.

## Exact sequence
```powershell
$env:PYTHONIOENCODING='utf-8'
# 0. reproduce RD-1 baseline FAILs + 18 tests/9 mutations (old evidence untouched; isolated copy)
python -B Game/docs/SPH-HYDRODYNAMIC-CORRECTION-RD-2/tools/repro_rd1.py
# 1. diagnostics matrix
python -B Game/docs/SPH-HYDRODYNAMIC-CORRECTION-RD-2/tools/run_diag2.py
# 2. experiments (can split sections; output merges into evidence/exp2.json)
python -B Game/docs/SPH-HYDRODYNAMIC-CORRECTION-RD-2/tools/run_exp2.py --sections H,D
python -B Game/docs/SPH-HYDRODYNAMIC-CORRECTION-RD-2/tools/run_exp2.py --sections W,O,C,L,E
# 3. benchmarks and tests/mutations
python -B Game/docs/SPH-HYDRODYNAMIC-CORRECTION-RD-2/tools/run_bench2.py
python -B Game/docs/SPH-HYDRODYNAMIC-CORRECTION-RD-2/tools/run_tests2.py
# 4. manifest (before commit1; pass candidate commit when available)
python -B Game/docs/SPH-HYDRODYNAMIC-CORRECTION-RD-2/tools/make_manifest2.py
```

Observed wall time on this machine: repro ~5 s (RD-1 run_rd ~14 s within copied run),
diag ~7 s, H+D ~54 s, W+O+C+L+E ~54 s (W ~4 s, L ~13 s, E ~few s), bench ~8 s,
tests ~6 s. dx=0.5cm dam-break is NOT_RUN (~85–90 s/run estimate).
Expected exit codes: all 0.

## Expected headline values (deterministic; full JSON in evidence/)
- Baseline: RD-1 tests 18/18, mutations 9/9; B2 vmax 11.4513288987 cm/s,
  bottom p err 0.8755131752; B4 front 0.0290869254 vs 0.1188545329 m (0.7552728984).
- Diagnostics: cubic integral 1, lattice bias -0.00275% vs Poly6 +0.9775%;
  first-moment 3.47% PARTIAL; mixed-h refused; candidate negative P count 0;
  neighbor pair lists equal, density diff 0, wall ledger closure 1.4e-16 N·s.
- H: N12 PASS relL1 0.04815, slope 0.01930, vmax 0.2367 cm/s; N16 PASS 0.03441;
  N8 FAIL 0.08088; old uniform fixture candidate vmax 57.90 cm/s (needs relaxation).
- D: L1 dx4/2/1 = 0.81105/0.22266/0.16627 (monotone, finest >0.10 FAIL criterion);
  material front err 0.0962/0.0738/0.0564 (PASS); holdout L1 0.23692 (>0.15);
  dt sweep L1 0.22266 (saturated ≤0.5%). Gate D PARTIAL.
- W: L1 vs SWE 1.006, wall depth 0.00667 vs 0.0597 m, reflection false,
  wall_safety 6004 → PARTIAL/FAIL. O: obstacle PASS, thin wall swept 0 tunnels;
  L long: mass 0/leak false/wall_safety 18744 → PARTIAL. C contact/Archimedes closure 0.
- E: FP32 pressure diff 9.53e-5, dam L1 diff 3.96e-8, front diff 1.4e-6 → PASS;
  ADAPT mass/H/Px ~1e-16, lost yz -0.071043 recorded, reconstructed yz = 0,
  REST moving refused → PASS_SCOPED.
- Tests/mutations: 18/18, 9/9 (3 repeats).

Production source/config/content diff must be empty:
```powershell
git -C C:/Users/Hasee/Desktop/projekt/Game-SPH-HYDRODYNAMIC-CORRECTION-RD-2 diff --stat 1d30178d..HEAD -- Game/Source Game/Content Game/Config
```
Only `Game/docs/SPH-HYDRODYNAMIC-CORRECTION-RD-2/` added. No merge/push.
Old RD-1 package/evidence remains untouched.
