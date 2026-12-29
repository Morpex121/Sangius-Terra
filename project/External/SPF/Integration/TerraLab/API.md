# TerraLab Handoff — Public Native API and Build Policy

**Gate:** `SPF-INTEGRATION-READINESS-1`  
**Baseline:** `7b8a8d79edf616a963dea2d266817f728838c3b2` (Gate C baseline)  
**Status:** public C++17 consumer contract for scoped SPF Core operations. No universal facade coverage claim.

## Supported CMake library target and public headers

- Library target: `spf_core` (static, C++17); public CMake alias `spf::core`; installed/exported target namespace `spf::core` via package `SangiusPhysicsCore` (`find_package(SangiusPhysicsCore CONFIG REQUIRED)`).
- Public header directory: `Core/include/spf/`. All installed headers are public; there are no private includes required by the consumer example (`Integration/TerraLab/consumer/main.cpp` includes only `spf/PublicApi.h`, `spf/StatefulFacade.h`, `spf/SpatialThermal.h`, `spf/RLC.h`).
- Public API/version/ABI constants: `Core/include/spf/PublicApi.h` (`spf::integration::kCoreVersion = "0.1.0"`, `kPublicApiVersion = "1.0.0"`, `kStateSchemaVersion = "spf.state.v1"`, `kAbiPolicy`, `kSnapshotMaxBytes = 65536`, `kJournalMaxEntries = 256`, ownership constants).
- **API/ABI policy:** public headers are source-compatible C++17 contracts. The static library is supported with a compatible compiler/CRT (verified on MSVC 19.51, x64, C++17 Release and Debug). **No cross-toolchain or cross-compiler binary compatibility is promised.** For install/export consumption, use a matching toolchain/CRT/configuration or consume via `add_subdirectory`/documented source mode. Do not treat the static `.lib` as a stable binary ABI across tools/versions.

## Install/export and documented source consumption

Build/install from the repository root (CMake >= 3.20, Visual Studio 18/2026 generator on this host; no network):

```powershell
# configure + build Release/Debug (existing repo helper)
powershell -ExecutionPolicy Bypass -File Tools/build_em_core.ps1 -WithDebug
# install exported package (Release and Debug prefixes; repeat config/prefix as needed)
cmake --install Core/build --config Release --prefix C:/temp/spf-prefix-rel
cmake --install Core/build --config Debug   --prefix C:/temp/spf-prefix-dbg
```

Clean external consumer (installed/exported mode):

```powershell
cmake -S Integration/TerraLab/consumer -B C:/temp/spf-consumer-rel -G "Visual Studio 18 2026" -A x64 -DCMAKE_PREFIX_PATH=C:/temp/spf-prefix-rel
cmake --build C:/temp/spf-consumer-rel --config Release --target spf-terralab-consumer spf-terralab-bench
C:/temp/spf-consumer-rel/Release/spf-terralab-consumer.exe C:/temp/spf-prefix-rel/share/spf/materials.csv
cmake -S Integration/TerraLab/consumer -B C:/temp/spf-consumer-dbg -G "Visual Studio 18 2026" -A x64 -DCMAKE_PREFIX_PATH=C:/temp/spf-prefix-dbg
cmake --build C:/temp/spf-consumer-dbg --config Debug --target spf-terralab-consumer spf-terralab-bench
C:/temp/spf-consumer-dbg/Debug/spf-terralab-consumer.exe C:/temp/spf-prefix-dbg/share/spf/materials.csv
```

Source-tree consumption (no install):

```powershell
cmake -S Integration/TerraLab/consumer -B C:/temp/spf-consumer-src -G "Visual Studio 18 2026" -A x64 -DSPF_SOURCE_DIR=C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework
cmake --build C:/temp/spf-consumer-src --config Release --target spf-terralab-consumer
```

The consumer executable prints API/ABI/schema constants, runs the deterministic minimal vertical-slice example, typed refusals, snapshot/restart and stateless kernel check, and exits 0 only when all 28 checks pass (`CONSUMER_STATUS=PASS`). No Python/CLI subprocess is called on the native critical path.

The optional Manifold matter-separation backend remains **OFF by default**: `SPF_ENABLE_MATTER_SEPARATION_BACKEND=OFF`; no implicit download/network. Default `spf_core` build has no third-party C++ dependencies.

## Stateless kernels vs stateful operations (explicit separation)

**Stateless numeric kernels** (caller owns input protocol buffer and output result; no hidden session state, no journal, no thermal sink unless the protocol explicitly includes a sink):

- `spf::em::SimulateThermalGraph` (`SpatialThermal.h`): bounded control-volume graph, constant-C fixture or existing verified thermal cells; Python reference/journal is separate.
- `spf::em::SimulateRlc` (`RLC.h`): RC/RL/RLC transients; event splits; `SimulateRlc` in the public consumer example is stateless.
- `spf::em::SimulateElectromechanical` (`Electromechanical.h`), `SimulateFiniteStorage` (`FiniteStorage.h`), `SimulateInduction` (`Induction.h`), `SimulateEddyCurrent` (`EddyCurrent.h`), `EvaluateFiniteMagnetField`/`EvaluateFiniteMagnetPair` (`FiniteMagnet.h`), `SimulateMagneticMaterial` (`MagneticMaterials.h`), `SolveDcCircuit` (`Circuits.h`), `ComputeCut`/`ValidateProposal` (`MatterSeparation.h`), thermal catalog/session helpers (`ThermalMaterial.h`, `ThermalSnapshot.h`).

