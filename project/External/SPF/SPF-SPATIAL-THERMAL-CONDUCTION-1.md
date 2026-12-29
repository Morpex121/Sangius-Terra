# SPF-SPATIAL-THERMAL-CONDUCTION-1 — Pack 5-7 Gate A report

**Status:** `SPATIAL_THERMAL_CONDUCTION_REFERENCE=VERIFIED_SCOPED`; `SPATIAL_THERMAL_CONDUCTION_NATIVE_PARITY=VERIFIED_SCOPED`; `THERMAL_GRAPH_STATE_JOURNAL=VERIFIED_SCOPED_PYTHON`; `THERMAL_GRAPH_NATIVE_TRANSACTION_PARITY=NOT_CLAIMED`; `PHASE_COUPLING_EXISTING_THERMAL_API=VERIFIED_SCOPED`; `ARBITRARY_FEM_CFD=NOT_IMPLEMENTED`; `MIXED_RESOLUTION_SPH=MIXED_RESOLUTION_UNSUPPORTED`; `NGSPICE_ORACLE=NOT_RUN_NOT_INSTALLED`. Bounded finite control-volume graph (1D slab / small orthogonal 2D examples, not arbitrary FEM/CFD), no production/UE/Game/SAR integration. Owner/independent ratification pending.

## Baseline / artifacts / preflight

- Baseline `d737d47a310926d629fcc4bb116c65addcd1e052` (parent `c19844f...`, prior Pack 4 Gate B); predeclared spec `Data/Reference/spf_spatial_thermal_conduction_spec.json` SHA-256 `223b8fa51011e01a77a8c4b1c3c1fef7da6faf18e345f22e88ed5da7584df56a`, `change_log=[]`.
- Preflight `Evidence/spf-integration-readiness-pack5-preflight.json`: baseline exact, clean tracked tree; **243 Python tests** baseline reproduced; direct Release native **348 unique checks** (289+30+29; Release/Debug not summed); Pack 4 Gate A/B statuses/parity audited; historical **208** tracked Evidence unchanged/0/0/0 (2 pre-existing CRLF working byte diffs git-content-identical and wrapper-preserved); `ngspice` NOT_RUN_NOT_INSTALLED; historical spec/report/evidence byte-identical.
- Evidence `Evidence/spf-spatial-thermal-conduction-1.json` SHA-256 `47ec8e24e49168e174e7fbc01e5f3b023818356e270988264cfa01365fa546ea`; raw benchmark `9db1ba0cb41049a89d67e8cf630dc1171b67f0862c896bedf809cb48cdb2e53e`; corpus `533960dab1ba1b24a96d5bb08bb504509f599cc215c9a7bf90a4f40a884f1e25`; native logs additive; report this file.
- Historical Evidence relative `d737d47...`: **208 unchanged / 0 changed / 0 missing / 0 other**; pre-existing Evidence preserved byte-identically by preserving wrapper; SPF-SAR-2.1 pin `433341086bc3736dafd903958c085bda9c60a774`, `NEW_SPF_PIN=null`.

## Scope / model

- Bounded graph cells with explicit `mass_kg>0`, `volume_m3>0`, `initial_temperature_K`, explicit valid temperature range, explicit thermal conductivity `k W/mK` when geometry edges used; explicit edges `(i,j,G[W/K])` or series geometry `R=length_i/(2*k_i*area)+contact_specific/area+length_j/(2*k_j*area)`, `G=1/R`; zero `G`/zero `k` path insulated; duplicate/self/unknown/geometry-without-k refused. Symmetric edge evaluated once: `Q_i=G(T_j-T_i)dt`, `Q_j=-Q_i`.
- Material cells: either existing verified enthalpy/phase model by catalog `material_id` (C++ `FThermalSession`/`ApplyThermalEnergy`; Python uses existing documented enthalpy/phase oracle contract derived from verified thermal model; no duplicated latent heat) or explicit constant-capacity SI fixture `U=C*T`; unknown material refused; thermal API clamp/negative-energy/valid-range violation refused typed (no hidden clamp/compensation).
- Boundaries: insulated default; signed heat flux `q W/m2` positive into cell with area -> `Q=q*A*dt`; prescribed temperature conductance `G_bc=h*A` -> `Q=G_bc(T_bc-T_cell)dt`; Dirichlet fixed cell must match initial T, state fixed, edge heat exchange accounted in external reservoir; one BC/cell, no Dirichlet-Dirichlet edge; external reservoir ledger sign explicit, source counted once per boundary per substep.
- Ledger: `Delta U_cells + Delta E_external_reservoir = residual`; edge exchange antisymmetric residual 0; per-step/cumulative residual checked abs `1e-3 J` + rel `1e-4`; `compensation_J=0`.
- Explicit stability: `C_floor` = fixture C or `mass*min(cp_solid,cp_liquid,cp_gas)`; `S_i=sum incident G + prescribed-temp G_bc`; stable `h<=0.5*min(C_floor/S_i)`; auto substeps `ceil(dt/h)` bounded by substep/work budget -> typed `REFUSED_DT_STABILITY_BUDGET`/`REFUSED_BUDGET_EXCEEDED`; exact uniform equilibrium no-op proven (all edge T equal, zero flux, prescribed-temp differences zero) preserves time/revision/state; no state deletion. Nonlinear enthalpy uses conservative `C_floor`; existing thermal API checks phase plateau/enthalpy/range; clamp refused.
- Python-only `ThermalGraphState`: revision/time/journal replay/conflict/stale, topology/contact revision via explicit edge/BC replacement (`REFUSED_UNKNOWN_CELL`, stale, invalid atomic), step failure rollback; `split_cell_conservative` homogeneous known-volume split only, mismatched T/material/mixed volume refused; no mixed SPH claim.

