# src/cpp — isolated experimental C++ (Gate H)

Status: `NATIVE_SOURCE_CANDIDATE_UNVERIFIED`, `BUILD=NOT_RUN`,
`TEST_EXECUTION_CPP=NOT_RUN`. Nothing here is compiled, linked, or referenced by
`Game/Source/**`, `Game.Build.cs`, `Config`, `Content` or `Game.uproject`.

Scope implemented (real functions, fixed-capacity arrays, no `std::`, no exceptions):
- `MatterSeparationTypes.h` — SI DTOs, stable IDs, explicit ledger, synthetic layer DTO.
- `MatterSeparationTopology.{h,cpp}` — scoped convex polyhedron plane split,
  closed-oriented check (directed edge pairing), exact mass/centroid/inertia integral,
  rigid+thermal state transfer, snapshot→plan→validate→commit/rollback transaction.
  Unsupported geometry (open/non-convex/non-manifold/out-of-capacity) fails closed.
- `MatterSeparationFunctionalGraph.{h,cpp}` — typed functional graph (support/signal/
  resource/actuator), BFS reachability oracle, actuator availability; state never
  auto-heals; necromantic source is only a powered source, it does not restore support.
- `MatterSeparationSoftMaterial.{h,cpp}` — compressible Neo-Hookean + HGO fiber energy
  and analytic PK1, layered synthetic composite with fractional weights.
- `MatterSeparationTests.cpp` — standalone research tests (guarded `main`); NOT executed.

Not implemented here: GPU/HLSL (no justified benefit shown before a build/runtime test;
GPU NOT_MEASURED), general non-convex/self-intersecting topology, WMS persistence
C++ (Python F10 proven at CPU level; production WMS provider absent).
