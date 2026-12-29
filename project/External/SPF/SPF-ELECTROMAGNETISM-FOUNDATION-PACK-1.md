# SPF-ELECTROMAGNETISM-FOUNDATION-PACK-1 — final pack report (A/B/C sequential gates)

**Pack verdict: three bounded standalone electromagnetic foundation gates executed and committed sequentially; all scoped statuses `REFERENCE_VERIFIED_SCOPED` + `NATIVE_PARITY_VERIFIED_SCOPED`, with explicit limitations/refusals/NOT_RUN. No production activation, no UE integration, no SAR pin/contract change.** Independent owner review/ratification remains pending; this report is not self-certification.

## Commits / baseline

- Pack baseline ancestor: `2e1223852a0838055bff9133cf60bbcff97e5e7b` (UE R1 runtime commit; UE evidence/status frozen, not pursued in this pack).
- **Gate A** `SPF-ELECTROSTATIC-REFERENCE-1`: commit `91db8fe92db5d5fcd39862dc76ef542a4a9e359e`, parent `2e1223852a0838055bff9133cf60bbcff97e5e7b`.
- **Gate B** `SPF-MAGNETOSTATIC-REFERENCE-1`: commit `8d181cd0975ca89f8368b0898fbaabb07354162c`, parent `91db8fe92db5d5fcd39862dc76ef542a4a9e359e`.
- **Gate C** `SPF-DC-CIRCUIT-ELECTROTHERMAL-1`: commit containing this report, parent `8d181cd0975ca89f8368b0898fbaabb07354162c` (exact SHA reported in the final response).
- Canonical SPF-SAR-2.1 pin `433341086bc3736dafd903958c085bda9c60a774` unchanged; `NEW_SPF_PIN=null`; no SAR schema/spec/fixture/tag changes; SAR owner decision packet preserved read-only.
- `Tools/build_core.ps1` remains byte-identical to prior gates; new gates build through additive `Tools/build_em_core.ps1`; default offline CMake retains no mandatory external dependency.

## Gate results

| Gate | Status | Predeclared spec (change_log empty) | Report | Evidence |
|---|---|---|---|---|
| A `SPF-ELECTROSTATIC-REFERENCE-1` | `REFERENCE_VERIFIED_SCOPED` + `NATIVE_PARITY_VERIFIED_SCOPED` | `Data/Reference/spf_electrostatic_reference_spec.json` SHA-256 `af9388d4...` | `SPF-ELECTROSTATIC-REFERENCE-1.md` | `Evidence/spf-electrostatic-reference-1.json`, raw benchmark, corpus |
| B `SPF-MAGNETOSTATIC-REFERENCE-1` | `REFERENCE_VERIFIED_SCOPED` + `NATIVE_PARITY_VERIFIED_SCOPED` (separate capability matrix) | `Data/Reference/spf_magnetostatic_reference_spec.json` SHA-256 `f9838420...` | `SPF-MAGNETOSTATIC-REFERENCE-1.md` | `Evidence/spf-magnetostatic-reference-1.json`, raw benchmark, corpus |
| C `SPF-DC-CIRCUIT-ELECTROTHERMAL-1` | `REFERENCE_VERIFIED_SCOPED` + `NATIVE_PARITY_VERIFIED_SCOPED` | `Data/Reference/spf_dc_circuit_electrothermal_spec.json` SHA-256 `3f6ccd4a...` | `SPF-DC-CIRCUIT-ELECTROTHERMAL-1.md` | `Evidence/spf-dc-circuit-electrothermal-1.json`, raw benchmark, corpus |

### A. Electrostatics (actual achieved scope)
Stationary separated point charges in vacuum or homogeneous linear isotropic positive `epsilon_r`; declared `epsilon0 = 8.8541878128e-12 F/m`, `phi(inf)=0` gauge; potential, E field, pair forces, pair energy, explicit work with fixed-source vs isolated-pair bookkeeping; near-field/coincidence explicit refusal (no clipping), self terms excluded; analytic + finite-difference oracles; seeded 40-case Python/C++ differential parity 0 mismatches (162 checks, 6/6 refusals, worst error/tolerance 4.06e-06); 12/12 negative controls; benchmark direct O(N²) N=16/128/512 raw (N=512 potential+field 411 ms, pair energy 152 ms, net force 151 ms median CPython; memory 237,688 B; no UE speedup claim). Not conductors/breakdown/radiation/self-energy/nonlinear media.

