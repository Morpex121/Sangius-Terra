# FILE_OWNERSHIP — STRUCTURAL-MATTER-NATIVE-1

Basis (preflight): branch `terralab/structural-matter-native-1`, worktree
`C:/Users/Hasee/Desktop/projekt/Game-StructuralMatterNative-1`, base SHA
`7abb51be6d543091abc9835c6a63f0f2b225ccae` (also `codex/central-integration-1`,
`terralab/am-numerical-core-native-1`, `terralab/character-physics-native-1`).
Status at preflight: clean worktree; base not `edf378e7`/`master`.

## Owned new paths (only these are written)

| Path | Reason |
|---|---|
| `Game/Source/Game/SMS/*` | New private SMS local structural kernels, DTOs and test adapter. No existing production caller is modified; nothing is registered/activated. |
| `Game/docs/STRUCTURAL-MATTER-NATIVE-1/*` | Handoff, report, source map, manifest, blockers. |

## Read-only existing components (studied, not edited)

- `Game/Source/Game/Central/SupportLossStand.*`, `Central/TerraR3.h` — existing SMS/stand adapter style.
- `Game/Source/Game/Physics/PhysicalUnits.h` — SI/UE boundary convention (SI inside SMS core).
- `Game/Source/Game/Runes/SliceRouter.*`, `Runes/RunePhysicsComponent.*`,
  `Materials/FractureGC.*` — Chaos/cut/GC ownership; untouched.
- `Game/Source/Game/WMS/*` — durable storage ownership; untouched, structural provider absent.
- `Game/Source/Game/Materials/MaterialProfile.*`, `Runes/WaterSphCore.*`,
  `Runes/RuneShallowWaterSubsystem.*` — AM/SPF-side reads; untouched.
- `Game/Source/Game/Game.Build.cs`, `Game/Game.uproject`, `Config/*`, `Content/*` — untouched.
- RD packages (read-only via git): `Game/docs/STRUCTURAL-MATTER-RD-1` (`f9d4885e`),
  `RD-2` (`cd4ef790`), `RD-3` (`51b708d0`), `SMS-RD1-RD2-REMEDIATION-1` (`0313e4eb`),
  `STRUCTURAL-REFERENCE-RD-1` (`61db3d35`, SPEC V1 `3adc308a`, V2 `ceb71d2e`).

## Explicit boundaries

- No production activation: no subsystem, command, GameMode, dispatcher or cook path calls
  the new code. Only future UE automation tests (compiled under `WITH_DEV_AUTOMATION_TESTS`)
  and a disabled/proposed adapter reference it.
- No second WMS/SPF/AM implementation and no global singleton. All types live in
  `namespace SmsNative` in the new `SMS/` folder; no `using namespace` at file scope.
- If a central header/Build.cs/registry change turns out to be needed, it is left as a
  proposed patch point in `INTEGRATION_HANDOFF.md`, not edited here.