**Stateful transactions** (`StatefulFacade.h`; each session owns its state, a bounded in-process journal (<=256, FIFO eviction), revision/time/SI envelope, prepare/commit/abort semantics and snapshot):

- `spf::em::CoupledE2Session`: finite discharge-only source + translational reluctance E2 slider + existing verified Copper thermal sink; `ThermalCatalogCsv` on `CoupledE2Protocol` allows explicit catalog path; `DeserializeSnapshot(Json, CatalogCsvPath, St)` overload supports non-repo-CWD restore.
- `spf::em::RlcTxSession`: constant-source/topology RC/RL/RLC q/i/flux transaction + Copper sink; same optional `ThermalCatalogCsv` and restore overload.
- `spf::em::MagneticTxSession`: passive play hysteresis memory transaction + Copper sink; same optional `ThermalCatalogCsv` and restore overload.
- `spf::em::ConductionTxSession`: constant-C conduction graph transaction (cells <= 10000, edges <= 10000), snapshot/replay/rollback; no catalog dependency.

**Python-only / reference-only features (clearly labeled, not native critical path):** `Core/python/spf/spatial_thermal.py` `ThermalGraphState` journal/replay/conflict/stale/rollback; `Core/python/spf/stateful_facade.py` `CoupledSession`; CLI/MCP allowlisted experiments; Python reference suites/oracles. Python journal coverage is **not** promoted to native coverage. `VERIFIED_MATERIAL_CONDUCTION_TRANSACTION=NOT_CLAIMED_NATIVE_STATEFUL`; native constant-C conduction only. `PRESCRIBED_EXTERNAL_FIELD_COUPLED_CLOSED=REFUSED_NOT_CLAIMED`. `CHAOS_INERTIA_MISMATCH_SOLVED=NOT_CLAIMED_DOCUMENTED_CONTRACT_ONLY`.

## Ownership, lifetime, threading, allocation and error handling

- **Lifetime/ownership:** all sessions/protocols/result structs are caller-owned C++ values; sessions own `std::vector`/`std::string` state and a `FThermalSession` snapshot; no callbacks, no background threads, no global mutable session state. Results are values (`TxResult`, `EmStatus` code/message); caller must not retain pointers into session internals across mutation (reuse/reassign).
- **Thread affinity:** none imposed; callers may call from any thread but each session is **not thread-safe** if mutated concurrently from multiple threads. Independent session instances do not share mutable state; catalog CSV reads are read-only file reads (caller should ensure the file is not concurrently modified). No locking/atomic publication across external systems; no concurrency guarantee for the same `state_id` across processes.
- **Allocation/error handling:** standard C++ heap containers; allocation failure follows normal C++ exceptions/bad_alloc from STL outside typed refusals; library logical errors return `false` + typed `EmStatus.Code`/`TxResult.StatusCode` and leave session state unchanged on refusal (prepare copies candidate; commit publishes atomically; restore builds temporary `NS` and assigns only on success). Public paths avoid hidden throws for validated protocol/snapshot errors; malformed snapshot fields are refused as typed `REFUSED_SNAPSHOT_INVALID` (corrupt/truncated/unknown/oversized/nonfinite/bounds). No silent energy compensation (`compensation_J=0` on supported ledgers).
- **Catalog dependency:** coupled/RLC/magnetic Copper sink initializes from `ThermalCatalogCsv` (default `"Data/Materials/materials.csv"` relative to CWD; pass an explicit path from installed share `share/spf/materials.csv` or repository path). `DeserializeSnapshot` does not serialize the catalog path; pass the same explicit path via the overload. Conduction transaction has no catalog dependency.
- **Coordinate frames / units:** SPF public API is SI (m, kg, s, A, V, C, Wb, H, Ohm, F, J, W, K; generalized scalar q/v for slider; scalar lumped electrical; cell temperatures for thermal graph). No world-space geometry transform is performed by these sessions. See `UNIT-CONTRACT.md` for UE conversion boundaries.
- **No universal claim:** this target exposes only the supported operations listed by headers/tests/capability matrix; it does not expose a general FEM/CFD/SPH/field solver, arbitrary switching MNA, battery chemistry, prescribed external field closed coupling, verified-material native stateful conduction, or live UE/Game integration.

## Tested consumer operations and typed refusals

`Integration/TerraLab/consumer/main.cpp` (28 PASS checks in Release and Debug) verifies version constants, catalog-path init, coupled step + closed ledger + Copper staging once, replay no double heat, request-id conflict, stale revision, prepare no side effect, commit/stale-prepared refusal, snapshot bounded serialize/restore/restart continuation, truncated/unknown/oversized/corrupt snapshot refusals with unchanged state, negative terminal power refusal unchanged, failed thermal sink atomic rollback, constant-C conduction conservation/snapshot/replay/invalid edge snapshot, and stateless RLC kernel call. It also prints deterministic metrics and snapshot byte count; repeated runs are byte-identical per configuration.

## Compatibility and freezing

- Feature scope is frozen after Gate C; no new physics pack or production integration is authorized by this handoff.
- Exact commits/hashes/evidence links and manifest validation are in `Integration/TerraLab/manifest.json` and `Evidence/spf-integration-readiness-1.json`; independent fresh read-only review is `PENDING` unless separately recorded.
