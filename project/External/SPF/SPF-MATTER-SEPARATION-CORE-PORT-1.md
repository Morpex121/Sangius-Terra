# SPF-MATTER-SEPARATION-CORE-PORT-1

Status: **CORE_PORT = VERIFIED** (standalone C++17 reference core port, local gate only).
Preserved boundaries: **MATTER_SEPARATION_REFERENCE = VERIFIED** (historical Python reference unchanged), **PHYSICAL_CUTTING_LAW = NOT_MODELED**, **GENERAL_MESH_BACKEND = EXPERIMENTAL**, **PRODUCTION_INTEGRATION = NOT_STARTED_OFF**, **PRODUCTION_SPH_STEPPING = OFF**, **MIXED_RESOLUTION_SUPPORT = MIXED_RESOLUTION_UNSUPPORTED**, **UE_SPEEDUP = NOT_MEASURED**, **ACTUATOR_GRANT = NONE_IN_THIS_GATE**, `automatic_actuator=false`, **SAR_migration = PARTIAL**, **SAR_SCHEMA_MATCH = false** (not claimed).
No UE/Game/SAR/production changes; Python reference remains the independent oracle and is not replaced.

## 1. Preflight and predeclared specification

- Actual HEAD at gate start: `433341086bc3736dafd903958c085bda9c60a774` (SPF-SAR-CONTRACT-HARDENING-1, descendant of expected checkpoint `d1b8a17`/parent `b5b0c35`; ancestry verified; working tree clean before gate changes).
- Reference specification `Data/Reference/matter_separation_spec.json` unchanged, SHA-256 `de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f` (matches expected). Historical reference evidence/doc untouched.
- Predeclared new spec (written before implementation; `created_before_implementation=true`, `change_log=[]`):
  `Data/Reference/matter_separation_core_port_spec.json`, SHA-256 `951b8282723424ca08c21d166fe783608a458c9a204e4c177646992d26c380e6`.
  Inherits scope/tolerances unchanged (`geometry_rel_tol=1e-12`, `plane_tol_m=1e-12`, volume/mass `1e-9`, COM `1e-9 m`, inertia rel `1e-8`, PSD `1e-10`, momentum/angular/energy `1e-9`, material mass `1e-12`, min side fraction `1e-8`, cap rel `1e-9`); scope `CLOSED_CONVEX_POLYHEDRON_FLAT_PLANE_NO_KERF; homogeneous or piecewise-homogeneous convex volumetric regions`; no new physics/UE/Game/SAR.
- Previous gate `SPF-SPH-UNIFORM-PATCH-POLICY-1` reported separately from evidence: commit `b5b0c3515888ace790be73f46fb12f62e55ceb50`; `Evidence/sph-uniform-patch-policy.json` SHA-256 `a36837f4c2917b165323ddc24b8b58f66856310fc6663e08700af29c986e65c0`; `UNIFORM_PATCH_REFERENCE_POLICY=VERIFIED`, `MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED`, `CANDIDATE_ACCEPTANCE=NONE_ACCEPTED`, `PRODUCTION_INTEGRATION=NOT_STARTED_OFF`, `PRODUCTION_SPH_STEPPING=OFF`, `ACTUATOR_GRANT=NONE_IN_THIS_GATE`, `automatic_actuator=false`; spec SHA-256 `2aa7689f...`; limitation: reference policy only, no world mutation/production scheduler, local statuses not canonical SPF-SAR enum, no actuator. Not modified in this gate.
- Read-only audit: observations recorded before/after in evidence; at final verify_all observation Game `9058f15d63cf09731f010c7a13bc63494ad06069` (dirty observed, 65 entries, not modified), SAR `6e9e28504d0a43d7427b7e3acba16491e8a72b66` (dirty observed, 4 entries; external agents active and SAR head moved during the gate; not modified). No UE run.

## 2. C++ core implementation

Standalone C++17 in existing `spf_core` CMake library (MSVC Build Tools 18 / cl 14.51.36231, x64, existing `/W4 /permissive- /utf-8`; double precision reference path; no fast-math/unsafe FP optimizations; no UE types/dependencies):

