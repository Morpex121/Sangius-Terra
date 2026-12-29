# QWEN FINAL AUDIT BRIEF — MASTER-INDEPENDENT-AUDIT-1

Compact entry point for the rest of the weekly Qwen budget. Do NOT trust this
audit blindly: re-read the cited source lines and rerun the read-only commands.

## Exact SHAs

- Remediation: `7016de187604435bdc189cac953cd2180f09c3b6` (`terralab/master-remediation-1`)
- Successor: `7ad3a5fe5e89b9d212842d00f323a383c7770c35` (`terralab/cross-system-coupling-native-2`)
- Predecessor coupling: `ca49a8b7b7cafe372bc7dc6d412b109415dceff6`
- Native baseline: `7abb51be6d543091abc9835c6a63f0f2b225ccae`
- Crafting RD1: `84bee5b0e666a9d4793b08fbceccc934ec4dc1cc`
- EM RD1: `3e2d2f22dbdbec86256a8d70f9005b134cebf7ca`
- Original E3 raw base: `61db3d35afb327d8b1f58fd684670a540488e424`
- Native SMS: `6f23e8ea053966f849fe56a5455922e5de360998`
- Water RD3: `b51c5ea7ffdfee5ab50e67fe00222ff0438707aa`
- Matter native: `e781300f8fdd00273754effaecbd5ed22f3efcef`
- Spacetime RD1: `70bbb4dee3bbc1c141781c2b3cb42a19bcac05f3`

## Verdict

`BLOCKED_REVIEW` (scope: remediation + successor CPU packages; original 16
candidates lock/manifest verified only). `BUILD/CPP_TEST/UE/RUNTIME NOT_RUN`,
`GPU_NOT_MEASURED`, `PRODUCTION_ACCEPTANCE=false`, no merge/activation/default-OFF
lift.

## Delta-index: most risky checks to re-verify (ranked)

1. **Fail-open aggregator (F-AUD-01)** — `remediation_lib.py:145-153,236-295,495-496,568-586`;
   `scripts/run_remediation.py:51-59`; `SPEC.json.fail_criteria`.
   Raw: `raw/mutations/sms_crack_band.json` (killed=false x2),
   `raw/mutations/spacetime_s06.json` (killed=false),
   `raw/after/sms_pd_high04_07.json` (3 rows verdict=FAIL),
   `raw/run_summary.json` (status=PASS). Replay: `raw/replay/replay_compare.json`.
2. **Crack-band parameter/model substitution (F-AUD-02)** — original
   `STRUCTURAL-REFERENCE-RD-1/results/raw/E3_fracture_gc.json` (Gc=300000,
   sigma0=30e6, dx 0.04/0.025/0.02, through_crack=false) vs
   `remediation/SPEC.json` (Gf=120, ft=3e6, h 0.03/0.015/0.0075). Ledger circular
   (`W_ext := reported`; elastic/kinetic/plastic=0). Evidence:
   `raw/independent_checks.json#R01_crack_band`.
3. **Mutation argument ignored in crack_band_candidate** —
   `remediation_lib.py:18-19,71-110` vs `crack_band_candidate(0.015, mutation=...)`
   returns identical dict to normal (independent_checks).
4. **PD rows FAIL inside PASS section (F-AUD-03)** — `remediation_lib.py:236-295`;
   own verdict threshold `abs(residual)<1e-6`; raw residuals -1.47e-4/-3.47e-5/-8.45e-6.
5. **HIGH05/06/07 tautologies + missing raw evidence (F-AUD-03)** —
   `remediation_lib.py:262-294`; `raw/after/sms_pd_high04_07.json` has no high05/06/07.
6. **Water Shepard no-op/confounded kernel (F-AUD-04)** — `remediation_lib.py:310-339`;
   independent variants show boundary+shepard == boundary-only (surface 917.4311926605506,
   deficiency 0.08256880733944945); baseline omitted boundary (0.4364). Literal True at
   lines 363,375,381.
7. **Water baseline truthfulness (positive but verify)** — RD3 raw
   `C_stability.C1`, `E_mixed_resolution.M1`, `C8_floating_body.status=NOT_RUN`;
   S1 0.1364/0.0884>0.01; mixed 611.608/191.1853>0.981 retained FAIL.