### B. Magnetostatics (actual achieved scope, separate capability rows)
`mu0=4*pi*1e-7 H/m` declared; ideal point dipoles far-field only (r>near radius and >5×explicit size), proper body-frame rotation, analytic pair forces/torques with total force + intrinsic/orbital torque balance; closed polyline loops analytic segment Biot-Savart with wire-radius refusal, vector-area moment and far-field convergence (N=128 on-axis rel error 2.81e-4; 50a far-field error 5.99e-4); single weak linear induced dipole in prescribed field with explicit sphere `alpha=V chi/(1+N chi)` (`|chi|<=0.1`), `U=-1/2 m·B`, gradient force, saturation/hysteresis/mutual refusal; linear inductance held-current coenergy/held-flux energy balances and supplied electrical work distinction; Python-only uniform magnetization/split/field-energy/state-transfer probes and optional uniform-field Boris Lorentz test (KE drift <=1.98e-15, velocity error 64/128/256 steps = 5.039/1.261/0.315 m/s, orbit radius ~2000 m for r_L=1000 m). Seeded 36-case parity 0 mismatches (300 checks, 4/4 refusals, worst 1.69e-12); 15/15 controls; native 21/21; benchmark N=16/64/128 dipole pairs (3.64/54.79/225.73 ms median) and loop segments 16/64/128 (0.123/0.470/0.967 ms). Finite magnets `NOT_IMPLEMENTED`; nonlinear/mutual refused; Magpylib `NOT_RUN` (not installed); catalogue magnetic properties `UNKNOWN` (paramagnetic tag only, explicit fixtures only); no blanket MAGNETISM PASS.

### C. DC circuit / electrothermal (actual achieved scope)
Lumped DC graph passive linear resistors + ideal DC voltage/current sources, dense partial-pivot MNA, one deterministic reference per independent component (auto lexicographically smallest or explicit exactly one), KCL/KVL/power/solver residuals checked; explicit conductor `R=rho_e L/A` and linear `R(T)` fixture only (catalogue `elec` is catalog conductivity class not SI S/m; electrical properties `UNKNOWN`; 5286 rows unchanged); contradictory/redundant ideal source loops, open current sources, floating/singular networks, invalid topology/numeric guards/stale revision all typed atomic refusals. Joule heating coupled via explicit energy ledger to existing verified thermal API: C++ stateful `FThermalSession`/`ApplyThermalEnergy` native test for Copper (two 0.5 J steps energy-conserved, temperature rises, no reset) and Python cumulative `CoreThermalSink` over verified `spf-core` `run_thermal` (two 0.01 s steps 0.5 J each match direct 1.0 J API state T=300.005615 K E=53341 J, one 0.02 s request, API ledger `CONSERVED`, one thermal update per accepted request). Fixed-R constant-C analytic (C=10 J/K, 50 J -> 305 K exact); variable R(T) pure constant-C fixture convergence errors 2.41e-4 / 1.21e-4 / 6.04e-5 K at dt 0.4/0.2/0.1 s, observed orders 0.9999/0.9999; stability index limit <=1 and valid-range runaway refusal with zero state mutation/no clamp; request idempotency/conflict/rollback; reference-only sever/revision no hidden path. Seeded 32-case parity 0 mismatches (501 checks, 8/8 refusals, worst 7.10e-06); 15/15 controls; native 29/29; benchmark 4/16/64 nodes median 0.1116/0.4528/4.3756 ms, residuals <=2.8e-14, memory peak 209,816 B. Optional RC transient `DEFERRED_NOT_IMPLEMENTED`; AC/full Maxwell/RLC/motors/arcs/semiconductors/breakdown/electrochemistry/spatial heat transport/finite source storage/soft thermal losses excluded; ngspice `NOT_RUN`; no production topology integration.

## Technology scout (pack D)

Evidence `Evidence/spf-em-technology-scout.json`, checked 2026-12-16 (public docs/license pages read-only; no code/data/download/execution):
- Magpylib 6.3.0 cited (BSD-2-Clause; deps numpy/scipy/matplotlib/plotly; not installed) `REFERENCE_ONLY_NOT_RUN`; analytic idealization limits + FD force noted; no comparison claimed.
- MFEM miniapps (LICENSE BSD-3-Clause fetched; not installed/built) `REFERENCE_ONLY_NOT_RUN`; disproportionate for current scope, future FEM research only.
- FEMM 4.2 (Aladdin Free Public License; bundled Triangle/Lua separate terms; not installed) `REFERENCE_ONLY_NOT_RUN`; no embedding/copying.
- ngspice manual v47 (modified BSD-3-Clause with exceptions; not installed) `REFERENCE_ONLY_NOT_RUN`; dense MNA + analytic oracles sufficient for bounded DC, no comparator claim.
- Eigen 5.0.1 (MPL-2.0; header-only C++14, no deps; not installed/copied) not needed for small dense MNA.
- COMSOL 6.3 quasistatic doc (commercial; applicability note only): quasistatic approximation ignores displacement current and assumes dimensions small vs wavelength; used to keep A/B/C scope declarations honest.
- No external dependency added; Python reference uses stdlib only; unavailable comparators honestly `NOT_RUN`.

