# SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1

Standalone bounded research gate — **no production integration, no UE/Game/SAR/WMS changes, no actuator, no physical cutting law**.
Date: 2026-12-16. Repository: `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework` (SPF `0.1.0`).
Baseline commit: `6cdaaf00b3ebff4ad679827f9bc5189fed02880d` (verified ancestor at preflight; gate changes are one atomic commit of own files).

## 1. Outcome / candidate statuses

| Field | Value | Scope |
|---|---|---|
| `RESEARCH_EXECUTED` | **PASS** | Real bounded experiments executed for Manifold v4.0.0 and Shewchuk predicates, with independent Fraction/analytic oracles, refusals, negative controls, benchmark and evidence |
| `GEOMETRY_BACKEND_CANDIDATE` | **PASSED_BOUNDED_PROBE** | Bounded closed oriented 2-manifold meshes within declared budgets only; never promotes `GENERAL_MESH_BACKEND` |
| `MATERIAL_TRANSFER_CANDIDATE` | **HOMOGENEOUS_SCOPE_VERIFIED_BOUNDED** | Homogeneous constant material state only, local reference proposal/ledger only; heterogeneous non-convex physical transfer **REFUSED** |
| `CANDIDATE_ACCEPTANCE` | **HOMOGENEOUS_BOUNDED** | Owner ratification still required for any SPF scope/dependency expansion |
| `GENERAL_MESH_BACKEND` | **EXPERIMENTAL** | Preserved unchanged |
| `PHYSICAL_CUTTING_LAW` | **NOT_MODELED** | No cutting work/heat/new-surface energy/kerf/plastic/fracture law |
| `PRODUCTION_INTEGRATION` | **NOT_STARTED_OFF** | Experimental module OFF by default; default Core build offline and untouched |
| `PRODUCTION_SPH_STEPPING` | **OFF** | Preserved |
| `MIXED_RESOLUTION_SUPPORT` | **MIXED_RESOLUTION_UNSUPPORTED** | Preserved |
| `UE_SPEEDUP` | **NOT_MEASURED** | No UE runtime/FPS measurement |
| `ACTUATOR_GRANT` | **NONE_IN_THIS_GATE** | `automatic_actuator=false` |
| `SAR_migration` / `SAR_SCHEMA_MATCH` | **PARTIAL / false** | Pin `433341086bc3736dafd903958c085bda9c60a774` / tag `spf-sar-contract-v2.1` unchanged |

Previous gates preserved separately (not modified by this gate):
- `SPF-MATTER-SEPARATION-1` reference `MATTER_SEPARATION_REFERENCE=VERIFIED`, spec `de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f` unchanged.
- `SPF-MATTER-SEPARATION-CORE-PORT-1` `CORE_PORT=VERIFIED`, spec `951b8282723424ca08c21d166fe783608a458c9a204e4c177646992d26c380e6` and 176-case convex corpus `7e4cf18a4f83eb302381d2d9cfbb54588e3bbbf55855ff756d05eff0a263c495` unchanged; legacy parity re-run PASS.
- `SPF-SAR-CONTRACT-HARDENING-1`, `SPF-SPH-UNIFORM-PATCH-POLICY-1` (`b5b0c3515888ace790be73f46fb12f62e55ceb50`), etc. preserved.

## 2. Predeclared contract and immutability

- Predeclared spec: `Data/Reference/matter_separation_backend_boundary_spec.json`, SHA-256 `09fa74754444a22d6a9f2ec28dc137e650ac430b93d064f9cd9acdf8714328b8`, `created_before_implementation=true`, `change_log=[]` (no post-result tuning).
- Corpus: `Data/Reference/matter_separation_backend_corpus.json`, SHA-256 `1da7292ee4fa8b8914c98bc0b77cc0d33002c213d5b36196f74f40f22358c912`, seed `20261217`, 82 cases = 16 analytic valid + 21 boundary/invalid + 35 seeded valid + 10 seeded malformed/budget/near-degenerate (predeclared minimums >=12 analytic valid, >=12 boundary/invalid, >=40 seeded satisfied; existing 176 convex corpus unchanged).
- Reference/core specs, core corpus, fixed seed, tolerances and refusal policy were not changed after results. Genuine provenance correction recorded below and in evidence without altering the predeclared spec file.

