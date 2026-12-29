# SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1

**Verdict: `BACKEND_HOMOGENEOUS_ADOPTION_READY_LOCAL`** — bounded opt-in adoption readiness in SPF only; **owner scope ratification pending**, no production activation.
Preserved: `GENERAL_MESH_BACKEND=EXPERIMENTAL`, `PHYSICAL_CUTTING_LAW=NOT_MODELED`, `PRODUCTION_INTEGRATION=NOT_STARTED_OFF`, `PRODUCTION_SPH_STEPPING=OFF`, `MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED`, `UE_SPEEDUP=NOT_MEASURED`, `ACTUATOR_GRANT=NONE_IN_THIS_GATE`, `automatic_actuator=false`, `SAR_SCHEMA_MATCH=false`, `SAR_migration=PARTIAL`, `runtime_integration=false`.
Dependency A (`SPF-SAR-CONTRACT-NORMATIVE-REMEDIATION-2`) is **BLOCKED_OWNER_DECISION**; B ran independently with no v2.1/SAR normative edits.

## 1. Baseline / parentage / predeclared spec

- Baseline/HEAD at B start: `24e374c61c820c9981347816f2cad64aa5a8f73e` (A blocked commit; descendant of prior `1ab0891f5d283de2558ee5433e92333a82b0bde7` and ancestor `6cdaaf00b3ebff4ad679827f9bc5189fed02880d`).
- Predeclared spec: `Data/Reference/matter_separation_backend_homogeneous_adoption_spec.json`, SHA-256 `2fa7c2f55d9c26a9ffb08f6ecaba324d63c51f50626b2f397e0ec866bc3c79fd`, `created_before_implementation=true`, `change_log=[]`.
- Immutable preserved: reference spec `de0cb1f7...`, core port spec `951b8282...`, convex 176 corpus `7e4cf18a...`, boundary spec `09fa7475...`, 82 corpus `1da7292e...` (53 valid + 29 refusals), convex fast-path source files unchanged vs prior gate (`Core/include/spf/MatterSeparation.h`, `Core/src/MatterSeparation.cpp`, `Core/python/spf/matter_separation.py`, `Tools/build_core.ps1`). Core `CMakeLists.txt` has only additive OFF-by-default optional target block.
- Neighbor audit read-only: Game (`9058f15d...`, dirty external), SAR (`20b3162c...`, clean observed) and WMS (absent) observed before/after; SPF did not modify them.

## 2. Dependency provenance / optional build contract

- Manifold v4.0.0 pinned commit `2800e3b453e4c16b4c28530d8cdaa6451d423369`, archive SHA-256 `9de660d74004d2fd0ee13f5c05638069130e3ca9afc4ef75d2089283788ab13e`, Apache-2.0 canonical LICENSE `c71d239d...` / AUTHORS `074a43d4...`; verified local cache only, no network, no vendored source, no global install, no CGAL. Shewchuk predicate source SHA `f8662c3f...` remains classification-only and unchanged.
- Optional Core CMake option **`SPF_ENABLE_MATTER_SEPARATION_BACKEND` default OFF**; variables `SPF_MATTER_BACKEND_MANIFOLD_SOURCE_DIR` / `SPF_MATTER_BACKEND_MANIFOLD_LIBRARY` explicit. Default fresh offline configure/build without dependency cache PASS; optional target absent when OFF.
- Optional ON missing deps -> clear configure failure (`requires explicit ... no implicit network`), invalid paths -> clear `invalid/missing` failure, no build/no mutation. Verified pinned cache -> Release and Debug build static library `spf_matter_separation_backend`, CLI driver `spf-matter-separation-backend-driver`, native tests `spf_matter_separation_backend_tests` (25/25 PASS Release+Debug, driver smoke PASS). Observed warning count 1 Release + 1 Debug = upstream `manifold/math.h:174` C4244 only; local checked conversions eliminated local C4244/C4267.
- Evidence: `Evidence/matter-separation-backend-adoption-build.json` (final verified run SHA-256 `ab367776...`; driver Release SHA-256 `6340b843...`, Debug `84ea8d24...`; see evidence for lib hashes).