## Tests / verification / isolation

- `python Tools/verify_all.py` PASS: **202 Python tests** (192 Gate A snapshot + 5 Gate B + 5 Gate C; all prior tests included and unchanged/weakened test assertions only fixed for dynamic HEAD ancestry), native Release/Debug existing core tests (72+ ...), new native tests 23/23 A, 21/21 B, 29/29 C, all prior gates PASS including matter-separation backend/adoption, SAR, thermal, SPH, UE statuses.
- Evidence/state docs updated: `SPF-STATUS.md`, `SPF-NEXT.md`, `CHANGELOG.md`, `Data/Knowledge/contracts.json` (A/B/C contracts), `Data/Knowledge/known_issues.json` (scoped limitation issues), `Data/Knowledge/evidence.json`, `Data/Guides/KNOWN_LIMITATIONS.md`, `SOURCE-MANIFEST.json`, allowlisted CLI/MCP suites `electrostatic_reference`, `magnetostatic_reference`, `dc_circuit_electrothermal` (MCP tools unchanged 21, no arbitrary execution tool added).
- Isolation: only SPF owned files touched; Game/SAR/WMS/SPF-UE-Lab read-only untouched; no UE/UBT/editor/shader/GPU-heavy execution; no reset/stash/rebase/merge/push; no foreign processes killed; prior UE R1 PARTIAL/inertia mismatch evidence/reports and SAR 2.1 pending decision packet/pin preserved.

## Preserved production/status flags

`PRODUCTION_INTEGRATION=NOT_STARTED_OFF`, `PRODUCTION_SPH_STEPPING=OFF`, `MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED`, `PHYSICAL_CUTTING_LAW=NOT_MODELED`, `UE_SPEEDUP=NOT_MEASURED`, `ACTUATOR_GRANT=NONE_IN_THIS_GATE`, `automatic_actuator=false`, `SAR_SCHEMA_MATCH=false`, `SAR_migration=PARTIAL`, `runtime_integration=false`, `GENERAL_MESH_BACKEND=EXPERIMENTAL`. UE R1 remains `PARTIAL_RUNTIME_VERIFIED_SCOPED`, `UE_CORE_RUNTIME_VERIFIED_SCOPED=NOT_AWARDED_PARTIAL_SCOPE`; SPF-SAR-2.1 normative decisions remain pending separate owner decisions. This pack does not resolve UE or SAR defects.

## Future gate plan (pack E — research/spec proposal only, NOT implementation authorization)

- **E1 `SPF-EM-INDUCTION-REFERENCE-1`** (proposed ONE next bounded gate): flux/Faraday-Lenz, mutual inductance symmetric PSD matrix, RL/RLC step stability, motional EMF, source/mechanical/field/Joule energy balance, fixed-current vs fixed-flux accounting, rotating-loop reciprocity/back-EMF; requires new predeclared spec, independent analytic/seeded oracles, Python+C++ parity, separate owner authorization. Based on actual A/B/C results, analytic/lumped next step is cheaper and better verifiable than FEM/eddy-current now.
- **E2 `SPF-EM-MATERIAL-RESPONSE-1`**: finite geometry, demagnetization, nonlinear B-H/saturation/hysteresis only with validated material data (catalogue currently UNKNOWN); distinguish irreversible loss/heat; Curie only if supported data.
- **E3 `SPF-EM-EDDY-CURRENT-1`**: bounded magnetic quasistatic conductor, skin-depth/domain applicability, analytic/FEM offline reference, Lenz braking/inductive heating, energy closure/convergence, reduced-order model validation; avoid global high-res FEM runtime.
- **E4 `SPF-EM-COUPLED-REFERENCE-1`**: reusable local mechanical wrench/source work/internal heat/magnetic-electrical state transfer under cut/merge/phase change/persistence, budgets/refusals, no SAR auto grant; later research only if justified by gameplay needs. UE integration deferred/frozen; inertia/performance fixes require dedicated later gates.

## Next decision needed

Owner/independent review of the three scoped results and evidence; decide whether to authorize E1 `SPF-EM-INDUCTION-REFERENCE-1` as one separate bounded gate, or stop at A/B/C evidence. No production activation, no UE integration, no SAR actuator or contract change is authorized or implied.