- `Core/include/spf/MatterSeparation.h`, `Core/src/MatterSeparation.cpp`:
  - mesh validation/canonicalization (closed oriented manifold directed-edge/watertight check, convexity, limits, canonical sorted vertices/faces);
  - plane classification no-op/outside/tangent/within-tol, strict cross, thin valid/extreme thin refusal, convex clipping with caps ordered around section centroid, closed outward validated pieces, measured cap/new surface area;
  - signed-tetrahedra mass properties in local reference with full symmetric inertia tensor, Jacobi eigenvalues/PSD, COM/first mass moment;
  - convex material-region intersection/clipping, coverage/overlap refusal, local per-region/material/phase mass, internal energy, temperature carried per region (never summed), optional charge / null when unknown;
  - rigid motion child velocity/omega, P/L about declared fixed origin, kinetic translational/rotational/total and internal energy, parallel-axis parent inertia reconstruction, atomic refusals with zero state/ID/ledger mutation;
  - exact deterministic IDs/lineage: SHA-256 canonical JSON identical to reference (`probe`: proposal id `cut-<20hex>`, child id `<parent_body>::<op>::<side>::<comp>::<12hex>`; Python-compatible decimal rounding/float formatting verified by exact parity);
  - pure `ReferenceLedger` idempotent by `(parent_snapshot_id, operation_id)`, `compensation_J=0`, physical cutting law `NOT_MODELED`, kerf `NOT_IN_SCOPE`;
  - `ValidateProposal` recomputes geometry/mass/material/T/energy/charge/inertia/P/L/K and exact deterministic IDs/lineage, catching mutated proposals.
- `Core/cli/matter_separation_driver.cpp`: JSON-lines driver modes `cut` (returns proposal/diagnostics/energy/ledger/validation), `ledger` (repeat/idempotency), `bench` (in-process core-only timing + optional sequential workload + process peak working set via Windows `GetProcessMemoryInfo`). Driver output validated by parity harness; no filesystem/SAR/Game access.
- Native tests `Core/tests/test_matter_separation.cpp` / executable `spf_matter_separation_tests.exe`: **72 PASS / 0 FAIL**, independent of Python solver (analytic cube/tetra rational oracle `125/192`, COM `(3/8,3/8,3/8)`, x=1/3 volumes/COM, edge/thin, piecewise/swap, rigid motion/inertia, sequential/ledger/lineage, metamorphic, invalid/unsupported, negative controls, determinism, scope).

## 3. Independent parity and matrix A-K

Corpus: `Data/Reference/matter_separation_core_corpus.json`, SHA-256 `7e4cf18a4f83eb302381d2d9cfbb54588e3bbbf55855ff756d05eff0a263c495`, generated deterministically by `Tools/build_matter_separation_core_corpus.py` with predeclared seed **20261216** and no result-based filtering. **176 cases = 137 PARTITION_OK valid + 39 boundary/invalid/non-partition**, including all historical valid/edge fixtures and seeded box/tetra/prism4/prism8/prism16/box_regions/box_no_charge families. Inputs and expected Python outputs are stored in the corpus.

Harness `Tools/matter_separation_core_parity.py` feeds identical JSON inputs to Python reference (in-process) and C++ driver; compares status/refusal codes, exact proposal/child IDs and lineage, canonical geometry vertices/faces, all physical/material/energy/rigid fields within inherited tolerances, validation pass, ledger/diagnostics. Result:

- **PASS**, **0 mismatches** over **43,211 numeric/exact checks** across all 176 cases; Python reproduces all 176 stored expected outputs.
- **Worst parity error vs tolerance: ratio 0.492037** (abs error `4.92037e-13` vs tolerance `1e-12`, parent inertia off-diagonal, `seed_057_box_regions`); all parity errors < 0.5× tolerance.
- Ledger replay PASS (exact entry counts/replay flags for accepted + refusal cases); negative controls 10/10 detected (missing part, wrong inertia/COM/mass/status/child ID/temperature/internal energy/energy-law string/local material swap with equal global totals); determinism: C++ driver stdout byte-identical on repeated full corpus run, Python repeat exact; Python input immutability spot-check pass.

| Gate criterion | Historical matrix mapping | Status | Evidence |
|---|---|---|---|
| A analytic/Fraction oracle | historical A cube + B tetra rational | PASS | native A_* incl exact `125/192` tetra rational + parity |
| B plane edge cases | historical C | PASS | native B_* + corpus 14 boundary cases |
| C piecewise materials | historical D | PASS | native C_* + parity mixed/three-region/null-charge/swap counterexample |
| D rigid motion/inertia | historical E | PASS | native D_* + parity shifted origin/P/L/K/internal/PSD/reconstruction |
| E sequential/replay/lineage | historical F + G | PASS | native E_* + parity ledger replay + sequential corpus |
| F metamorphic | historical I | PASS | native F_* + parity translation/rotation/scale/sign flip/face permutation |
| G differential corpus | historical corpus coverage | PASS | 176 cases (137 valid >=100; 39 boundary/invalid >=30), 0 mismatches |
| H negative controls | historical J negative subset | PASS | native H_* + parity 10/10 mutations detected |
| I determinism | repeatability | PASS | byte-identical C++ repeat same toolchain; exact semantic IDs; Python repeat exact; no cross-platform claim |
| J build/memory-safety | Debug/Release/warnings/sanitizer | PASS (sanitizer NOT_RUN honestly) | Release+Debug builds/tests 72/0 PASS each; 0 compiler warnings observed; ASan/UBSan NOT_RUN (MSVC baseline no configured sanitizer runtime; UBSan not offered by MSVC) — not claimed PASS |
| K SAR boundary | contract/no actuator/regressions | PASS | SAR hardening evidence unchanged (PARTIAL, SAR_SCHEMA_MATCH=false, no actuator); Game/SAR read-only audit; reference spec unchanged |

