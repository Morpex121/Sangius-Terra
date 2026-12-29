# SPH-CURRENT-STATE — audit of the existing AM/SPH water stack (A)

Classification: **READ-ONLY SOURCE AUDIT + OFFLINE MIRROR**. No production source,
config or asset was changed. Production SPH stepping remains **OFF**. Fresh UE/UBT/RHI
execution was not attempted in this R&D package (`NOT_RUN`, no lease requested).

Pinned base: `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d`.
Worktree: `C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1`
Branch: `terralab/sph-adaptive-world-water-rd-1`.
Machine-readable inventory, foreign worktree status, source git-blob pins and handoff
hashes: `evidence/audit-current-state.json`.

## 1. Isolation / foreign worktree inventory (read-only)

- Main worktree `C:/Users/Hasee/Desktop/projekt/Game` had 66 foreign dirty paths at
  inventory time; they were not touched. This package lives only under
  `Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/`.
- Read-only foreign trees recorded in `audit-current-state.json`:
  `Game-CentralIntegration` (`codex/central-integration-1`, 22 dirty paths: plugin
  binaries/intermediates and untracked `Game/Build/`, plus Codex Alpha14 worktree);
  `Game-UnifiedMatterCore` (`terralab/spf-am-unified-matter-core-1`, **locked**, 3
  untracked entries under `Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1/`:
  `RUNE-CAUSE-MATRIX.csv`, `evidence/`, `tools/`). It was not modified or executed;
  this package uses the current FCore contract and marks every bridge
  `PROPOSED_ADAPTER`.
- Clean foreign trees observed: `Game-AM-SPH-CANDIDATE` (`terralab/am-sph-physical-candidate-1`),
  `Game-WGS` (`terralab/wgs-genesis-foundation-1` head `4da50c0d`),
  `Game-WMS-01C-R2` (`terralab/wms-01c-r2` head `d46865db`),
  `Game-ARS-02` (`terralab/ars-02-geometry-instancing-lod` head `f7a0f533`),
  `Game-SMS-RD1-RD2-REMEDIATION-1` (`terralab/sms-rd1-rd2-remediation-1` head `0313e4eb`).
- All foreign trees were inspected only with `git status`/`rev-parse`/file listing.

## 2. What exists (source audit)

Pins (git blob SHA in `manifest.json` / `evidence/audit-current-state.json`):

