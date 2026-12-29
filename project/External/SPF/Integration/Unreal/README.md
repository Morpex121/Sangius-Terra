# Unreal Integration Layer

This directory documents the SPF <-> Unreal/Chaos boundary. The independent UE 5.8 plugin source lives at `Unreal/Plugins/SangiusPhysics/`.

Division of responsibility:
- SPF: material data/catalog, physical laws/contracts, material state, thermal energy/enthalpy/phase transitions/composition, future fields, adaptive representation contracts, geometry transforms, state preservation, specialized solvers.
- Unreal/Chaos: native contacts/collisions/friction, supported rigid-body dynamics, native sleep/wake, physics scene, rendering, characters, animation, Niagara, audio.
- Integration layer: unit conversion, geometry/collision publication, physical effect transfer, state sync, representation lifecycle, engine diagnostics.

Authority rule: one authoritative owner per physical state. Never run two independent motion solvers for one body; never create a second material mass/energy source; never rewrite Chaos without proven need.

## Current SPF plugin state (SPF-THERMAL-BRIDGE-1)

- `SangiusPhysicsRuntime`: read-only material catalog loader over canonical `Data/Materials/materials.csv` (relative path resolution; no hardcoded absolute path as runtime contract) plus native `SangiusPhysics::FSangiusThermalBridge` over the canonical staged SPF Core thermal sources.
- **Single physical authority**: `Tools/sync_spf_core_to_ue.py --write` copies exact bytes of canonical Core thermal translation units (`ThermalMaterial`, `MaterialCsv`, `ThermalSnapshot` + headers) into `Private/SangiusCoreStaging/` with SHA-256 manifest; `--check` fails on drift and is run by `Tools/build_ue_plugin.ps1` before UBT. UBT compiles these same translation units inside `SangiusPhysicsRuntime` using the same compiler/CRT/RTTI/exception flags. No thermal formulas are duplicated in UE C++; no static-library ABI/CRT mismatch.
- Bridge API (`Public/SangiusThermalBridge.h`): material lookup + revision, lumped thermal state creation, atomic signed-energy application, read state, snapshot create/serialize/parse/restore/replay, restore+apply continuation, structured status/error codes, energy ledger (signed input, applied, unapplied/rejected, residuals, clamp reason). `SolidFraction` is fusion-progress only; liquid/vapor mixture fractions return `NOT_SUPPORTED` (never fabricated). Partially fused state is distinguishable via `bPartialFusion` + solid fraction independent of legacy phase enum.
- Error handling: invalid/NaN/Inf/overflow inputs, unknown material, stale material revision, checksum mismatch, inconsistent snapshot state and invalid JSON return structured codes; failed apply/restore is atomic and does not publish partially changed state. Each bridge instance owns one isolated session; not thread-safe per instance, independent instances do not share mutable state.
- `SangiusPhysicsEditor`: module skeleton; Sangius Physics Lab UI is not implemented.
- Runtime verification: isolated `Unreal/SangiusPhysicsTest` build + `UnrealEditor-Cmd` nullrhi automation (`SangiusPhysics.Catalog.CanonicalCsvParity`, `SangiusPhysics.ThermalBridge.Parity` 23/23 cases). Evidence: `Evidence/ue-plugin.json`, `Evidence/thermal-bridge-ue.json`, `Evidence/thermal-bridge-parity.json`, `Evidence/ue-automation.json`.
- Not claimed: packaged runtime, PIE/window/RHI visual proof, Blueprint invocation, Chaos/SPH/fields/collision adapter, editor panel, automatic physics actuator. Not linked into the original Sangius Terra project.
