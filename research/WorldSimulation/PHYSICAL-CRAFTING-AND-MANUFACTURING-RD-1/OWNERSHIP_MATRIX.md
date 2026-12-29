# OWNERSHIP_MATRIX — Gate H (hypothesis verified against baseline source)

Baseline: `7abb51be6d543091abc9835c6a63f0f2b225ccae`. One quantity has exactly one authoritative owner;
other systems hold views/snapshots or proposals. "PROPOSED" means not existing production API.

| Quantity / concern | Proposed authoritative owner | Existing baseline evidence | Status / conflict |
|---|---|---|---|
| Material identity (single catalog id) | SPF/Matter catalog (`UMaterialData` / CSV) | `Data/MaterialData.h`, `docs/data/materials.csv` | Verified; preserve, do not introduce new global MaterialId |
| Composition (species, mass/mole fraction) | SPF/Matter | none in baseline (single MaterialName) | PROPOSED contract; baseline gap |
| Enthalpy, phase, specific heat, melting/boiling | SPF/Matter enthalpy contract | `Materials/MaterialProfile.cpp:120,156,222` | Verified concept; baseline float-based, target SI double ledger |
| Density, elastic/plastic material parameters | SPF/Matter + material catalog | `MaterialProfile.h` | Verified; yield/H law PROPOSED (J2) |
| Plastic strain / damage / internal history variables | SPF/Matter history state (per-body) | only `float PlasticDeformation` | PROPOSED; reuse `MaterialProfile` slot as view, not duplicate authority |
| Structural bonds, interfaces, deformation, fracture | SMS | separate branch `6f23e8ea…`; baseline lacks SMS | Proposed port; E3 fracture OPEN |
| Geometric representation / topology change | Topology transaction (SLICE path in R3) | `Runes/SliceRouter.cpp:399`, `Levels/MaterialLabSliceBody.*`, `ZoneBodyPersistence.cpp:154` | Verified reusable convex slice; general transaction PROPOSED |
| Mass/volume/COM/inertia physical values | Derived from authoritative geometry + material density; ledger held by material state | `MaterialLabSliceBody.cpp:588` geometry volume × rho; `ZoneSaveGame.h` BodyRecords | Conflict risk: geometry is not independent mass authority; single ledger required |
| Body dynamics/contacts | Chaos via `URunePhysicsComponent` / Character | `Runes/RunePhysicsComponent.*`; `Combat/SwordComponent.*` | Verified; Character native branch separate |
| Identity/persistence/save/load | WMS + `ZoneSaveGame` | `World/ZoneSaveGame.h`; `WMS/WmsCopperRuntime.*` | Copper-only WMS active by cvar; general structural provider ABSENT |
| Budget / adaptive representation proposals | ARS/SAR (shadow) + `SimLoadGovernor` | `ARS/ArsContracts.h`; `World/SimLoadGovernor.h` | Verified shadow OFF; coarse production policy PROPOSED |
| Source material/geometry genesis | WGS | branch `4da50c0d…`; baseline read-only harness | Separate branch; not production authority |
| World economy/planning/causal trace | WorldSim | branch `acce7359…` | Not physical matter owner; receives aggregated events only |
| Physical field impacts (heat, force, cut, magic) | Rune System (`URuneCasterComponent` + dispatcher) | `Runes/RuneCasterComponent.cpp:365`; `Casting/CastDispatcher.*` | Verified; must call shared ProcessOperation contract |
| Tool properties / combat damage | Character/SMS consume computed product properties | `Combat/SwordComponent.h:6-24` hardcoded Damage | ABSENT physical tool bridge; do not add hidden damage multipliers |

## Units, frames, ordering, lifetime

- SI double for ledger/contracts (m, kg, s, K, J, Pa, N, kg·m²); UE boundary converts with `Physics/PhysicalUnits.h` (1 cm = 0.01 m; energy boundary scale CmPerM² as coded there). Geometry in slice path currently works in UE cm and converts volume with `1e-6` (`MaterialLabSliceBody.cpp:588`); new contracts must convert at boundary only, never mix.
- Coordinate frame: world frame for persistent state; per-body local frame for geometry parts; COM must be stored explicitly when it moves (angular momentum transfer: L_new = L + r × p for split/merge, with inertia shifted by parallel axis).
- Generation: monotonically increasing uint64 per entity; stale generation rejected. Overflow bound `< 2^63-1` in experimental transaction.
- Event ordering / idempotency: transaction id is the idempotency key; repeated event must not double-spend or double-apply; deterministic topological order for DAG.
- Thread ownership: contracts are single-writer per entity; parallel readers snapshot immutable view; no new global singleton. Transaction commit on game thread (or owner-declared serialized executor); async workers return proposals only.
- Snapshot lifetime: valid until commit/rollback; proposal holds expected generation and immutable input ids; rollback restores exact snapshot.
- Commit order: snapshot → validate → propose → reserve (resources + topology reservation) → atomic state/topology commit → receipt; on any failure rollback, no orphan fragment or half-applied ledger.

## Migration / rollback policy

All new contracts are `PROPOSED`, default OFF, behind future cvars/feature flags; nothing in this package is wired into R3 code.
Rollback = revert the package directory commit; no existing file touched, no save schema changed.