## Acceptance results

| ID | Result | Evidence / fact |
|---|---|---|
| A1 insulated total energy each step | PASS | two-cell/4-cells/Copper cases: total U unchanged, residual <=1e-6, external 0, compensation 0 |
| A2 two-cell analytic exponential/refinement | PASS | errors `0.08290 / 0.04119 / 0.02053 K`, orders `1.009 / 1.004` vs `350±50 exp(-2Gt/C)` |
| A3 steady layered slab analytic flux | PASS | fixed 400/300 K ends, middle 350 K exact, external net 0, residual <=1e-9 |
| A4 transient slab refinement independent RK4 oracle | PASS | 5-cell slab errors `1.23e-4 / 6.14e-5 / 3.07e-5 K`, orders `1.0024 / 1.0012` vs RK4 reference |
| A5 uniform equilibrium + permutation invariance | PASS | 4-cell equilibrium no-op 3 substeps, 0 edge evaluations, residual 0; reversed cell/edge order identical |
| A6 heterogeneous series/contact resistance | PASS | explicit half-cell k=2/4 + contact 0.02 vs 0.04 gives exact `G=1/5.75` vs smaller G; flux/ledger conserved |
| A7 zero conductance/unknown geometry/k refused | PASS | G=0 and k=0 paths no change/no edge eval; missing k geometry `REFUSED_THERMAL_CONDUCTIVITY_UNKNOWN` |
| A8 Dirichlet/Neumann flux external reservoir source once | PASS | +100 W/m2 -> T=301 K, ext=-1000 J; negative -> T=299 K, ext=+1000 J; prescribed temp -> T=310 K ext=-10000 J; Dirichlet 300/400 neighbor -> 310/400 ext=-10000 J; residual <=1e-9 |
| A9 phase plateau/latent repeated API steps | PASS | Water 0.001 kg at 273 K: 100 J step T=273 K solid fraction 1->0.7143; 200 J ->0.4286; 400 J crosses to liquid T=284.853 K, ΔU=400.0 J, residual 0; native C++ also 2 Water plateau/crossing tests via existing thermal API |
| A10 explicit stability auto-substeps/budget/no clamp | PASS | G=1000/C=1000 dt=10 -> nsub>1 safety factor 0.5 residual<=1e-8; substep_budget=1 -> REFUSED_DT_STABILITY_BUDGET; huge negative flux -> REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE without state fields |
| A11 topology revision/journal/replay/conflict/stale/rollback | PASS | replay idempotent; conflict/stale/unknown cell refused; valid topology revision increments revision; invalid duration and out-of-range flux step rollback state identical |
| A12 conservative homogeneous split guard | PASS | 0.4/0.6 volumes of 2 kg/600 J Copper parent -> exact mass/energy fractions; differing T/material refused heterogeneous; volume mismatch refused mixed/unknown intersection |
| A13 invalid geometry/material/dt/budget/overflow | PASS | 12/12 seeded typed invalid + extra steps/dt/subbudget/zero C/range refused atomic with no state fields |
| A14 seeded 40+12 parity | PASS | seed 20261230: **52 cases (40 valid/boundary + 12 invalid), 1012 numeric checks, 0 mismatches, 12/12 refusal matches**, Python/C++ repeat exact, worst error/tolerance `0.00423` |
| A15 negative controls/oracles/native/sanitizers | PASS | 10/10 negative controls detected; independent RK4/modal/analytic oracles; MSVC Release **27/27**, Debug **27/27** (same tests not double-counted); isolated clang-cl **ASan PASS 27/27**, **UBSan NOT_RUN** (coverage/reason recorded) |
| A16 benchmark/scope/isolation | PASS | 18 native in-process Release benchmark cases (assembly/active/idle 1/10/100/1000/10000 cells + Copper 1/10/100 mapping), Python 6 stages, CLI subprocess separate; 5 warmup + 30 repeats; raw p50/p95/p99/max/MAD/checksum/work/memory; historical Evidence 208/208 preserved; archive extracted twice offline; no UE/FPS claim |

