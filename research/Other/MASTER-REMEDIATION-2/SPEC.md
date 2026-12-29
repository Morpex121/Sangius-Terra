# SPEC — MASTER-REMEDIATION-2 (frozen before fixes)

Machine-readable criteria: `SPEC.json`. Mandatory gate registry:
`src/python/registry.py`.

## Rules

- Address `F-AUD-01..09` only; no new mechanics, no production/config/assets/merge/push,
  no UE/UBT/UHT/editor/compile/GPU/cook/runtime activation. CPU Python allowed.
- Historical packages/raw/manifests are read-only and never rewritten.
- Aggregator is fail-closed: PASS only when every mandatory check and mutation is
  executed and passes/kills with valid evidence. FAIL, ERROR, missing, malformed,
  NaN/Inf, timeout, survived/invalid mutant, duplicate ID, stale result, skipped or
  NOT_RUN mandatory gate all yield nonzero exit. `harness_execution_status` and
  physical verdict are reported separately. Literal `True`, fictional assertions,
  self-comparison, input substitution and catch-and-pass are forbidden; Gate A
  negative controls and AST lint enforce this for the new harness.
- Gate B: original E3/E06 parameters and geometry (Gc=300000 J/m2, E=30 GPa,
  sigma0=30 MPa, A_nominal=0.15 m2, W=0.6, H=0.3, notch x=0.3 from y=0.3 to 0.15,
  lattice dx=[0.04,0.025,0.02], FEM h=[0.05,0.03,0.02]); Gf=120 coupon is
  supplemental unit test only. Through-crack required, Gf uses fixed A_nominal,
  actual ligament/overdrive separate, W_ext integrated from force/displacement,
  energies computed independently. Solver limit or no through-crack stays FAIL.
  HIGH04 real 2D dynamic PD free-free W_ext=0 with dt/dt2/dt4, p/L, energy closure,
  independent bond count; HIGH05 affine patch with analytic displacement/stress and
  boundary error (original FAIL preserved); HIGH06 independent 1D heat + 2D
  thermoelastic FEM vs analytic; HIGH07 independent lattice crossing enumeration.
- Gate C: exact locked Water RD2/RD3 Python fixtures replay (no hardcoded values);
  S1 0.1364/0.0884 m/s vs 0.01 and mixed 611.6/191.2 vs 0.981 retained FAIL; Shepard
  effect separated from boundary particles and checked independently; hydrostatic
  rest, free surface, tilted gravity, projection loss, mixed resolution, split/merge
  ledger; C8 NOT_RUN/BLOCKED if original rigid-coupling fixture is unavailable;
  no hidden clamp/XSPH viscosity; SPH production stepping stays OFF.
- Gate D: verify real CSV/catalog/profile lines, correct root-cause path
  (`MaterialProfile.h:290 MakeIceProfile`, not `MaterialProfile.cpp:290`), keep
  WATER_PROFILE_OPEN owner decision, prepared A/B/C migration impact and tests;
  independent enthalpy/stoichiometry/Joule-once/RC/MNA/magnetic-zero-work oracles;
  unit/double-Joule/wrong-stoichiometry mutations must fail.
- Gate E: reproduce original S06 from locked RD1 runner (2.3879% p95, slope 1.5328)
  and retain FAIL; quadrupole tested on original + adversarial clouds with direct
  FP64 pairwise oracle, near/far split, degenerate geometry, force/torque symmetry;
  quadrupole_off must be killed by substantive criteria; work counts separate from
  timing; clock/portal policies tested separately as test-only, not ratified.
- Gate F: replace S17-S24 duplication with one canonical stateful E17-E24 model
  (store/owners/ledger/journal/scheduler, real write paths, snapshots, postconditions);
  at least one real write-path mutant per scenario plus seven audit survivors with
  unchanged meaning and positive/negative controls; E01-E16 and old 16 mutations
  replayed unchanged.
- Gate G: trace every confirmed Python fix to native successor worktrees from exact
  native HEADs; only owned candidate files; default-OFF; source-only static checks;
  no unverified algorithm promoted. BUILD/CPP_TEST/UE/RUNTIME NOT_RUN.
- Gate H: deterministic canonical evidence in `raw/deterministic`, timings separately
  in `raw/telemetry` (explicit provenance, excluded from manifest). Manifest raw
  SHA256 + git blob SHA1, LF-only, self-excluded, no fallback, no excluded numeric
  data. Replay twice from git archive; canonical bytes identical; manifest verifies
  after replay without checkout/reset; EOL/tamper/missing/extra controls fail.
- Frozen FAILs stay FAIL. Overall PARTIAL/BLOCKED if mandatory issues remain;
  PRODUCTION_ACCEPTANCE=false always; independent re-audit required.
