# SMS-RD1-RD2-REMEDIATION-1 — FROZEN SPEC (pre-experiment)

Status: FROZEN_SPEC_V1, 2026-12-20, before remediation experiments.
Base: RD-2 manifest `cd4ef79000e6faf0c218873d0d374866a318cf06`; RD-1 manifest
`f9d4885e6f6010cd467822e34b68e040c920bd8d`. Scope: CPU-only offline prototype
remediation; UE/UBT/Editor/Monolith/GPU/RHI/lease **NOT_RUN**. Original RD-1/RD-2 files,
RD-3, central/Codex worktrees, production/configs/assets/canon are read-only and never edited.
Initial independent audit: `C:\Users\Hasee\AppData\Local\Temp\opencode\sms-audit\INDEPENDENT-REPORT-SMS-RD1-RD2.md`.
Environment: Python 3.14.7, NumPy 2.5.2, SciPy 1.18.1, Matplotlib 3.11.2, psutil 7.2.2; seed 20261219.

## 0. Rules

- PASS is computed from measurements against a predeclared criterion; measurements without a
  threshold are `MEASURED`/`INFO`, never PASS. Separate harness success from physics verdict.
- Preserve old FAIL and raw evidence; no retroactive PASS, no weakening thresholds, no deleting
  crack/history information for memory savings, no production promises.
- Any SPEC amendment is a separate commit with reason, old/new results; classification rules do not
  change retroactively. Expected research FAIL is allowed; harness error is not a physics FAIL.
- New package only: `Game/docs/SMS-RD1-RD2-REMEDIATION-1/`. Source map records origin per file.

## 1. Gate A — R01 provenance (remediation of HIGH-01)

- Canonical hashes: committed git blob raw `sha256_raw`/`bytes_raw`; for text also explicitly
  defined LF-normalized `sha256_lf`/`bytes_lf` (`CRLF -> LF`, lone `CR -> LF`); binary files
  (PNG / contains NUL, including UTF-16LE logs) are raw-only. Mixed-EOL `fem.py` is reported
  separately; a semantic fallback is **not** byte-identical PASS.
- New manifest binds to content commit SHA (`final_sha_content`) without self-reference; manifest
  is committed in a separate docs-only commit; manifest commit SHA is reported externally.
- Adversarial checks: clean LF checkout, clean CRLF checkout, one-byte corruption, missing file,
  wrong SHA. Oracle returns explicit statuses `PASS/MISMATCH/MISSING/WRONG_SHA/BINARY_RAW_ONLY`.
- Reproduce RD1/RD2 baseline in isolated copies; deterministic fields compared at rel 1e-9,
  timing fields separated and reported separately. Known baseline: RD1 69/69 vs RD2 75/75 worktree
  manifest hashes match their original worktrees, committed raw counts 22/69 and 27/75.

## 2. Gate B — fracture physics (R02/R03/R07)

### 2.1 PD (R02/R07)

- A_nominal is **0.15 m^2** for all primary 0.6x0.3 specimens (`(Ly - y_tip)*thickness`), not the
  actual top-to-tip gap. Actual lattice geometry and actual `A_nom_used` are reported separately.
- Predeclared first-through-crack criterion (topology): build intact-bond graph over particles
  (removed bonds absent). Through-crack is reached when the left boundary group and right boundary
  group are disconnected (BFS/Union-Find); checked only when new bonds break. Stop at first
  through-crack OR axial strain `(elong-L_eff)/L_eff >= 0.035` OR `time_max=2.5 ms`; if no
  through-crack -> status `NOT_REACHED`, never PASS.
- Metrics defined separately: `E_frac_total` (all broken-bond energy up to stop), `E_frac_cut`
  (broken bonds whose endpoints lie in different connected components of the intact graph = final
  separating cut; primary separation energy), `E_frac_secondary=E_frac_total-E_frac_cut`;
  `K,U,W_ext,W_ext_residual`; `G_f_cut=E_frac_cut/A_nominal`, `G_f_total=E_frac_total/A_nominal`.
  E_frac_total is not called energy of one single crack. Ledger residual always absolute and
  normalized on max(|W_ext|, E0_scale).