## 3. Technology scout, pinned provenance, licenses, isolation

### 3.1 Manifold (Priority A, optional isolated probe, OFF default)

- Upstream: https://github.com/elalish/manifold — `v4.0.0`, pinned commit `2800e3b453e4c16b4c28530d8cdaa6451d423369`, tree `d0f9067ffb298dfb82011a3a3be3f884946cfabf`.
- Archive: https://github.com/elalish/manifold/archive/refs/tags/v4.0.0.tar.gz, SHA-256 `9de660d74004d2fd0ee13f5c05638069130e3ca9afc4ef75d2089283788ab13e` (40,475,910 bytes).
- License: Apache-2.0; canonical archive/git blob `LICENSE` SHA-256 `c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4` (copy at `Experiments/MatterSeparationBackend/LICENSE-manifold-Apache-2.0.txt`), `AUTHORS` SHA-256 `074a43d4b1626a34a0a14a036d00100524dd463604b2570c4d76c7baa63608f3`.
- Provenance note: exploratory Windows git checkout materialized CRLF text with observed hashes `1eb85f...` (LICENSE) / `9e6e21...` (AUTHORS); those predeclared values remain in the immutable spec. The reproducible fetch/build script verifies canonical archive LF hashes above. [Explicit, logged here and in evidence; no silent rewrite.]
- Transitive provenance / isolation: extracted to temp cache only, no vendored source in repo/default build; CMake options `MANIFOLD_TEST=OFF`, `MANIFOLD_CBIND=OFF`, `MANIFOLD_PYBIND=OFF`, `MANIFOLD_PAR=OFF`, `MANIFOLD_DOWNLOADS=OFF`, `BUILD_SHARED_LIBS=OFF`; no external third-party library linked in this configuration (no TBB/nanobind/Tracy). Default `Core/CMakeLists.txt` and `Tools/build_core.ps1` do not mention/link Manifold and remain offline.
- Build: Release + Debug static `manifold.lib` and separate probe target (`Experiments/MatterSeparationBackend/CMakeLists.txt`, requires external `-DMANIFOLD_SOURCE_DIR` and `-DMANIFOLD_LIBRARY`). Both configs BUILT and smoke PASS. Observed compiler warning (not hidden): upstream header `manifold/math.h:174` C4244 (`uint64_t` to `uint32_t`) under `/W4`, warning count 1 in Release and 1 in Debug; upstream incremental library build warning observation noted. Evidence: `Evidence/matter-separation-backend-manifold-build.json`.
- Probe executable SHA-256 (final verified run): Release `f4c3f2e5263776f5034c5df3dee26185c4a1ee440da406a76a49c8a656311a27`, Debug `4ce34641996f1a140e5fd44119b2cae8b9e7f7ac04d385f08d37372965bc5b18`; Release lib `257d8a25d4b4789016a6d7f664cf993b42db19c60265241948e058a5eba3fbdb` (probe binary hashes vary per relink; source/library hashes are provenance anchors).

### 3.2 Shewchuk robust predicates (Priority B, original 1996 source)

- Source URL: https://www.cs.cmu.edu/afs/cs/project/quake/public/code/predicates.c — 171,536 bytes, SHA-256 `f8662c3f407d1c1c5dcd4dd49ea8b8ddd801a71827d65734206ddc3741792029`.
- Provenance: source header May 18, 1996, placed in public domain by Jonathan Richard Shewchuk (CMU); notice in `Experiments/MatterSeparationBackend/LICENSE-shewchuk-public-domain.txt`. Not vendored; fetched to isolated temp cache by `Tools/build_shewchuk_backend_probe.py` with hash verification.
- Build/FP environment: `clang-cl /TC /O2 /fp:precise /Drandom=rand` (Windows CRT mapping; empty `sys/time.h` shim for unused timing helpers); no fast-math, no FMA-contraction flags; probe confirms IEEE-754, 53-bit double mantissa, `fast_math_macro=false`, `fp_fast_fma_macro=false`, no compile-time FMA, rounding mode 0, `exactinit` called once.
- Probe SHA-256 (final verified run) `24625c2a6fcdb95cd980c1a7ba414844fc3245b2ca44c9bc8d40290f1e1d0ace` (rebuilt executable hash varies per link; source hash is the provenance anchor). Evidence: `Evidence/matter-separation-backend-shewchuk-build.json`.

