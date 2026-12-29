# MASTER-INDEPENDENT-AUDIT-1 — REPORT (Revision 2)

Audit worktree: `Game-MasterIndependentAudit-1`, branch
`terralab/master-independent-audit-1`, audit-only commit is reported in the final
message. Checked packages were read-only; Python replay ran only in disposable
copies extracted from exact commits.

## 1. Final verdict

**BLOCKED_REVIEW** — scope: frozen remediation `MASTER-REMEDIATION-1@7016de18`
and successor `CROSS-SYSTEM-COUPLING-NATIVE-2@7ad3a5fe`, with the 16 original
candidates and predecessor coupling `ca49a8b7` verified for lock/ancestry.

- `BUILD=NOT_RUN`, `CPP_TEST=NOT_RUN`, `UE=NOT_RUN`, `RUNTIME=NOT_RUN`,
  `GPU=NOT_MEASURED`, `PRODUCTION_ACCEPTANCE=false`.
- No merge, push, production activation, default-OFF lift, or source fix was done.
- The lock is complete; this is not `BLOCKED_INPUT`. All 19 package HEADs
  (16 original + coupling-1 + remediation + coupling-2) match lock and are clean.
- The remediation/successor packages are **not accepted as evidence of closure**:
  the aggregator is fail-open, several mutations survived, several "independent
  oracles" are tautologies, one cited file:line is wrong, and E17–E24 are duplicates
  of S17–S24 whose assertions miss 7 substantive defects.

## 2. Lock / provenance (verified)

- Required commits: remediation `7016de187604435bdc189cac953cd2180f09c3b6`,
  successor `7ad3a5fe5e89b9d212842d00f323a383c7770c35`, predecessor
  `ca49a8b7b7cafe372bc7dc6d412b109415dceff6`, native baseline
  `7abb51be6d543091abc9835c6a63f0f2b225ccae`, Crafting RD1 `84bee5b0`,
  EM RD1 `3e2d2f22`. All present as commit objects and ancestors as expected.
- 16/16 original candidates: HEAD matches `CROSS-SYSTEM-COUPLING-NATIVE-2/INPUT_LOCK.json`,
  worktree clean, manifest verified under its declared raw/LF-canonical/git-blob
  policy (`raw/lock/lock_manifest_verification.json`).
- Remediation manifest: 44 files, LF-only, self-excluded, no fallback, verify OK.
- Successor manifest: 70 files, LF-only, self-excluded, no fallback, verify OK.
- No production/config/assets changes in remediation/successor commit ranges
  (`git diff --name-only` = only `Game/docs/...` additions). Coupling C++ adapters
  live inside the successor docs package and have no production callsites.
- Both packages' manifests hash wall-clock timing fields; see F-AUD-09.

## 3. Findings

| ID | Sev | Status | Summary |
|---|---|---|---|
| F-AUD-01 | CRITICAL | PROVEN | Remediation OVERALL PASS / exit 0 is fail-open: surviving mutations + PD FAIL rows ignored |
| F-AUD-02 | CRITICAL | PROVEN | R01 changed original E3/E06 parameters/model (Gf 120 vs Gc 300000; ft 3 vs 30 MPa; mesh changed); circular ledger; mutations ignored |
| F-AUD-03 | CRITICAL | PROVEN | R02 PD is a 1D toy with raw rows verdict=FAIL; HIGH05/06/07 tautologies with no raw evidence; native HIGH04 OPEN |
| F-AUD-04 | HIGH | PROVEN | R03 FAIL truthfully retained but hardcoded; "Shepard correction" is a no-op (confounded with boundary particles); literal True checks |
| F-AUD-05 | MEDIUM | PROVEN | R04 cited `MaterialProfile.cpp:290` does not exist; 334000 is `MaterialProfile.h:290` MakeIceProfile, not water fallback; owner decision still open |
| F-AUD-06 | HIGH | PROVEN | R05 synthetic cloud monopole already <1% (0.923%), quadrupole_off mutation survived and ignored; original S06 remains FAIL |
| F-AUD-07 | HIGH | OPEN | R06 no C++ remediation port; six native candidates unchanged, BUILD/CPP_TEST/UE/RUNTIME NOT_RUN |
| F-AUD-08 | HIGH | PROVEN | E17–E24 are duplicates of S17–S24 toy checks; 7 substantive audit-only mutations SURVIVED |
| F-AUD-09 | MEDIUM | PROCESS | Strict manifests verified, but hashed timing fields make replay non-byte-identical and post-replay verify fails |