- Sweep: R dx .04/.025/.02 fixed delta/dx=3; H fixed physical delta=.10; T dt_factor
  .10/.05/.025; S 0.4x0.2; O rotated lattice 30 deg and mixed notch holdout; calibration on
  primary S_STRUCT once, holdout without retune. Goal remains research: spread <=10% and
  |mean-300|/300<=10% on primary R; FAIL allowed/preserved.
- Calibration s_c formula unchanged (`s_c^2=2*pi*G_c*A_cell/(V^2*sum c L^2)`), but independent
  lattice oracle must enumerate undirected bonds crossing a finite line segment (each bond once)
  at different shifts/orientations, separated from analytic formula; sensitivity to area error
  and double-count checked. No tautological `np.all(broken[broken])`; damage history monotonic
  checked on a time trajectory.

### 2.2 FEM damage (R03)

- From implemented `sigma=(1-D)E eps`, `D=clip((k-e0)/(ec-e0))` (e0=sigma0/E) the exact dissipation
  density at D=1 is `sigma0^2/(6E)*(r^2+r+1)` with `r=ec/e0`, target `G_c/h`. Hence exact
  `ec = e0 * (-1 + sqrt(12*R - 3))/2`, `R=2*l_ch/h`, `l_ch=E*G_c/sigma0^2`; requires R>=1.
  Intrinsic multiplier to old `2G_c/(sigma0 h)` is `(r^2+r+1)/(3r)`; for h=.05/.03/.02,
  r=1.190/1.983/2.975 -> 1.010/1.163/1.437.
- Implement exact energy-consistent ec (or linear stress softening) with valid parameter guard;
  independent one-element stress-strain integral test, unloading/reloading, irreversibility
  trajectory; then h=.05/.03/.02, diag "/" and "\", mixed holdout. Preserve historical
  461.0/496.2/524.2 kJ/m^2 as FAIL evidence; do not attribute residual solely to process zone
  without factor decomposition (intrinsic factor vs residual measured).

## 3. Gate C — boundaries/thermomechanics (R04/R05/R06)

- Ledger with W_ext=0: normalize on initial energy E0 and always output absolute residual;
  reproduce K0=7235.8588 J, drift=-0.03775 J, rel 5.22e-6, broken=0 for initial velocity; classify
  original velocity test `NOT_REACHED` (max_strain~0.0023 < s_break 0.02), not instability.
- Separate traction and initial-velocity protocols. Load sweep with no-hole controls: 300 MPa
  baseline (0 breaks reported) and 350 MPa counterexample (36 breaks); report localization first5
  at 200/300/350 MPa and margins; do not require zero damage at arbitrary load. Ghost dynamic
  stays BLOCKED.
- State-based linear PD: report affine patch u error 14.7% and sxx/(E eps)=.948 next to
  E_eff/E=.985; compute stress from own force/virial independently; fix surface correction or keep
  FAIL; verify patch, reactions, rigid motion, force balance.
- RD-1 C4e: compute stress from an independent FEM thermoelastic solve of the 1D thermal-shock
  profile with explicit BC (y,z constrained, x free, plane-strain-like), or downgrade to
  temperature-only PASS; never compare formula to itself. C4d volume-mean only. F2 50 cycles is
  map-conservation unless temporal solver is tested; implement temporal 0D cycle solver separately.
  Water AM/SPH bridge and PROPERTY_SOURCE_SPLIT remain BLOCKED.

## 4. Gate D — adaptation/hybrid (R07/R10/MED05)