### 3.3 Comparative / future

- **CGAL**: comparative license review only (GPL/LGPL/commercial depending package; https://www.cgal.org/license.html); no code copied/fetched/linked/embedded; adoption requires owner/legal decision. Status `COMPARATIVE_REVIEW_ONLY_NOT_EMBEDDED`.
- **OpenVDB**: future sparse-volume note only; not installed, not measured, no dependency added.
- No paid SDK, no GPL/LGPL code, no global toolchain/package install, no binary blob copied into repo.

## 4. Architecture / boundary and refusal model

- Convex fast path unchanged: `Core/python/spf/matter_separation.py` and `Core/src/MatterSeparation.cpp` untouched; default build offline/no new dependency.
- Experimental module `Core/python/spf/matter_separation_backend_boundary.py` is pure proposal computation, OFF by default, no authority/actuator. Separate optional probe target under `Experiments/MatterSeparationBackend/`.
- Input model: SI explicit schema/version/units/coordinate system, plane point/unit normal/kerf=0, closed oriented triangle mesh (vertices/faces) within predeclared budgets (max vertices 2000, triangles 4000, components 32, regions 32, output fragments 64, coordinate/extent <= 1e6 m, bounded self-intersection check <=1024 triangles), homogeneous constant state or regions, finite numbers only.
- No convex hull, hole/cavity filling, winding repair, duplicate/degenerate removal, sliver deletion, tolerance-based matter loss; pre-validation rejects malformed input before library call with typed atomic refusal; refusal returns no fragments and leaves parent/ledger unchanged.
- Local mock `LocalReferenceLedger` publishes only validated proposals, idempotent replay returns original entry, altered replay cannot overwrite original; no production ledger/authority.
- Typed refusal taxonomy implemented (spec list plus `REFUSED_UNKNOWN_MATERIAL` internal additive code): `REFUSED_NONFINITE_INPUT`, `REFUSED_OPEN_OR_NONMANIFOLD_MESH`, `REFUSED_INCONSISTENT_ORIENTATION`, `REFUSED_DEGENERATE_FACE`, `REFUSED_DUPLICATE_FACE_OR_VERTEX`, `REFUSED_SELF_INTERSECTION`, `REFUSED_SELF_INTERSECTION_CHECK_BUDGET`, `REFUSED_INPUT_BUDGET_EXCEEDED`, `REFUSED_COMPONENT_COUNT_BUDGET`, `REFUSED_EMPTY_MESH`, `REFUSED_THIN_PART`, `REFUSED_REGION_COVERAGE_GAP_OR_OVERLAP`, `REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN`, `REFUSED_PHYSICAL_TRANSFER_UNPROVEN`, `REFUSED_OVERLAP_OR_GAP_VALIDATION`, `REFUSED_SIDE_OR_CAP_VALIDATION`, etc. `NO_OP_PLANE_OUTSIDE_OR_TANGENT` is explicit non-refusal no-partition outcome.
- Geometry-only path allowed for accepted general/heterogeneous inputs with explicit `physical_status=NOT_TRANSFERRED` and provenance `heterogeneous_region_mapping=GEOMETRY_ONLY_NOT_TRANSFERRED` / `heterogeneous_regions_validated=false` when nonconvex regions unverified.

## 5. Independent oracles, corpus results and probes

- Independent Python exact `fractions.Fraction` / analytic oracles (`Tools/build_matter_separation_backend_corpus.py`) were implemented independently of Manifold and convex solver: exact 2D polygon line split, extrusion moments/inertia, box clipping accumulation, exact new-section area, independent signed-tetrahedron mesh mass properties for general meshes, topology/component/halfspace checks.
- Corpus evaluation (`Evidence/matter-separation-backend-boundary.json`): **82/82 cases PASS** = 53 valid + 29 typed refusals; 0 mismatches; ledger replay 53/53 valid; atomic refusals 29/29 with zero ledger entries and zero fragments; worst error to tolerance ratio **0.0004193** (`boundary_thin_valid_1e-6` mass error 4.19e-13 kg vs 1e-9 tolerance); topology/closure/orientation exact combinatorial; component counts exact match; halfspace/tolerance checks; new surface area vs exact section area within declared tolerances.
- Coverage includes L/U/step/comb/notched/plus concave prisms, through-hole annulus/frame prism, hollow box with internal cavity shell, two disjoint cubes, two disjoint L-prisms (3 fragments on one side), oblique plane exact decomposition, translated/scaled/rotated/retriangulated/sign-flipped metamorphic variants, near-coplanar 1e-12/1e-10, thin valid 1e-6, extreme thin 1e-10, open/nonmanifold/winding/duplicate/degenerate/self-intersecting/overlapping, empty, nonfinite NaN/Inf injection, budget overruns, unknown material, heterogeneous physical refusal and geometry-only variant.
- API probes:
  - `SplitByPlane(normal, offset)` first result = side B (`dot>=offset`), second = side A (`dot<=offset`); `TrimByPlane` volumes match; cube x=0.3 gives 0.7/0.3. Probe mapping converts to SPF side A `d<=0`, side B `d>=0`.
  - Direct open mesh and flipped winding yield `NotManifold` error 2 from library; overlapping closed cubes are accepted by library (input components 2, volume 2), so SPF pre-validation (self-intersection/overlap check) refuses before library call; recorded as boundary limitation.
  - Vertex properties (`numProp=4` with property=x) are float surface channels interpolated to 0.3 at cut vertices; `faceID`/`runOriginalID` are triangle/surface provenance only. Neither encodes volumetric material regions or extensive mass/energy/charge fields; caps may omit/share source faceIDs. Status `PASS_SURFACE_ONLY`.
- Shewchuk probe: 76 cases (60 exact integer random, 8 exact-coplanar/near-coplanar perturbations including exact zero, 8 large-coordinate cancellation cases at 1e8 scale), **0 mismatches** vs exact Fraction sign oracle; `orient3dfast` also 0 mismatches on this bounded set (not claimed general); 8 exact-zero cases. **Scope: exact sign classification only**; not exact intersection/construction/cap/volume/transfer guarantee. Status `PASS_CLASSIFICATION_ONLY`.
- Negative controls (9/9 detected): material swap, component drop, compensating overlap/gap preserving sums, wrong-frame inertia/COM, duplicated energy, wrong temperature, altered replay preserving original, false-success forged status without validated fragments, baseline valid recheck clean.

## 6. Physical transfer barrier (narrow proven scope)

- Geometry-only: all accepted general meshes; physical fields absent (`NOT_TRANSFERRED`).
- Homogeneous constant state candidate only: copies material/phase/density/T/u/optional charge per fragment; independently recomputes volume/mass/COM/full inertia tensor/eigen PSD; checks rigid velocity field `v0 + w0 × (com - parent_com)`, parent mass/first-moment/COM/inertia parallel-axis reconstruction, linear/angular momentum, translational+rotational kinetic energy, internal energy, optional charge, temperature consistency; tolerances inherited unchanged from verified convex reference; `compensation_J=0.0`, `physical_cutting_law=NOT_MODELED`, `new_surface_energy=NOT_MODELED`, `physical_heat=NOT_MODELED`. Validated for all accepted physical corpus cases.
- Heterogeneous non-convex volume-region physical transfer explicitly refused `REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN` (geometry-only may proceed separately with unverified/not-transferred provenance). No region mapping/volume transfer acceptance claimed.
- No actuator/runtime/UE/Game/SAR integration; no ledger authority beyond local mock.

## 7. Benchmark (fresh raw measurements)

Protocol: 5 warmup + 30 repeats per fixture; raw wall-clock ms per call, median/p95/max/min; correctness checked each measured call; single-threaded (`MANIFOLD_PAR=OFF`); external agents observed loading CPU (benchmark loaded host, values factual not performance acceptance). Raw JSON: `Evidence/matter-separation-backend-benchmark-raw.json` (SHA-256 `a84ec55f6318cb5f1cf0287546e271054d06db2ccb4787854909a1af57734e39` in final verified run; raw values vary run-to-run with host load, full raw arrays in JSON).

Stage separation:
- Legacy C++ convex core (`Core/bin/spf-matter-separation-driver.exe` bench mode, in-process `std::chrono::steady_clock`, includes convex core validation) for all predeclared fixtures.
- Manifold C++ probe `split_core_ms` (`SplitByPlane` + forced volume evaluation only, no SPF validation/transfer) for candidate convex/general fixtures.
- Python backend end-to-end geometry-only and full homogeneous transfer (includes process spawn/protocol parse/validation/transfer; not kernel-only).
- Process/JSON startup measured separately (empty probe process median ~8.59 ms, p95 23.2 ms in final run).
- Memory: Windows peak working set via `GetProcessMemoryInfo` for both legacy driver/probe (WS vs WS); Python `tracemalloc` approximate separately, no cross-metric ratio.

Summary (median ms, full stats/raw in JSON):

| Fixture | Legacy C++ core median | Manifold C++ split core median | Python end-to-end geometry median | Python full physical median |
|---|---:|---:|---:|---:|
| prism_4_sides | 1.9181 | 0.4097 | — (convex Python arrays in raw JSON) | — |
| prism_16_sides | 6.5572 | 0.8289 | — | — |
| prism_64_sides | 32.3191 | 2.8618 | — | — |
| piecewise_regions_16 | 22.3205 | n/a (heterogeneous regions) | 77.6749 (geometry-only; p95 291.33 under host load) | refused `REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN` |
| sequential_two_cuts_16 | 8.0033 | n/a (legacy sequential workload; candidate API single split only) | — | — |
| L_prism (general) | n/a | 0.4147 | 157.48 (first-run outlier) | 120.43 |
| U_prism (general) | n/a | 0.4717 | 128.83 | 22.71 |
| annulus_hole_prism | n/a | 0.4990 | 22.27 | 21.94 |
| hollow_box_cavity | n/a | 0.5708 | 18.11 | 19.59 |
| multi_component_two_L | n/a | 0.2651 | 18.82 | 19.97 |
| comb_prism | n/a | 0.5082 | 26.79 | 23.13 |

Scaling (median ms, Manifold C++ split core / Python geometry): comb teeth 2/4/8/16: vertices 24/40/72/136, triangles 44/76/140/268, `0.3913/0.5432/1.0735/1.7836` vs `22.51/34.09/354.37/239.59`; components 1/2/4/8: `0.1925/0.4814/0.5742/1.0564` vs `12.32/16.91/22.99/40.41`.
Legacy vs Manifold convex stages are not identical (legacy includes core validation; Manifold split core alone); no speedup threshold, no UE/FPS claim; `UE_SPEEDUP=NOT_MEASURED`.

## 8. Builds, warnings, sanitizers

- Manifold optional probe Release + Debug: BUILT, smoke PASS (cube 0.7/0.3; Debug probe SHA-256 `976414...`). Warning: upstream `manifold/math.h:174` C4244 observed once in Release and once in Debug probe compilation; recorded not hidden; upstream build warning count observed 0 incremental (note in evidence).
- Shewchuk optional probe: clang-cl `/TC /O2 /fp:precise` build PASS, environment verification PASS.
- Existing Core build unaffected; default build offline without new dependencies; `git diff` of `Core/CMakeLists.txt`, `Tools/build_core.ps1`, `Core/src/ThermalMaterial.cpp` vs baseline empty at gate run.
- Sanitizers:
  - **ASan**: **PASS** on isolated Shewchuk `predicates.c` + `orient3d` probe smoke (valid + exact-zero + near-coplanar inputs) using `clang-cl /MD /O1 -fsanitize=address` and runtime DLL `clang_rt.asan_dynamic-x86_64.dll` added to PATH. Scope limited: upstream Manifold static lib (MSVC without ASan) and Python harness are **not ASan-instrumented**; malformed seeded probes are not sanitizer/exhaustive fuzzing coverage.
  - **UBSan**: **NOT_RUN** (not PASS). Attempt: clang-cl 23 compiled with `-fsanitize=undefined` but standalone Windows runtime failed to link (`clang_rt.ubsan_standalone-x86_64.lib` missing COE/dbghelp support symbols in this environment, error recorded in evidence). Never claimed PASS.

## 9. Acceptance matrix A–J

| ID | Status | Evidence / note |
|---|---|---|
| A_baseline_preserved | PASS | reference/core spec hashes, 176 corpus hash, SPF-SAR pin/tag unchanged; legacy convex parity re-run PASS; default build diff untouched |
| B_license_provenance_offline_isolation | PASS | pinned Manifold tag/commit/tree/archive/LICENSE/AUTHORS verified; Apache-2.0 license copy/NOTICE; Shewchuk public-domain source/hash; optional isolated temp build; default offline; CGAL not copied; Game/SAR/WMS read-only audit observed unchanged by SPF (`Game` dirty from external work, `SAR` head `20b3162c...`, WMS absent; never modified by SPF) |
| C_analytic_geometry_oracles | PASS | 16 analytic valid (>=12) + 35 seeded valid + 10 seeded malformed + 21 boundary/invalid; independent Fraction/analytic oracles; closed/oriented output, halfspace, exact component count, cap/new-surface area, coverage volume/COM/inertia 0 mismatches (worst ratio 0.000419) |
| D_near_degenerate_predicates_invalid_fail_closed | PASS | all boundary/invalid typed atomic refusals; no silent repair; Shewchuk orient3d 76/76 exact sign vs Fraction near-coplanar/zero/cancellation; construction not claimed exact |
| E_physical_transfer_barrier | PASS | homogeneous scope local transfer/M/COM/inertia PSD/parallel-axis/rigid P/L/K/internal/charge/T verified within declared tolerances; heterogeneous non-convex physical refused; geometry-only allowed separately; compensation_J=0; cutting law NOT_MODELED |
| F_sequential_replay_atomicity_negative_controls | PASS | local ledger validation-before-publication, refusal leaves zero entries/fragments, idempotent replay and altered-replay preservation, 9/9 negative controls detected |
| G_metamorphic_seeded_determinism | PASS | fixed seed 20261217; translation/scale/90° rotation/permutation/retriangulation/sign flip; same-toolchain repeat deterministic; cross-platform bitwise not claimed |
| H_performance_fair | PASS | 5 warmup+30 repeats raw median/p95/max; stages separated; legacy vs candidate convex and general mesh; WS-vs-WS memory, Python separate; process startup separate; raw JSON; no UE/FPS/speedup claim |
| I_native_build_sanitizers | PASS | optional probes Release+Debug build/warnings recorded; ASan PASS on isolated Shewchuk probe only; UBSan NOT_RUN with reason, never false PASS; default Core build untouched |
| J_boundaries_regression | PASS | full verify_all step `matter_separation_backend` PASS; existing C++/Python tests/parity preserved; no Game/SAR/WMS/UE/generator/runtime/actuator changes; one atomic own-file commit |

## 10. Commands executed (reproducible)

```
python -X utf8 Tools/build_matter_separation_backend_corpus.py
python -X utf8 Tools/build_manifold_backend_probe.py --out Evidence/matter-separation-backend-manifold-build.json
python -X utf8 Tools/build_shewchuk_backend_probe.py --out Evidence/matter-separation-backend-shewchuk-build.json
python -X utf8 Tools/run_matter_separation_backend_gate.py --json-out Evidence/matter-separation-backend-boundary.json
python -X utf8 -m unittest Tests.test_matter_separation_backend_boundary -v
python -X utf8 Tools/verify_all.py
```
Optional probes build only to temp cache (`C:/Users/Hasee/AppData/Local/Temp/opencode/...`) and require local cache/network; absence yields explicit `BLOCKED_UPSTREAM_UNAVAILABLE`/NOT_RUN, never a fake PASS. Default SPF build does not invoke them.

## 11. Key artifacts / hashes (at gate run)

- `Data/Reference/matter_separation_backend_boundary_spec.json` `09fa74754444a22d6a9f2ec28dc137e650ac430b93d064f9cd9acdf8714328b8`
- `Data/Reference/matter_separation_backend_corpus.json` `1da7292ee4fa8b8914c98bc0b77cc0d33002c213d5b36196f74f40f22358c912`
- `Core/python/spf/matter_separation_backend_boundary.py` `451eda689a625e39ba5bd86b4dd8d21ae109d49c0b00ecc384e7d5c8c52e2e3d`
- `Experiments/MatterSeparationBackend/manifold_probe.cpp` `3478cf167261ad963a4e478f32792b4c8659d9e082cba85b6e04a5971583a932`; `CMakeLists.txt` `f117f43ef47b06d48179a4c84adb89951f7b9eb5e0a40586d7aa2d8318e10377`
- `Experiments/MatterSeparationBackend/shewchuk_predicate_probe.cpp` `903050566d7f5349b7d0343ba886d1685bdedd4ac626326132808d3b983a12f4`
- `Experiments/MatterSeparationBackend/PROVENANCE.md` `4d534fc507a27a074c2da4cbf405a5cdce8fd2466626b0d9d8275ec278bc32de` (may change only if provenance doc edited later; evidence records current hash at run)
- `Tools/build_matter_separation_backend_corpus.py` `6ef86aa49b998bdd209a527d7e64ec3ae821a3c9710a36a93bc9b33aafeef10b`
- `Evidence/matter-separation-backend-benchmark-raw.json` `a84ec55f6318cb5f1cf0287546e271054d06db2ccb4787854909a1af57734e39`
- `Evidence/matter-separation-backend-boundary.json` records its own current hashes/commands/matrix/checks (final verified run `2026-12-16T02:09:45Z`; `verify_all.py` overall PASS, 170 Python tests PASS, step `matter_separation_backend` PASS).

## 12. Open risks and limitations

- Owner ratification and dependency/license/network/cache lifecycle decision required before any optional general-mesh backend adoption; `GENERAL_MESH_BACKEND` remains EXPERIMENTAL.
- Heterogeneous non-convex volume-region physical transfer remains unproven and explicitly refused; geometry-only is not physical material transfer.
- Manifold vertex properties/faceID/runOriginalID are surface/triangle provenance, not volumetric regions; overlapping closed components accepted directly by library require SPF pre-validation (bounded self-intersection pre-check <=1024 triangles) and arbitrary near-degenerate intersections robustness is not exhaustively proven; Shewchuk predicate only sign-classifies orient3d, not construction/caps/volume.
- Sanitizer coverage partial: ASan only isolated Shewchuk probe smoke; UBSan NOT_RUN with reason; Manifold/Python harness not instrumented; malformed probes not exhaustive fuzzing.
- Benchmark is host-load-affected, stage-incomparable in part, no mandatory speedup/UE/FPS claim; same-toolchain determinism only.
- No concurrency/thread-safety/crash-consistency test; sequential local probe only; no production/UE/Game/SAR/WMS changes or actuator.

## 13. Single next gate proposal (not started automatically)

`SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1` — requires explicit owner authorization. Decide whether to adopt an optional opt-in backend contract/build target limited to the proven bounded geometry + homogeneous constant-state scope (provenance/license/NOTICE, offline default build, isolated fetch cache, convex fast path unchanged, heterogeneous non-convex physical transfer still refused, `GENERAL_MESH_BACKEND` not auto-promoted, no UE/Game/SAR/production integration). Otherwise stop at bounded research evidence. No other gate is proposed.