## 4. Performance (measured, not promised)

Predeclared protocol: 5 warmup + 30 repetitions per fixture, wall-clock ms per single workload, median/p95 + raw values; Python core-only in-process `time.perf_counter_ns`, C++ core-only in-process `std::chrono::steady_clock` inside driver bench mode; correctness checked each call. Environment: Windows 10 19045, Python 3.14.7, 8 logical CPUs Intel64 Family 6 Model 165, CMake 4.3.1-msvc1, MSVC 14.51.36231, Release (Debug separately built/tested); same machine; UE not measured (`UE_SPEEDUP=NOT_MEASURED`).

| Fixture | Python median ms | Python p95 ms | C++ median ms | C++ p95 ms | C++/Python median ratio | C++ peak WS bytes (process) | Python tracemalloc peak bytes |
|---|---:|---:|---:|---:|---:|---:|---:|
| prism_4_sides | 54.580 | 84.936 | 1.676 | 10.985 | 0.031 | 6,127,616 | 75,126 |
| prism_16_sides | 101.934 | 142.033 | 5.519 | 26.853 | 0.054 | 6,238,208 | 188,138 |
| prism_64_sides | 1295.425 | 1982.698 | 39.722 | 65.841 | 0.031 | 6,512,640 | 653,250 |
| piecewise_regions_16 | 563.381 | 682.483 | 30.791 | 53.524 | 0.055 | 6,537,216 | 226,745 |
| sequential_two_cuts_16 | 104.904 | 137.156 | 6.710 | 32.232 | 0.064 | 6,537,216 | 142,642 |

- Raw values in `Evidence/matter-separation-core-benchmark-raw.json` (30 raw times per fixture Python and C++; all correctness true). These are the measured values from the final verify_all gate run; repeated runs on the shared machine vary (see raw evidence and note below).
- C++ p95 values and Python timings reflect scheduling/noise on shared machine (external agent processes active); medians and raw arrays are reported without hiding tail.
- Full JSON I/O path measured separately (Python encode + driver process startup + stdin/stdout + parse per single request; NOT core-only and not comparable as kernel): median ~164–340 ms across fixtures; recorded in raw evidence.
- No mandatory speedup threshold was set; performance status is `MEASURED` only. C++ peak is process working-set via `GetProcessMemoryInfo`, Python peak is approximate `tracemalloc`; neither is per-operation heap accounting. No GPU/SIMD/threading work.

## 5. Build, evidence, limitations

- `python Tools/verify_all.py` final run: **overall PASS**, all steps PASS including new step `matter_separation_core` (Release build, Debug build, native tests, parity, benchmark); **162 Python tests PASS** (7 new core-port tests + 155 prior preserved); existing C++ tests all still pass; evidence index current 32/historical 32; MCP remains 21 tools (no new runtime/actuator endpoints; `Tests/_mcp_client.py` pressure-energy call timeout raised to 120s only to survive external concurrent agent CPU load, no assertions weakened).
- Evidence: `Evidence/matter-separation-core-port.json` (pins/ancestry, spec/corpus hashes, commands/exit codes, compiler/build details, matrix A-K, parity worst errors, benchmark table, sanitizer, read-only audits, Uniform Patch report); raw benchmark `Evidence/matter-separation-core-benchmark-raw.json`; native logs `Evidence/matter-separation-core-native-tests.txt`, `Evidence/matter-separation-core-debug-tests.txt`, `Evidence/matter-separation-core-build-release.log`.
- Known limitations: reference-only closed convex single-component scope; physical cutting law/work/heat/surface energy/plastic/kerf/chips/dust NOT_MODELED; concave/multi-component explicitly refused (no general mesh backend); sanitizer NOT_RUN; bitwise determinism only same toolchain/config; cross-platform bitwise determinism not claimed; Python/C++ numeric parity is tolerance-based while exact IDs/field semantics are exact; no UE/Game/SAR/production/actuator integration; no new geometry dependency adopted (Manifold/CGAL/OpenVDB/Shewchuk remain candidates only).
- Single next bounded engineering gate proposal (not run): **SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1** — evaluate one bounded optional permissive general-mesh backend predicate/probe (e.g. Manifold/Shewchuk-derived predicate option under license/provenance review; CGAL GPL/commercial not embedded) against this verified convex reference, without production/UE/Game integration. Requires separate owner authorization; not started automatically.
