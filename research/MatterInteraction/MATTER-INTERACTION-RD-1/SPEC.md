# MATTER-INTERACTION-RD-1 · Gate B frozen specification

Status: **FROZEN** by the Gate B commit containing this file. Machine-readable authority:
`SPEC.json`. Subsequent changes to criteria require an explicit `change_log` entry in
`SPEC.json` and `CHANGELOG.md`; criteria are never fitted to results. Baseline is
`edf378e7f6949f5e3a51b5ea863ffaf34461367d` (Gate A commit is its child).

## 1. Model family and units

All offline models use SI: length m, volume m^3, mass kg, time s, temperature K, energy J,
power W, amount mol, pressure Pa, molar heat capacity J/(mol K), specific heat J/(kg K).
UE/catalog cm-based data is not silently mixed; conversion fixtures are explicit. Three model
families are compared, not conflated:

1. **Cellular model (CA)** — per-cell state, local neighbour updates, optional probabilistic
   gates / in-place sweep. Analogue: TPT; LINDA/Space Station 14 archive is an order-independent
   variant. Strength: local detail; weakness: update-order bias, diffusion/heat errors, no native
   element ledger, full-grid cost.
2. **Control-volume graph (CVG)** — nodes own conserved extensive state (mass, species moles,
   element atoms, thermal/chemical energy/enthalpy); edges own interface geometry/conductance.
   Fluxes are computed from an archived old state (or conservative implicit scheme), applied as
   equal-and-opposite pairs, and committed with a ledger. Sparse active node/chunk sets and a
   generation-stamped event queue are first-class. Analogue: SS14 tile volumes + LINDA archive;
   project `ThermalPropagationSubsystem` contact graph; SPF `SpatialThermal` graph.
3. **Partial/continuum model** — particles/SPH or continuous fields with interpolation. Existing
   `WaterSph::FCore`/SPF are the project reference; an independent 1D particle heat-conduction
   harness is included for comparison only. Strength: bulk flow/continuum; weakness: mixed
   resolution, neighbour/CFL cost, merge/split state loss.

**Proposed direction (HYPOTHESIS, not production acceptance):** use a sparse active
control-volume graph for heat/gas/phase/reaction/inter-system event transport; keep SPH/SPF and
Chaos ownership unchanged for their existing domains (water bulk motion, rigid contacts);
use cellular local detail only as a bounded detail layer if later measurements justify it. Runes
enter through `FFieldState`/`FEnvironmentState`/`FieldResolution` as external field sources and
medium coefficients, never as 44 per-rune scripts.

## 2. Frozen experiment criteria (identical to `SPEC.json`)

- **E1 thermal conduction vs analytical cosine**: 1D insulated finite-volume slab, L=1 m,
  A=1 m^2, rho=1000 kg/m^3, cp=1000 J/(kg K), k=1 W/(m K), T(x,0)=300+50 cos(pi x/L),
  t=10000 s, Crank-Nicolson 400 steps; N=64/128/256/1024. Analytic oracle
  `T=300+50 cos(pi x/L) exp(-k*pi^2*t/(rho*cp*L^2))`. PASS: relative L2 error at N=256
  <= 1e-4; convergence order N=64->256 >= 1.8; closed total heat capacity-weighted temperature
  drift <= 1e-10 relative; finite outputs; p50/p95 measured for N=64/256/1024.
- **E2 gas exchange**: 8 equal 1 m^3 ideal-gas volumes in a chain, T=300 K, N2 and O2 species,
  molar conductance `G_m=1e-4 mol/(Pa s)`, flux `G_m*(Pi-Pj)` with archived pair updates and
  conservative substeps (<=0.25 stability bound), t=1200 s (CL-02). Oracle: closed-system total moles
  per species and final uniform pressure `P_eq`. PASS: each species rel closure <= 1e-10,
  final pressure spread <= 1e-9 relative, no negative moles, boundary-reservoir ledger closure
  <= 1e-10 relative, negative injection typed rejected, stale event typed rejected; compare
  zone-average (Monstermos-like) and local pair trajectories as information, not as PASS criteria.
- **E3 phase cycle with latent heat**: 1 kg Water fixture from `materials.csv`
  (`cp_s=2217, cp_l=4217, cp_g=2067, Tm=273.15 K, Tb=373.15 K, Lf=350016, Lv=2350080 J/kg`);
  3000 heating steps of +1200 J then 3000 cooling steps of -1200 J. PASS: fusion/boiling plateau
  temperatures within 1e-9 K while latent fraction is strictly between 0 and 1; absorbed/released
  latent energies within 1e-9 relative of `m*Lf`/`m*Lv`; cycle returns T/phase/H within 1e-9;
  no phase skip; mutation without latent fails plateau/energy.
- **E4 reaction with element conservation**: `CH4 + 2 O2 -> CO2 + 2 H2O`, initial
  CH4=1.0, O2=1.5, CO2=0.1, H2O=0.2, N2=5.0 mol; each event extent limited to <=0.2 mol and by
  limiting reactant; `Q_fixture=802300 J/mol CH4`; element-consistent molar masses per CL-03. PASS: C/H/O element totals conserved within
  1e-12 relative; mass conserved within 1e-12 relative; total event heat equals `Q*extent_total`
  within 1e-12 relative; oxygen limiting extent exactly 0.75 mol; post-exhaustion/duplicate/stale
  event yields zero additional change; negative amount rejected.