## 3. Public C++ interface and boundary separation

- Public standalone C++17 header `Core/include/spf/MatterSeparationBackend.h`: `RequestedScope` (`GeometryOnly`, `HomogeneousConstantPhysical`, `HeterogeneousNonConvexPhysical`), `RefusalCode` taxonomy, `BackendBudgets`, metadata/provenance constants (`kBackendId`, `kDependencyCommit`, `kDependencyLicense`, `kPhysicalCuttingLaw`, `kCompensationJ`, `kAutomaticActuator`, `kUeSpeedup`), `SplitClosedMeshByPlane`.
- Implementation `Core/src/MatterSeparationBackend.cpp` isolates Manifold headers to one TU; validates budgets/finite/plane, rejects heterogeneous physical with `REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN`, builds MeshGL64, checks Status, SplitByPlane/TrimByPlane, component/output budgets, returns structured side meshes/surface provenance; exceptions become typed library errors. Geometry adapter only; homogeneous physical transfer/validation remains SPF boundary layer `Core/python/spf/matter_separation_backend_boundary.py` with independent signed-tetra/Fraction oracles and explicit `physical_status=NOT_TRANSFERRED` for geometry-only. No hidden convex hull/repair/cavity fill/sliver deletion; no actuator/world mutation; no CLI/MCP tool expansion (21 tools preserved).
- Python boundary now exposes `backend_capabilities()` metadata/refusals/budgets; LocalReferenceLedger stores deterministic payload fingerprint (exact replay idempotent; changed payload returns `conflict=True`, `committed=False`, `reason=ID_CONFLICT_CHANGED_PAYLOAD`, preserves original entry). Driver protocol compatible with prior probe protocol for integrated adoption path.

## 4. B0 remediation issue ledger (BEFORE / AFTER)

Evidence: `Evidence/matter-separation-backend-adoption-issues.json` (6 issues).

