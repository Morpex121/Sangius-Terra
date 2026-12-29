# Rollback — frozen AM-SPH candidate

Verdict `AM_SPH_FROZEN_FOR_CENTRAL_INTEGRATION_WITH_OPEN_BLOCKERS`. Approved candidate
`377004545ea54cff1089f810b3b72f3162b5c713`; evidence `309547a2caaa01a210ac3a8f41757da8e7ddf495`;
immutable SPEC sha256 `975058c6...`.

## Current freezes / reversibility

- Freeze package is **docs-only** under `Game/docs/AM-SPH-FINAL-INTEGRATION-FREEZE-1/` on branch
  `terralab/am-sph-physical-candidate-1` in worktree
  `C:/Users/Hasee/Desktop/projekt/Game-AM-SPH-CANDIDATE`. Revert/delete this folder or its commit
  to return to evidence commit `309547a2`; delete/revert candidate gate folder to return to base
  `edf378e7` on branch (main `master` worktree untouched). No production files changed.
- Candidate branch is disposable for central integration; no merge/push was performed in this
  freeze. Central integrator owns final branch/merge policy.

## Future UE port rollback (when implemented in separate gate)

1. Candidate path must be behind a default-OFF flag/param (`bUsePhysicalCandidate=false`); turning
   flag OFF must restore legacy R0 path byte-identical with no mixed behavior.
2. Revert candidate commit(s) atomically; no silent migration of saves/materials.
3. Material catalog migration: do not replace legacy parameters silently; historical states replay
   on `water.legacy_make_v1` or migrate via explicit receipt with owner decision ref / energy-shift
   policy; if a migration fails, leave input state unchanged (`MIGRATION_REQUIRES_ENERGY_SHIFT_
   DECISION`/`MIGRATION_PHASE_BOUNDARY_UNSAFE`).
4. WMS durable state: never auto-rollback to older backup over newer revision; never resurrect
   tombstones; restore failure keeps prior live state (staging abort).
5. Never modify foreign worktrees (`SangiusPhysicsFramework`, `SangiusAdaptiveRuntime`,
   `Game-WMS-*`, `Game-ARS-*`, `Game-WGS`); pins are read-only evidence.
6. Production SPH stepping / automatic actuator: remain OFF; no rollback procedure may enable them
   implicitly; owner decision required for any production stepping gate.