- **E5 abstract fire/heat cascade**: safe 1D `GAMEPLAY_ABSTRACT` model, 12 gas control volumes,
  V=0.001 m^3 each, initial CH4=0.15, O2=0.30, N2=5.0 mol, T=300 K, cell 0 initial T=900 K,
  ignition T=600 K, fixture Q as E4, edge conductance G=10 W/K, dt=0.02 s, 20000 steps (400 s,
  CL-01 pre-implementation duration correction); reaction
  rate cap `5.0 s^-1 * n_CH4` at T>=Tign; molar cp fixture values
  CH4 35.7, O2 29.4, N2 29.1, CO2 37.1, H2O 33.6 J/(mol K). PASS: closed
  `thermal_energy + chemical_energy` residual <= 1e-10 relative, C/H/O elements <= 1e-10 relative,
  mass <= 1e-10 relative, final cell (index 11) consumes >= 0.5 of its initial CH4; controls
  O2=0 and all-T=300 do not burn; mutation double-applying heat fails energy closure.
- **E6 update-order permutation**: 32-node 1D chain, hot-spot initial state, same boundary,
  compare archived CVG orders (forward/reverse/random seeds 1..5) and naive in-place cellular
  sweep orders. PASS: CVG max absolute temperature difference across orders <= 1e-12 K; naive
  in-place max difference >= 1e-3 K (test sensitivity proof); identical seed replay identical hash.
- **E7 active chunks vs full update**: 2D 64x64 grid, 8x8 chunks (64 chunks), 4x4 hot region
  at center (+100 K over 300 K ambient), explicit archived 4-neighbour diffusion with per-step
  coefficient 0.1, 10 steps. PASS: full vs active max difference <= 1e-12 K; cumulative edge
  evaluations reduction >= 5x at active chunks <=25% average; active p50 <= 0.5x full p50;
  mutation that skips boundary chunks fails max-difference check. Negative/stale events excluded.
- **E8 fine<->coarse conservative transfer**: 64 fine 1D volumes (V=0.01 m^3, mass=10 kg,
  cp=1000 J/(kg K), N2/O2 species, T=300+50 sin(pi(i+0.5)/64)) coarsened by factor 2 and refined
  back. PASS: mass, volume, each species mole, enthalpy closure <= 1e-12 relative (volume <=1e-15
  relative); no negative; homogeneous roundtrip exact <=1e-12; heterogeneous refine conserves
  totals (gradient loss allowed and reported, not claimed exact); mutation dropping remainder
  fails closure. SPH merge/split is compared only as reference literature; no UE SPH run.
- **E9 negative/edge/environment**: negative mass/moles rejected; duplicate event idempotent or
  rejected with no double energy; stale generation rejected; closed boundary zero flux; open
  boundary energy/mass ledger residual <=1e-10 relative; nonfinite rejected; state hash unchanged
  on every rejection. PASS requires all cases true.
- **Reproducibility/timing/memory**: each experiment runs with fixed fixture parameters and seed;
  repeated run hash identical; timing `warmup=3, repeats=21` after warm-up, report p50/p95/mean/max
  wall ms via `time.perf_counter_ns`; memory via `tracemalloc` peak for representative cases;
  scaling sizes E1 64/256/1024, E2 4/8/16 volumes, E7 16x16/32x32/64x64, E8 fine 64/256/1024.
  PASS offline budget: total `scripts/run_all` wall <=120 s, single-case tracemalloc peak
  <=128 MiB, no third-party imports. GPU/RHI/UE performance is **NOT_RUN / LEASE_BLOCKED**;
  any integration budget is advisory `HYPOTHESIS` only.

## 3. Mutation and negative controls (must fail the targeted invariant)

`double_apply_heat`, `negative_mass_accept`, `stale_event_apply`, `phase_without_latent`,
`reaction_without_elements`, `coarse_drop_remainder`, `order_inplace`, `active_drop_boundary`.
Each mutation must be detected by its predicate; a mutation that still passes is a FAIL and is
reported, never hidden. Absence of a crash is not correctness.

## 4. Proposed budgets / ownership (Gate D alignment, advisory)

Existing project target is 33.3 ms p95 (`World/SimLoadGovernor.h`), separate CPU/GPU axes
(SAR `BUDGET_GUIDE.md`). Advisory matter-layer proposal (NOT_MEASURED, owner decision required):
soft 2.0 ms / hard 4.0 ms game-thread p95, max 64 active chunks per frame, event queue cap 4096
with 512 events/frame cap, no distance-only culling, no stored-energy dropping. Ownership:
material/thermal state stays with `UMaterialStateComponent`/`FMaterialProfile`; contact geometry
with `UThermalPropagationSubsystem`/Chaos; water/SPH with `WaterSph::FCore`/facade; EM with
`UEMNetworkSubsystem`; SPF owns physical admissibility/reference; SAR owns budget proposals only
(no actuator); WMS owns durable copper persistence/eviction and never water/SPH v1; ARS is
render-only and never mutates physics. Persistence across restart is WMS/coordinator's duty;
no unbounded exactly-once claim.

## 5. Out of scope

No production Source/Config/Content/Build.cs/.uproject edits, no UE/UBT/GPU/Monolith run, no
merge/push, no external code/assets copied, no physical/quantitative claim for the abstract
fire/heat cascade or the Python CPU harness, no independent acceptance self-award. Gate E status
is `REVIEW_PENDING` until a separate read-only reviewer signs the frozen candidate.