Full structured records: `FINDINGS.json`. Native port inventory: `NATIVE_REMEDIATION_GAP.json`.
Per-package/blocker statuses: `ACCEPTANCE_MATRIX.json`.

## 4. Key independent evidence

### R01 — crack band
- Original `STRUCTURAL-REFERENCE-RD-1/results/raw/E3_fracture_gc.json`:
  Gc=300000 J/m2, E=30 GPa, sigma0=30 MPa, A_nominal=0.15 m2,
  dx=[0.04,0.025,0.02], through_crack=false, G_f/Gc=0.683/0.767/0.812, FAIL.
- Remediation `SPEC.json`: Gf=120 J/m2, ft=3 MPa, h=[0.03,0.015,0.0075] —
  parameter and model substitution. Candidate exponential integral gives
  120 J/m2 analytically (within 1e-8 relative numerical error), but the work
  ledger is circular: `W_ext_Jm2 := Gf_reported`, elastic/kinetic/plastic=0,
  residual=`W_ext - reported` is identically 0. Partial ligament is `A_nom*0.5`.
- Mutations `overdrive_in_Gf`, `fixed_epsf_mesh` both record `killed=false`:
  candidate calls module-global `mut()` and ignores its `mutation` parameter.

### R02 — HIGH04..07
- `raw/after/sms_pd_high04_07.json`: all 3 rows have own `verdict: FAIL`
  (residuals -1.47e-4, -3.47e-5, -8.45e-6 J > 1e-6 own threshold) yet section
  passes using a different 1e-3*KE_start threshold and ignoring row verdict.
- Fixture is a 1D linear bond chain with invented constants; angular momentum is
  `-0.4*p_x` for purely 1D motion. HIGH05 compares `F(b-a)` to itself; HIGH06
  compares `-E*alpha*dT` to the identical formula; HIGH07 compares algebraically
  identical dispersion expressions. No HIGH05/06/07 keys exist in raw outputs.
- Native SMS HIGH04 is `NOT_REACHED` (broken=0) and the full RD-2 dynamic
  velocity-ledger kernel is not ported; native HIGH05 preserves FAIL ~14.7%.

### R03 — water
- RD3 raw confirms S1 V0=0.1364, V2(XSPH)=0.0884 m/s (>0.01), mixed V1=611.608,
  V2=191.1853 m/s2 (>0.981), C8 `NOT_RUN`. These are copied as literals in the
  remediation harness, not reproduced by running the solver.
- Independent kernel check: with boundary particles, Shepard and non-Shepard
  surface densities are 917.4311926605506 with identical deficiency
  0.08256880733944945 (the Shepard expression equals `m*sum(ws)` since
  `m=rho0/full`). Baseline omitted boundary particles (deficiency 0.4364), so the
  claimed "Shepard correction" changes two variables and is a no-op.
- Split/merge unresolved KE = 0.5*mu*v_rel^2 = 0.5*2.1*16 = 16.8 J confirmed
  independently and kept separate from heat. No hidden clamp/damping is asserted
  by a literal `True`, not by a test.

### R04 — matter/EM/thermal
- Verified on locked RD3 tree: materials.csv line 3400 Water has 273, 373,
  350016; TerraWaterCatalog.h:11-14 matches; MakeWaterProfile uses catalog.
  `MaterialProfile.cpp` has 289 lines — line 290 does not exist and the file
  contains no 334000. `MaterialProfile.h:290` is `MakeIceProfile` (Ice latent
  334000), with 273.15/373.15 at lines 285/286. This is an Ice/Water profile
  discontinuity, not a "fallback" at the claimed path.