## Measured performance (5 warmup + 30 repeats; wall ms per invocation; raw samples in raw benchmark)

Native C++17 Release in-process:
- Assembly/validation 1/10/100/1000/10000 cells: p50 `0.0036 / 0.0313 / 0.5059 / 4.8226 / 78.0067`; p95 `0.0039 / 0.0460 / 0.6473 / 9.5087 / 85.2725`; p99 `0.0039 / 0.0460 / 0.6783 / 15.2684 / 85.8178`; max same p99.
- Step active 1/10/100/1000/10000 cells (edges 0/9/99/999/9999): p50 `0.0032 / 0.0322 / 0.4425 / 4.6947 / 76.7986`; p95 `0.0034 / 0.0466 / 0.5033 / 5.0437 / 82.8170`; p99/max `0.0035 / 0.0684 / 0.5060 / 12.4422 / 90.0102`.
- Idle equilibrium exact no-op 1/10/100/1000/10000 cells: p50 `0.0032 / 0.0318 / 0.3076 / 3.2066 / 74.5383`; p95 `0.0033 / 0.0403 / 0.3942 / 4.9029 / 79.5442`; p99/max `0.0034 / 0.7676 / 0.4471 / 5.2528 / 80.3361`; edge evaluations 0.
- Verified Copper mapping 1/10/100 cells (existing FThermalSession init/apply; CSV load per cell makes this slow, documented budget limit not hidden): p50 `11.1064 / 109.0435 / 1077.0664`; p95 `11.3607 / 111.4475 / 1082.8289`; p99/max `11.9002 / 111.5146 / 1084.9888`. This is not representative of pure constant-C step cost; no approximation substituted.
- Memory method: Windows working/peak set bytes before/after; MSVC 1951; 1 thread; checksum consumed; `allocation_counter=NOT_MEASURED_STDLIB`.
- Python: active 1/10/100 cells p50 `0.0297 / 0.1401 / 1.1348 ms`; idle equilibrium p50 `0.0291 / 0.1268 / 1.0330 ms`; tracemalloc peaks `4136 / 12592 / 135984 bytes` (idle similar).
- CLI subprocess single protocol p50 `135.7802 ms`, p95 `140.4520`, max `141.4013` (interpreter/process startup+JSON, not kernel latency).
- Complexity: assembly O(cells+edges+bcs); active step O(edges+bcs+cells) per substep; idle exact equilibrium skips conduction/thermal writes after equality proof; material cells invoke existing thermal API per cell; no UE FPS claim (`UE_SPEEDUP=NOT_MEASURED`).

## Capability / flags / limits

| Capability | Status |
|---|---|
| Bounded thermal graph conduction Python+C++ | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` |
| Python state journal/topology revision/rollback | `VERIFIED_SCOPED_PYTHON` |
| Native stateful transaction parity | `NOT_CLAIMED` (Gate B facade separate) |
| Phase coupling existing verified thermal API | `VERIFIED_SCOPED` |
| Arbitrary FEM/CFD | `NOT_IMPLEMENTED` |
| Mixed-resolution SPH | `MIXED_RESOLUTION_UNSUPPORTED` |
| Production integration | `NOT_STARTED_OFF` |

Preserved: `PRODUCTION_INTEGRATION=NOT_STARTED_OFF`, `PRODUCTION_SPH_STEPPING=OFF`, `MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED`, `PHYSICAL_CUTTING_LAW=NOT_MODELED`, `UE_SPEEDUP=NOT_MEASURED`, `ACTUATOR_GRANT=NONE_IN_THIS_GATE`, `automatic_actuator=false`, `SAR_SCHEMA_MATCH=false`, `SAR_migration=PARTIAL`, `runtime_integration=false`, `GENERAL_MESH_BACKEND=EXPERIMENTAL`; UE R1 PARTIAL and `UE_CORE_RUNTIME_VERIFIED_SCOPED` not awarded; SAR pin unchanged.

Limits: arbitrary FEM/CFD, non-orthogonal/unstructured graphs, radiation/convection fields, mixed-resolution SPH, native stateful transaction parity (Gate B next), full-phase chemistry, production/UE integration excluded; `ngspice` NOT_RUN. Next Gate B native stateful facade/coupled E2 finite-source transaction; Gate C integration readiness/handoff.
