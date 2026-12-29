# QWEN FINAL AUDIT BRIEF — MASTER-REMEDIATION-2

Do not trust this audit: re-read cited files and rerun the exact commands.

## SHAs / worktrees

- Remediation-2 worktree: `C:\Users\Hasee\Desktop\projekt\Game-MasterRemediation-2`
  branch `terralab/master-remediation-2`; Stage-1 replay/frozen evidence commit
  `08dc70b3ba2fac03c5717e6821f84a831416a8d3`; final handoff commit reported by agent / `git rev-parse`.
- Base successor: `7ad3a5fe5e89b9d212842d00f323a383c7770c35`; final audit input: `66c54f00d8e12eae023ea9c7719d8ec8fca9283d`.
- Native source-only successor: `C:\Users\Hasee\Desktop\projekt\Game-CrossSystemCouplingNative-3`
  branch `terralab/cross-system-coupling-native-3` @ `936af04d38f6b6d16365742e57046db44d6715df` (NOT compiled).
- Immutable inputs: remediation `7016de18...`, predecessor `ca49a8b7...`,
  native baseline `7abb51be...`, crafting `84bee5b0...`, EM `3e2d2f22...`.

## Delta-index: highest-risk claims to recheck

1. **Gate A fail-closed (F-AUD-01)**: `src/python/aggregator.py`,
   `src/python/gate_a.py`, `src/python/registry.py`. 14 checks, 11 negative
   controls; old false PASS reproduced in disposable copy of `7016de18`.
   Raw: `raw/deterministic/gate_A.json`.
2. **Gate B original E3/E06 (F-AUD-02)**: `gate_b_structural.py`;
   `gate_B.json` extra E3_lattice/E3_fem. Original Gc=300000, E=30e9,
   sigma0=30e6, A_nom=0.15, dx 0.04/0.025/0.02, FEM h 0.05/0.03/0.02;
   original FAIL retained (`through_crack=false`, ratios 0.683/0.767/0.812;
   FEM 0.546/0.387/0.334). Coupon 120 is supplement only.
3. **Gate B HIGH04-07 (F-AUD-03)**: `gate_B.json`. Real 2D PD: 66 breaks,
   dt list [6.25e-8,3.125e-8,1.5625e-8], residuals 3.03e-5→1.51e-5→7.52e-6;
   HIGH05 faithful port 14.68% FAIL preserved; HIGH06 FEM stress matches
   analytic within 1e-8; HIGH07 vertical 57.222/aniso; 7/7 mutations killed.
   Native HIGH04 ledger remains OPEN.
4. **Gate C Water (F-AUD-04)**: `gate_c_water.py`; `gate_C.json`. S1 V0/V2 =
   0.1364/0.0884 >0.01; mixed 611.608/191.1853 >0.981; C8 NOT_RUN/FAIL;
   M2 pressure/vmax criteria FAIL; projection criterion FAIL; tilted gravity
   FAIL; Shepard linear-field error raw 0.0176 → Shepard 0.0 with operator
   change 7.38 (no boundary); boundary effect 83.7% separate; split/merge
   16.8 J unresolved KE not heat.
5. **Gate D Matter/EM (F-AUD-05)**: `gate_d_matter.py`; `gate_D.json`.
   CSV line 3400 and TerraWaterCatalog 273/373/350016 verified via git blob;
   MaterialProfile.cpp 289 lines/no 334000; MakeIceProfile line 290 = 334000;
   MakeWaterProfile uses catalog; WATER_PROFILE_OPEN owner decision remains;
   Joule/stoich/RC/MNA/magnetic/units mutations killed.
6. **Gate E Spacetime (F-AUD-06)**: `gate_e_spacetime.py`; `gate_E.json`.
   Locked run_s06 p95=0.023878882798235405 exact, tree slope >1.5 FAIL
   retained; quadrupole COM-multipole original cloud p95=0.00994 (<1% CPU);
   line adversarial mono 5.22% vs quad 0.248%; cube octupole quad 4.69% FAIL;
   quadrupole_off killed on line mandatory set; timing slopes only telemetry.
7. **Gate F stateful E17-E24 (F-AUD-08)**: `gate_f_transactions.py`; `gate_F.json`.
   8 canonical scenarios + 15 mutations (7 audit survivors: duplicate_side_effect,
   dual_ownership, save_drops_pending, energy_side_effect_twice,
   clock_portal_mismatch, momentum_L_lost, identity_corruption_same_counts)
   all applied/killed; E01-E16 + old 16 mutations replay reproduced.
8. **Gate G native (F-AUD-07)**: `gate_g_native.py`; `NATIVE_REMEDIATION_GAP.json`.
   16 lock heads/clean + ancestry verified; bStamina=false/no Reaper;
   coupling-native-3 `936af04d38f6b6d16365742e57046db44d6715df` source-only committed; other native physical
   transfers OPEN; BUILD/CPP_TEST/UE/RUNTIME NOT_RUN; GPU NOT_MEASURED.
9. **Gate H reproducibility (F-AUD-09)**: `run_gate_h.py`; `gate_H.json`.
   Stage-1 commit `08dc70b3ba2fac03c5717e6821f84a831416a8d3` extracted twice, run_all twice, canonical
   raw/deterministic byte-identical; manifest verifies before/after without
   checkout; EOL/tamper/missing/extra controls blocked; telemetry excluded
   (`raw/telemetry/timings.json`); old manifests unchanged.
10. **Final aggregate**: `raw/deterministic/final_acceptance.json`:
    overall FAIL exit 1, harness_execution_status PASS, physical PARTIAL,
    criteria_status FAIL, 27 criteria failures; Gate A/F/H PASS; B/C/E FAIL
    retained; D OWNER_DECISION_REQUIRED; G NOT_RUN.

## Recheck commands (from package dir, Python -B)

```powershell
python -B scripts/verify_manifest.py
python -B scripts/run_all.py            # ~3 min; gates A-G, exit 1 due retained FAILs
python -B scripts/finalize.py           # aggregate A-H, exit 1
python -B scripts/run_gate_h.py --commit=08dc70b3ba2fac03c5717e6821f84a831416a8d3  # ~6 min replay twice (only needed to re-verify Gate H)
```

Raw pointers: `raw/deterministic/gate_A..H.json`,
`raw/deterministic/final_acceptance.json`, `NATIVE_REMEDIATION_GAP.json`,
`REMEDIATION_MATRIX.json`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`.

## Blockers / owner decisions

Original FAILs retained: E3/E06, HIGH05 affine, Water S1/mixed/C8/M2/projection/
tilted, S06 original + cube adversarial, HIGH04 native ledger, WATER_PROFILE_OPEN
(owner), clock/portal policy (owner), unratified contracts, WMS/ARS/GPU, EM
deferred, nonconvex topology, BUILD/CPP_TEST/UE/RUNTIME NOT_RUN, GPU NOT_MEASURED.
`PRODUCTION_ACCEPTANCE=false`; independent re-audit mandatory.