- Separate computational coarsening, resident memory, serialized history, I/O. Reproduce hidden
  O(N) FineElement baseline (64 FineElement retained after coarsen; peak tracemalloc ~97.7 KB vs
  ~80.3 KB) with same methodology (steady/peak, time, recovery bytes). Explore compact aggregate +
  residual/history/sparse damage/deterministic reconstruction + external storage mock (not WMS).
  Never delete crack info; if exact history is O(N), acknowledge and measure. A priori bounds
  independent of reconstruction error, else call `observed_error`. Multiple seeds/patterns
  including heterogeneous damage. Include mass, COM, p, L, enthalpy, elastic/plastic/damage
  history, IDs/lineage/topology, no healing, reload, 50 cycles, auto-refine in every verdict.
  Scaling N (resident/peak/serialized bytes, I/O, time). No lossless-compression promise.
- Hybrid E1: verify uniform force/stress/reactions, boundary reflection after sufficient time,
  interface mass/energy no double count; E4 executable oracle; E2 crack crossing stays BLOCKED;
  RD-1 D4 includes plastic_abs in criterion.

## 5. Gate E — test discipline/mutations (R08/R09)

- All PASS computed from measurements; `MEASURED`/`INFO` for no-threshold. `run_all` validates
  mandatory results, schema, NaN, invalid status, builds summary from data; expected research FAIL
  stays FAIL, harness failure distinct (`HARNESS_ERROR`).
- Real code mutations in isolated copies, same production-of-research pipeline: A_nominal, s_c,
  FEM eps_c/D-law, SRI stabilization, D2 localization/loading, adaptive hidden state/memory,
  hardcoded verdict, missing invariant, double counting. Prove baseline and mutant both execute
  changed path and oracle catches defect; manual dict edits are not mutations. List uncovered gates.

## 6. Gate F — contracts/docs (R11/R12)

- SAR current accounting MEMORY/MB only; `step_ms`/time/work are unsupported proposal; observe-only,
  actuator NONE, SCHEMA_MATCH=false. ARS render-only/default OFF/NoCollision; existing
  `ars.static/mutable.snapshot.v1` separated from proposed `ars.structural.snapshot.v1`. WMS
  TT5 Copper scope, structural provider absent. SPF laws/admissibility; AM local solver/phase;
  PROPERTY_SOURCE_SPLIT open. WGS existing stable ID
  `wgs:<namespace>:<region_id>:<layer>:<kind>:<stable_key>`; structural recipe/bond IDs proposal.
  Record observed read-only heads ARS f7a0f533, WMS d46865db, WGS 4da50c0d with date. No new
  ratified contracts.
- Fix N=343 vs dof=686, near-incompressible reaction errors, C4d note 0.08 vs 49.3%, placeholder
  PD 725->?, mixed accuracy units; new logs UTF-8. Do not fabricate missing V1-V5 raw evidence;
  re-runs tagged NEW_REPRODUCTION with SHA/conditions. Keep strict FAIL SRI non-monotonicity.

## 7. Gate G — RD3 impact / closure / final

- Do not edit RD3. `RD3-IMPACT.md` maps affected/not affected/unknown + evidence + required repeat;
  handoff to RD3 executor without touching worktree; RD3 acceptance not granted by these fixes.
- `FINDINGS-CLOSURE.json` covers HIGH01-07, MED01-06, LOW01-03, R01-R12 with statuses
  FIXED_VERIFIED_LOCAL / ACKNOWLEDGED_SCOPE / OPEN / BLOCKED; old/new verdict; raw evidence.
- Deliver REPORT, SPEC, SOURCE-MAP, commands, environment, manifest, CODEX-HANDOFF,
  OPEN-BLOCKERS, raw JSON/CSV/logs. Final content SHA and manifest SHA, clean worktree.
  Independent read-only review requested; otherwise REVIEW_PENDING; never self INDEPENDENT_ACCEPTED.
  Overall status REMEDIATION_CANDIDATE_LOCAL or PARTIAL/BLOCKED by facts. Physical FAIL allowed.