| ID | Issue / severity | BEFORE reproduced | FIX / AFTER tests | Remaining limitation |
|---|---|---|---|---|
| B-ISSUE-01 | Sanitizer gaps (HIGH quality gap) | Prior ASan PASS isolated Shewchuk smoke only; backend UBSan NOT_RUN; core port sanitizer NOT_RUN | **ASan PASS** for `Core/src/MatterSeparation.cpp + driver + tests` and optional Manifold pinned source (24 TUs compiled with ASan) + adapter + driver + tests; **UBSan-trap PASS** both targets; native tests/driver smoke/malformed probes PASS. Exact commands/toolchain in `Evidence/matter-separation-backend-sanitizers.json` | Bounded probes/TUs only; not exhaustive fuzzing, not thermal/UE/other core TUs, not coverage %/production safety; trap mode aborts on UB (no recoverable UBSan report stream) |
| B-ISSUE-02 | Upstream C4244 `manifold/math.h:174` (LOW analyzed) | Prior probe warnings 1 Release/1 Debug | Analyzed line: inline `acos` bit decomposition `uint64_t xx; hx=xx>>32; lx=xx` where `lx` is uint32 low-word extraction; supported geometry path does not call acos helper directly; local `CheckedInt/ToU64` remove local narrowing warnings; upstream warning remains visible (no suppression/patch) | Upstream header remains unchanged; risk analyzed low; block if future path demonstrates correctness impact |
| B-ISSUE-03 | Core benchmark memory metric inconsistency (MEDIUM evidence) | Single driver process ran all 5 fixtures; pre-B peak WS cumulative/repeated (`6127616, 6270976, 6537216, 6537216, 6537216`; snapshot `Evidence/matter-separation-core-benchmark-raw-pre-B.json` SHA `d082ee66...`) | Fixed `Tools/matter_separation_core_benchmark.py`: fresh isolated driver process per fixture; new per-fixture peaks distinct (`4669440, 4894720, 5554176, 5197824, 4919296`); historical raw preserved in git/pre-B snapshot, not retroactively rewritten | Process peak WS not per-operation heap; Python tracemalloc separate |
| B-ISSUE-04 | Lack of actual optional integrated build path (HIGH adoption blocker) | Prior gate only temp probe CMake executable | Core OFF-by-default option + public library/driver/native tests; offline default fresh PASS; missing/invalid deps clear fail; pinned cache Release+Debug built/tests/smoke PASS | Optional adapter geometry-only scope; physical transfer in SPF boundary; owner ratification pending; cache required explicitly |
| B-ISSUE-05 | Adapter boundary test/replay coverage gap (MEDIUM) | Only prior 82 corpus/9 controls on probe; no integrated-driver corpus/seeded transformations/rotation/cavity/repeated/unavailable/output-failure/conflict checks | Integrated driver 82/82 PASS (53 valid/29 refusals, 0 mismatches); old probe 82/82 and 9/9 controls PASS; +12 seed `20261219` metamorphic cases; rotation/shifted origin/cavity/repeated/reversed; hetero refusal; invalid topology/unavailable/budget/output-validation injection/malformed protocol; ledger conflict/exact replay; deterministic repeat | Heterogeneous non-convex physical remains refused; geometry-only no state transfer; general mesh backend EXPERIMENTAL |
| B-ISSUE-06 | Valid 64-sided prism false self-intersection refusal (MEDIUM backend defect) | Manifold raw split valid but boundary `REFUSED_SELF_INTERSECTION` on second-side coplanar cap triangles; fixed `abs(det)<=1e-18` confused roundoff (~1e-17) for crossing | Relative determinant scale `abs(det)<=1e-12*norm(d)*norm(e1)*norm(e2)` skips coplanar/parallel pairs; `prism_64` geometry/physical PASS; overlap/self-intersection corpus refusal preserved; 82 corpus still passes | Bounded non-coplanar detector <=1024 triangles; not exhaustive coplanar-overlap detector; arbitrary near-degenerate construction not claimed |

## 5. Physical/geometry validation summary

- Integrated driver: 82/82 corpus PASS (53 valid + 29 typed refusals), ledger replay 53/53, atomic refusals 29/29, 0 mismatches, worst error/tolerance ratio `0.000419`; original old-probe gate re-run PASS (82 cases, 9/9 negative controls detected).
- New seeded integration seed `20261219`: 12 metamorphic cases (translation/scale/90° rotation/reversed plane) checked against transformed exact Fraction/analytic expectations, COM/inertia/mass/volume/component counts within unchanged tolerances.
- Rotation/shifted origin/cavity/repeated split/reversed plane validated with independent physical checker; homogeneous transfer only; `compensation_J=0`, cutting law `NOT_MODELED`; heterogeneous non-convex physical `REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN`; geometry-only distinct `physical_status=NOT_TRANSFERRED` with unverified-region provenance.
- Refusals/atomicity: invalid topology, unavailable dependency, output budget, injected output validation failure, malformed protocol all fail closed; no fragments/ledger entries/input mutation.
- C++ optional native tests: 25/25 pass (metadata, cube sign mapping, reversed plane, repeated split, shifted origin, props/faceIDs, multi-component, invalid/budget/nonfinite/hetero/empty refusals).

## 6. Benchmark (raw, staged, same-metric memory)

Protocol: 5 warmup + 30 repeats per fixture, raw values+median/p95/p99/max/min, correctness checked each repeat. Raw JSON: `Evidence/matter-separation-backend-adoption-benchmark-raw.json` (SHA-256 `546ad58a...` in final verified run; see evidence).

General mesh integrated adoption path (median ms; raw arrays in JSON):