| Area | Source | Finding |
|---|---|---|
| SPH core | `Runes/WaterSphCore.{h,cpp}` | Pure C++ array math (`namespace WaterSph`, no UObject, no AActor per drop). `FCore::Step` at `WaterSphCore.cpp:698` is diagnostic: production `URuneShallowWaterSubsystem` never calls `Sph.Step`; only tests opt in via `bProbeWorldStep=true` (`WaterProductionStepTests.cpp:52,91,112,158`). |
| Kernel | `.cpp:16-31` | Poly6 `315/(64πH^9)(H²-r²)^3`; gradient `-945/(32πH^9)(H²-r²)²·diff`; support `H_i=2·r_i` cm; lattice grain `m=rho0·dx³·1e-6 kg`, `r=dx` cm (`AddLatticeGrain`). |
| Density | `.cpp:252-280` | `rho_i = m_i W(0,H_i) + Σ_{j≠i} m_j W(r_ij, H_j)` (neighbour's `H_j`). Mirrors SPF R0/common-H, not variational gradient. |
| EOS | `.cpp:245-250` | Tait `P=B((rho/rho0)^γ-1)`, `B=2000 Pa`, `γ=7`, `rho0=1000`; negative pressure at free surface is unclamped by design. |
| Pressure force | `.cpp:282-341` | Symmetric pair force `a_i -= m_j·((P_i+P_j)/(rho_i rho_j))·100^5·∇W(maxH)`, `a_j += m_i·...`; momentum conserved pairwise; energy power defect vs SPF C1 documented in preflight (`-171.4 W` mixed-radius pair). `M5ToCm5=100^5` fixed (preflight D2 re-verified). |
| Viscosity | `.cpp:345-366` | Tuned lump `Damp=mu·10·W·(v_j-v_i)`, `a_i+=Damp/m_i`, `a_j-=Damp/m_j`; not a physical Laplacian; `mu=0.018 Pa·s`. |
| Integrator | `.cpp:378-384` | Explicit kick-drift (symplectic-unaware Euler): `v+=a·dt`, `x+=v·dt`. Energy observable `0.5m|v|² + m·g·max(z,0)` (potential truncated at z=0). |
| CFL | `.cpp:211-233` | `N=ceil(dt/min(0.4Hmax/c, 0.4Hmax/vmax, 0.125Hmax²/nu))`, `c=c0(rho_max/rho0)^3`, `c0=100√(Bγ/rho0) cm/s`, selected once from pre-step state with `Hmax` (not `Hmin`; mixed-resolution under-resolution documented). |
| Boundary | `ResolveBoundary` | Box clamp + normal restitution 0.2 only when closing speed `>=100 cm/s`, otherwise normal speed zeroed (sticky below threshold); no terrain/Chaos contact in FCore. |
| Merge/split/coarsen | `MergePair` `.cpp:386`, `SplitGrain` `.cpp:436`, `WaterSphCoarsen.cpp` | Additive reference cell volume `V=M/(rho·1e-6)`; splits midpoint/direction; `CoarsenOnce/EnforceCaps/CoarsenTo` local pair merges; merge KE delta goes to ledger, pressure/internal energy jump is not compensated (SPF C2 reference policy). |
| REST wake/sleep | `.cpp:487,615`, `WaterIceMotion.cpp` | `WakeFromVolume` drains REST `FVolume.MassKg` (double) into lattice grains (dx=r, m=rho0 dx³); `StepSleep` mixes temperature and writes `SleepToVolume` ledger; `FreezeMovingPatch/ThawMovingPatch` move cells to/from `FrozenCells` keeping velocity, temperature overwritten, latent ±m·350016 J. `StepIce` is gravity + basin reaction only (no structural/load contract). |
| Neighbor search | `WaterSphNeighbors.h`, `WaterSphNeighborReference.cpp` | `FNeighborGrid` with 27-cell stencil; brute-force reference and probe counters exist; SPH-NEIGHBOR-2 accepted 8f985624 per STATUS. |
| Facade | `Runes/RuneShallowWaterSubsystem.{h,cpp}` | One `WaterSph::FCore Sph` per facade; world owner; `WakeOnBody`/`WakeOnFieldDeposit` call `SetVolume` + thresholds; `DrainSphOnFreeze`/`UndrainSphOnThaw` phase transactions; `StepSleep` called on freeze; no `Sph.Step` production call. GPU shallow-water Niagara grid defaults 512² / 2000 cm (`RuneShallowWaterSubsystem.cpp:537`) is a **visual/wake layer**; `-nullrhi` headless does not create it; not connected to the FCore mass/thermal ledger. |
| Lake/terrain | `Terrain/StTerrainLakeVolume.{h,cpp}`, `StTerrainLakePatch.*`, `StTerrainLakeThermal.cpp`, `StTerrainWaterBridge.*` | `SyncLakePhase` drives freeze/thaw from MaterialState; `ApplyLocalThermalRune` exists as a separate 64-cell local thermal path; `ExchangeLakeHeat` conducts hot body into water MaterialState once; `BuildWaterBodies` maps chunk water descriptors + mesh to one REST `FWaterBody` (largest applied, skipped counted); descriptor-only WGS contract, no ratified water shape. |
| Governor | `World/SimLoadGovernor.*` | FrameBudgetMs 33.3, CalmP95 28 ms, cap scales 0.5/0.25; `EnforceCaps` merges on level>0; no split restore; `VfxCapScale` telemetry only. |

## 3. Why the ordinary world does not step SPH

1. `URuneShallowWaterSubsystem` never calls `FCore::Step`; only wake/freeze/thaw/sleep
   facade calls exist. `FCore::Step` is a test/diagnostics entry (`bProbeWorldStep`
   default false). `NEXT.md`: production SPH stepping disabled after
   `SPH-PRESSURE-SI-1 BLOCKED`.
2. World lake water is a lazy **REST volume**: `StTerrain::MakeLakeVolume` / water
   bridge produces one hydrostatic `FVolume` with no particles until a wake event
   (`WakeOnBody` speed >= 50 cm/s, impact >= 100 cm/s, field >= 1000 J, phase/boundary
   changes). Camera/presence/resting support explicitly do not wake.
3. Even if stepped, the core has the unresolved model/integrator defects below; offline
   oracles in this package confirm the consequences.
4. GPU/RHI shallow-water/Niagara visual grid needs an RHI session (`-nullrhi` cannot
   create it); this RD is CPU-only, GPU/RHI = `NOT_RUN`, no FPS claim.

## 4. Checks needed before enabling (from this R&D)

Frozen criteria are in `SPEC.md`; results in `evidence/`. New/confirmed observations:

- **SPH mirror validation:** kernel integral 0.9999999, gradient FD rel <1e-5; 3×3×3
  lattice center density 1009.77517 kg/m³ matches preflight; two-particle mixed-radius
  acceleration magnitude 1.32149493 / 0.02064836 m/s² matches SI oracle and preflight
  (sign depends on particle order), net force 0. So the FAILs below are not a mirror bug.
- **B2 resting bath FAIL (known-red class):** 27-grain scaled bath, 120 frames
  dt=1/60, gravity 980, box [-100,-100,0]..[100,100,100]: mass drift 0, but
  vmax=11.45 cm/s (>1 cm/s criterion), bottom mean pressure error 87.6% vs equivalent
  hydrostatic depth, P range [-202,331] Pa. Explicit SPH does not settle; no damping or
  clamp was added.
- **B4 SPH dam break FAIL:** periodic-y adapter slab (10×1×5, dx=2 cm, H0=10 cm),
  t=0.06 s: front moves 2.91 cm vs Ritter 11.89 cm (75.5% error), mass drift 0, no
  leak, peak density 1135 kg/m³, negative free-surface pressure present. Existing-law
  SPH is not yet suitable for transient free-surface flow in this form.
- **B11 isolated viscosity:** with pressure off, KE ratio after 20 steps is
  1.0 (mu=0), 0.774 (0.018), 0.120 (0.18) — pairwise damping is monotone; with
  pressure active at mu=0, KE grew 146× (free-surface negative pressure/integrator
  defect, reported not hidden).
- SWE candidate passes B3 (finest nx=1600: L1 0.237%, front 4.82% vs same-depth-threshold
  Ritter, independent Rusanov reference L1 1.66%), B6 obstacle (mass delay 25.8%, no
  penetration), B7 dry bed, B8 gravity change (vmax <=1e-12), B9 monotone dissipation.
- Two-way contact prototype passes C1/C2/C3/C4/C5/C6 scoped tests (momentum/torque
  closure 0, contact work identity 0 residual, Archimedes exact, swept thin wall no
  tunnel vs naive tunneling at >=2 m/s).
- Adaptive representation passes D1–D8 in scope: 50 cycles invariants 0 to round-off,
  position microstate error 1.85 cm within bound, bidirectional flux 1.58/1.03 m³/m,
  quiescent zone reload L1 2.2e-15, unload active refused, no hidden REST copy
  (13,414 vs 335 serialized bytes at 216 active particles), SWE<->SPH mass/P/H exact.
- Phase tests pass E1–E6: catalog latent 350016/2350080 exact, freeze/thaw H cycle 0,
  Stefan moving front error 0.093/0.095 cells (calibration/holdout), rune AB/BA and
  sequential casts 0 diff, gas piston analytic <1e-6. E7 ice structural load BLOCKED.

## 5. Units, property source and water shape contract

- Units in production: cm, cm/s, cm/s², kg, kg/m³, Pa, J, K; `FVolume.MassKg` and
  ledger mass/volume/enthalpy are double. Prototype mirrors SPH in cm internally and
  reports SI.
- Properties: `Game/docs/data/materials.csv` is the catalog authority at this pin
  (record `id=Water`, line 3400: density 1000, `t_melt` 273, `t_boil` 373,
  `cp_solid` 2217, `cp_liquid` 4217, `cp_gas` 2067, `latent_fusion` 350016,
  `latent_vaporization` 2350080, `kth` 0.6; SHA-256 pinned). Companion `GlacierIce`
  line 1639 gives density 917 for ice volume accounting; explicitly labelled companion,
  not a new authority. `MakeWaterProfile()` hardcoded drift from the CSV
  (`cp_solid=2090`, `latent_fusion=334000`, `latent_vaporization=2260000`, etc.) is a
  documented open split (preflight Gate D) and is not used as authority here;
  `WaterSph` pin 350016 matches CSV.
- WGS water shape is **NOT ratified**. What exists is descriptor-only terrain water:
  `StTerrainWaterBridge::BuildWaterBodies` consumes chunk water descriptors + mesh
  (cell area × depth, depth floor cutoff) and yields `FWaterBody` REST volumes; largest
  body applied, others skipped/counted. There is no lake/river shape id contract, no
  per-body stable geometry revision, no flow/current representation. Candidate in
  `ADAPTIVE-WATER-CONTRACT-CANDIDATE.md`; status `BLOCKED` (owner/WGS decision).
- WMS is copper-only v1; no water provider, no native water persistence. ARS is visual
  only; SAR is observe-only MEMORY/MB telemetry with no actuator. These are not physics
  sources.

## 6. Existing tests / evidence referenced (not re-run as UE)

- Offline preflight package: `Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/` (Gates A–D,
  `manifest.json`, independent review `INDEPENDENT_REVIEW_ACCEPT_WITH_NOTES`); its
  findings remain authoritative for historical UE numbers.
- Historical UE blockers: `SPH-PRESSURE-SI-1` blocked 75/79 run-20261215-173338 +
  diagnostic 13/13 run-20261215-173818; known-red `Game.Terrain.LakeSleepReturnsMass`,
  `Game.Water.SphLedgerThawLatticeStep`, `Game.Water.SphSleepFullPath`; `AM-03B`
  paused; `LAKE-CONTACT-1A/TUNNEL-1` blocked.
- Existing test files present in this worktree (13 Water* + 4 StTerrainLake*), listed in
  `evidence/audit-current-state.json`; fresh UE automation = `NOT_RUN` here (CPU-only
  mandate), so no new UE PASS is claimed.
- Open SPH blockers carried forward: SPH-B1 mixed-resolution discretization,
  SPH-B2 CFL Hmax under-resolution, SPH-B3 REST non-termination, SPH-B4 R0 power defect,
  SPH-B5 merge/split energy jump; plus new R&D blockers in `OPEN-BLOCKERS.json`.