8. **MaterialProfile path misattribution (F-AUD-05)** — claimed
   `MaterialProfile.cpp:290` but `.cpp` has 289 lines and no 334000; actual
   `MaterialProfile.h:290` MakeIceProfile; MakeWaterProfile `h:174-188` uses
   TerraWaterCatalog 273/373/350016. CSV `materials.csv:3400` and `TerraWaterCatalog.h:11-14`
   confirmed. Owner decision A/B/C not ratified.
9. **Matter/EM hardcoded mutations** — `remediation_lib.py:495-496`
   `{"killed": ... if False else True}`; MNA compares formula to literal 8.
10. **Spacetime synthetic already below threshold (F-AUD-06)** —
    `remediation_lib.py:511-586`; independent direct sum monopole p95=0.00922739 (<0.01)
    on remediation cloud; quadrupole 0.00165525; p95 index 44 not 45;
    quadrupole_off killed=false ignored; literal True lines 574-577. Original S06 raw
    `S06.json`: 0.02387888, slope 1.53278, pass=false.
11. **E17–E24 duplication (F-AUD-08)** — `successor.py:27-38`;
    `raw/E17.json..E24.json` one check each, identical `outputs` payload,
    `legacy_key=S17..S24`; `remediation_lib.py:660-746`.
12. **7 audit mutations SURVIVED (F-AUD-08)** — `scripts/audit_mutations_e17_e24.py`;
    `raw/e17_e24_mutations.json`: E18 duplicate_side_effect, E19 dual_ownership,
    E20 save_drops_pending, E21 energy_side_effect_twice, E22 clock_portal_mismatch,
    E23 momentum_L_lost, E24 identity_corruption_same_counts → SURVIVED.
    E17 partial write KILLED (only with modeled write path). Negative controls KILLED.
13. **Native transfer gap (F-AUD-07)** — `NATIVE_REMEDIATION_GAP.json`;
    six native candidates HEAD/clean verified, no C++ remediation port;
    `CharacterPhysicsTransition.cpp:200` bStaminaResourcePresent=false;
    `CharacterPhysicsAI.h:36` Reaper comment only; 0 unordered tokens;
    BUILD/CPP_TEST NOT_RUN.
14. **Default OFF / production callsites** — `raw/independent_checks.json#R06_native_static`:
    no CrossSystemCoupling references in Game/Source; own `FEnergyLedger` in
    `Runes/RunePhysicsTypes.h:496` is unrelated. Keep default OFF.
15. **Manifest timing fields (F-AUD-09)** — `raw/replay/replay_compare.json`:
    remediation 22 identical + 3 timing-only; successor 25 identical + 1 timing-only;
    verify_manifest after replay exits 1. Deterministic numeric fields match.
16. **Original manifests/lock** — `raw/lock/lock_manifest_verification.json`:
    16/16 candidates clean + locked; 16/16 manifests OK; 44/70 package files OK;
    no symlinks/traversal; only `Game/docs` changed in remediation/successor ranges.
17. **Original retained FAILs** — E3 (through_crack=false; Gf/Gc 0.683/0.767/0.812);
    S1 mixed/C8; S06; HIGH04 native OPEN; WATER_PROFILE_OPEN; topology NOT_READY;
    clock/portal OWNER_DECISION; EM deferred; WMS/ARS/GPU OPEN.
18. **Disputed oracles to inspect** — crack-band work ledger, HIGH04 angular
    momentum, HIGH05 affine map, HIGH06 thermal stress, HIGH07 lattice dispersion,
    water kernel Shepard/boundary, spacetime synthetic monopole/quadrupole and p95
    percentile, MNA formula-vs-literal.

## Already reproduced (do not spend budget re-running blindly)

- Exact-commit `git archive` replay of remediation: exit 0, PASS; deterministic
  raw fields equal, timing-only diffs.
- Exact-commit replay of successor: E01–E24 PASS, 16/16 old mutations killed;
  deterministic raw equal, one timing-only diff.
- 19 locked nodes/heads/ancestry/clean + manifests.
- Independent P0 computations and E17–E24 audit mutations above.

## How to independently re-check cheaply

```powershell
python -B scripts/verify_lock.py
python -B scripts/replay_compare.py
python -B scripts/independent_checks.py
python -B scripts/audit_mutations_e17_e24.py
python -B scripts/verify_manifest.py
```

Key raw pointers: `raw/independent_checks.json`,
`raw/e17_e24_mutations.json`, `raw/replay/replay_compare.json`,
`raw/lock/lock_manifest_verification.json`, `FINDINGS.json`,
`ACCEPTANCE_MATRIX.json`, `NATIVE_REMEDIATION_GAP.json`.