| Fixture | C++ driver split core | Boundary geometry e2e | Boundary homogeneous physical e2e | Validation-only input+mass props | Python tracemalloc approx bytes |
|---|---:|---:|---:|---:|---:|
| L_prism | 0.1586 | 8.74 | 8.79 | 0.756 | 430521 |
| U_prism | 0.1859 | 10.09 | 10.60 | 1.1332 | 434201 |
| annulus_hole_prism | 0.2109 | 10.96 | 11.69 | 1.5955 | 435194 |
| hollow_box_cavity | 0.2576 | 13.60 | 13.26 | 0.7309 | 432952 |
| multi_component_two_L | 0.1725 | 10.68 | 11.16 | 1.5721 | 440163 |
| comb_prism | 0.2176 | 12.48 | 12.95 | 2.585 | 441251 |

Convex stage-separated factual comparison (legacy convex core-only includes convex validation/clipping; integrated C++ split core Manifold-only; not an acceptance speedup): fixture pre-B/post medians and ratios: prism_4 `1.738 -> 0.6754` ratio 0.389; prism_16 `5.6231 -> 2.3254` 0.414; prism_64 `24.0265 -> 9.9814` 0.415; piecewise_16 `12.2961 -> 7.6693` 0.624; sequential_two_cuts_16 `3.812 -> 2.769` 0.726. Predeclared criterion: median ratio <=1.5 per fixture -> **`PASS_NONREGRESSION`** (also convex fast-path source hashes unchanged, 176 parity 0 mismatches, native 72/72 Release+Debug). Process/JSON I/O startup separate: median 4.94 ms, p95 5.33 ms, max 5.39 ms. Memory like-for-like C++ per-process WS: legacy post-fix per-fixture peaks `4669440, 4894720, 5554176, 5197824, 4919296`; integrated isolated driver peaks `3948544, 4001792, 4227072, 4005888, 3981312` bytes; Python tracemalloc reported separately, no cross-metric ratio. No arbitrary general-mesh speedup or UE/FPS claim; `UE_SPEEDUP=NOT_MEASURED`; host contention/load noted, no scheduler added.

## 7. Sanitizers / builds

Evidence: `Evidence/matter-separation-backend-sanitizers.json` (SHA-256 `33ac29ac...` in final verified run).
- ASan: compiler clang-cl, `/MD /EHsc /std:c++17 /O1 /fp:precise -fsanitize=address`, runtime `clang_rt.asan_dynamic-x86_64.dll`:
  - **PASS** `core_matter_separation_asan`: `Core/src/MatterSeparation.cpp` + core driver + native tests (72/72) + driver cut smoke.
  - **PASS** `optional_backend_manifold_asan`: Manifold v4.0.0 24 `src/*.cpp` compiled instrumented from pinned temp source + `MatterSeparationBackend.cpp` + optional driver + native tests (25/25) + cube smoke + bounded malformed probes. All translation units instrumented together; generated `version.h` from pinned template 4.0.0; no source patch.
- UBSan-trap: `-fsanitize=undefined -fsanitize-trap=undefined` (trap mode, no standalone runtime library):
  - **PASS** `core_matter_separation_ubsan_trap` + **PASS** `optional_backend_manifold_ubsan_trap` same targets/tests/smoke. Trap mode aborts on UB; no recoverable UBSan diagnostic stream; not claimed equivalent to recoverable UBSan runtime reporting.
- Prior isolated Shewchuk ASan smoke is not inherited; superseded for backend/core scope by instrumented targets above. Malformed protocol probes are bounded regression probes, not exhaustive fuzzing; no coverage percentage/production safety claim.
- Optional Release+Debug compiler warnings: upstream `manifold/math.h:174` C4244 visible (1 per config); no hidden suppression/upstream patch. Local adapter conversions are checked/eliminated local narrowing warnings.

## 8. Acceptance matrix A–J

