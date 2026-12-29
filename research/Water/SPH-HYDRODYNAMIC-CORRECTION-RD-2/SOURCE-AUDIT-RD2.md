# SOURCE-AUDIT-RD2 — actual source and baseline reasons (Gate A)

Read-only audit at base `1d30178d` (RD-1 final). RD-1 package evidence and source pins
remain at `Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/` (untouched); this file records
what RD-2 verified/used and what stayed disabled.

## Actual source path checked
- `Game/Source/Game/Runes/WaterSphCore.{h,cpp}`, `WaterSphNeighbors.h`,
  `WaterSphCoarsen.cpp`, `WaterIceMotion.cpp`, `RuneShallowWaterSubsystem.{h,cpp}`.
- `Game/Source/Game/Terrain/StTerrainLakePatch.*`, `StTerrainLakeVolume.cpp`,
  `StTerrainWaterBridge.*`, `Game/Source/Game/World/SimLoadGovernor.*`.
- Source pins (git blob / sha256) are in `manifest.json` `source_pins` and in RD-1
  `evidence/audit-current-state.json`; no production source changed in RD-2.

## Baseline physics defects reproduced/confirmed offline (RD-1 mirror)
1. Poly6 kernel at H=2dx has discrete 3-D lattice density bias **+0.9775%**; with Tait
   EOS this is a non-physical pressure offset.
2. Tait B=2000 Pa gives sound speed 3.74 m/s and large compression at 0.32 m depth
   (hydrostatic density +12.3%, nonlinear p/linear +6.8%); weak-compressibility
   criterion c_s>=10√(gH) gives B>=44,857 Pa -> candidate 45,000 Pa (+0.73% density
   at 0.32 m).
3. Uniform zero-pressure initial states free-fall onto the floor; free surface has
   large negative Tait pressures (baseline 26 negative grains min -1979 Pa; unclamped
   cubic min -43.6 kPa) -> tensile instability; candidate no-tension P>=0.
4. R0 force `(Pi+Pj)/(rho_i rho_j) ∇W(maxH)` differs from symmetric variational
   force for non-uniform density; candidate standard `Pi/rho_i² + Pj/rho_j²`.
5. Lumped viscosity `mu*10*W*(vj-vi)` is not dimensionally Monaghan; candidate
   Monaghan α=0.05 with corrected cm-unit factor 1e6 and J/s dissipation ledger 1e-4.
6. CFL uses Hmax once per outer step; candidate local per-substep CFL with h=dx and
   max-ratio audit ≤1.
7. Static box clamp/restitution is not a pressure boundary; candidate ghost mirror
   with hydrostatic pressure extrapolation (and fixed-lattice ablation). At high-speed
   wall impact ghost still needs safety clamp (open blocker).
8. REST/freeze/thaw/ledger/facade were not changed; production stepping OFF;
   `FCore::Step` remains diagnostic only in production facade.

## Isolation
- Separate worktree/branch from `1d30178d`; old RD-1 evidence copied read-only into
  `evidence/rd1-repro/isolated/` for exact rerun; old worktree untouched.
- Locked `Game-UnifiedMatterCore` / `SPF-AM-UNIFIED-MATTER-CORE-1` and Codex
  `Game-CentralIntegration` not touched. UE/UBT/editor/RHI/GPU/Monolith NOT_RUN.
- Candidate Python modules are offline only (`PROPOSED_ADAPTER`); native UE path
  (`WaterSphCore.*`) is unchanged and remains off.