- Production scan: 273.15 (16), 373.15 (8), 334000 (5), 350016 (22) occurrences
  across Game/Source; tests assume 273.15/373.15 and 1050048 J freeze latent.
  No versioned save migration found/audited. Owner options A/B/C are correctly
  left unratified; the auditor does not ratify them.
- Independent: A+2B limiting reagent extent 0.75 mol/B limiting correct; MNA
  Vmid=8 V correct but oracle is the same formula vs literal 8; Joule dedup logic
  plausible but `joule_twice` mutation is hardcoded `killed=True` and never run.

### R05 — spacetime
- S06 original raw: monopole p95=0.023878882798235405 > 0.01, tree slope
  1.5327848459498543 > 1.5, pass=false. Threshold/slope unchanged in remediation.
- Independent direct sum on remediation synthetic cloud: monopole p95
  0.0092274 (index 44) already below 1%; quadrupole p95 0.0016553. Using proper
  95th rank (index 45) gives 0.00934 / 0.00185. The synthetic does not exercise
  the original failure mode. `quadrupole_off` mutation records killed=false and
  is ignored by `pass=all(checks.values())`; three checks are literal True.
- Audit adversarial fixtures (not original S06): cube corners m/q both 0.925%;
  line-x m=1.626%, q=0.033%; two clusters 0.006%/0.000%. Quadrupole held on
  these quick fixtures; original workload/adversarial rerun remains open.
  Python timing is not GPU performance.

### R06 — native
- Six native candidates unchanged/clean; no production callsite. Static:
  0 unordered-container tokens; `bStaminaResourcePresent=false` at
  CharacterPhysicsTransition.cpp:200 (plus header default false and two test
  asserts), no stamina gate; Reaper appears only in a comment at
  CharacterPhysicsAI.h:36. Absence of unordered containers does not prove
  determinism. No compile/UHT/ABI/parity/build/runtime proof.

### R07 / successor
- E17–E24 are one-to-one wrappers around `remediation_lib:run_new_scenarios`
  S17–S24, one boolean check each, and all eight raw E17–E24 files contain the
  same unrelated 4-key `outputs` dict.
- Replay from exact commits: E01–E16 PASS (24/24 scenarios), 16/16 old mutations
  killed, all deterministic fields identical to committed raw.
- Audit-only mutations (scripts/audit_mutations_e17_e24.py):
  E17 partial write on rejection KILLED (only when a real write path is modeled;
  original E17 has no write path); E18 duplicate side effect SURVIVED;
  E19 dual ownership SURVIVED; E20 save drops pending transaction SURVIVED;
  E21 energy applied twice to state SURVIVED; E22 clock/portal external work
  mismatch SURVIVED; E23 topology split loses momentum/L SURVIVED; E24 budget
  identity corruption/duplication with same counts SURVIVED. Negative controls
  (stale accepted, mass leak, epoch corruption, ledger duplicate heat, portal
  double accept, mass loss, backlog drop, deferred duplicate) were KILLED.
  Original tests were not modified.

## 5. Reproduction and raw artifacts

See `REPRODUCTION.md`. Raw outputs are under `raw/`:
- `raw/lock/lock_manifest_verification.json`
- `raw/replay/replay_compare.json`
- `raw/independent_checks.json`
- `raw/e17_e24_mutations.json`

Manifest of this audit package: `manifest.json` (strict raw SHA256 + git blob
SHA1 + LF-only, self-excluded). `QWEN_FINAL_AUDIT_BRIEF.md` is the compact
remaining-budget entry point; `CODEX_HANDOFF.md` lists build/runtime gates and
what can still be done without compilation. This audit does not authorize merge,
production activation, or lifting default-OFF.