All **PASS** in `Evidence/matter-separation-backend-homogeneous-adoption.json`:
A baseline/pins (A blocked recorded, immutable specs/corpora, legacy core gate 72/72 Release+Debug, 176 parity 0 mismatch, 10 controls, old backend 82/9 controls);
B optional build/license/provenance (OFF default offline fresh, missing/invalid failure, pinned cache Release+Debug, public C++ interface/library/driver/tests);
C dispatch/budgets/metadata (typed refusals, budgets, capabilities, no CLI/MCP expansion);
D geometry invariants (integrated 82 corpus + seeded 12 + exact/analytic/topology oracles);
E physical homogeneous barrier (mass/COM/inertia PSD/parallel-axis/rigid P/L/K/internal/charge/T; rotation/shifted origin/cavity/repeated/reversed; hetero refused; geometry-only distinct; compensation 0; cutting law NOT_MODELED);
F refusals/atomicity/replay (invalid topology/unavailable/budget/output failure injection/malformed; ledger exact replay vs changed-payload conflict; no mutation);
G determinism/seeded regression (seed 20261217 corpus + seed 20261219 12 cases; same-toolchain repeat; no cross-platform bitwise claim);
H performance/memory (raw 5+30 staged, per-fixture WS same metric C++, Python separate, convex nonregression PASS);
I native/sanitizer remediation (issue ledger 6 items, ASan/UBSan-trap targets PASS, C4244 analyzed, historical memory metric fixed with labeled new evidence);
J neighbor isolation/full verify (read-only audit, full verify_all run separately below, one atomic B commit).

## 9. Commands / artifacts / hashes

```
python -X utf8 Tools/build_matter_separation_backend_optional.py --out Evidence/matter-separation-backend-adoption-build.json
python -X utf8 Tools/run_matter_separation_backend_sanitizers.py --out Evidence/matter-separation-backend-sanitizers.json
python -X utf8 Tools/matter_separation_backend_adoption_benchmark.py --out Evidence/matter-separation-backend-adoption-benchmark-raw.json
python -X utf8 Tools/run_matter_separation_backend_adoption_gate.py --out Evidence/matter-separation-backend-homogeneous-adoption.json
python -X utf8 Tools/verify_all.py
```
Artifacts/hashes in final verified run: adoption spec `2fa7c2f5...`, header `cd5bcc95...`, backend cpp `b82b8eeb...`, driver cpp `26dcb791...`, cpp tests `a136e64a...`, core CMake `39d7d1f5...`, Python boundary `c23709a7...`, issue ledger `839ed641...`, adoption benchmark raw `546ad58a...`, build evidence `ab367776...`, sanitizer evidence `33ac29ac...`. Report evidence paths: `Evidence/matter-separation-backend-homogeneous-adoption.json`, `Evidence/matter-separation-backend-adoption-issues.json`, `Evidence/matter-separation-backend-adoption-benchmark-raw.json`, `Evidence/matter-separation-backend-adoption-build.json`, `Evidence/matter-separation-backend-sanitizers.json`.

## 10. Remaining limitations / open risks / next gate

- Scope remains bounded: closed oriented valid general triangle meshes within budgets; homogeneous constant-state physical transfer only; heterogeneous non-convex physical transfer refused; geometry-only not physical transfer; no arbitrary fracture/repair/hull/cavity fill/sliver deletion.
- Optional C++ adapter is geometry split adapter only; physical transfer/provenance remains SPF boundary layer; optional dependency requires verified local cache (no implicit network); owner scope ratification/adoption decision pending; no production activation/UE/Game/SAR integration.
- Sanitizers cover stated TUs/targets with bounded probes, not exhaustive fuzzing/coverage percentage; UBSan trap mode no recoverable diagnostic stream; upstream C4244 remains visible/unpatched; bounded non-coplanar self-intersection detector not exhaustive for coplanar overlapping faces; process WS not per-heap; no cross-platform bitwise determinism; host load noise reported; no hard cancellation promise for in-process Manifold.
- One next proposed bounded gate (not started automatically): **`SPF-MATTER-SEPARATION-BACKEND-OWNER-SCOPE-RATIFICATION-1`** — owner ratification of optional homogeneous backend scope/adoption readiness (provenance/license/cache/OFF-default build) before any runtime/UE integration. Do not execute beyond A+B in this task.
