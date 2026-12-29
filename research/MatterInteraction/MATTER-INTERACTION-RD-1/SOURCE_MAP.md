# SOURCE_MAP — claim -> primary source

Access date: **2026-12-24**. Classes: `SOURCE_VERIFIED` = pinned commit + path/symbol/lines;
`DOCUMENTED` = official README/docs; `OBSERVED` = host/git evidence; `HYPOTHESIS` = proposed;
`UNKNOWN` = not established. Machine-readable: `evidence/gate-a-sources.json`.

## External primary sources (pinned commits)

| ID | Claim / use | Repo pin | Path / symbol / lines | Class |
|---|---|---|---|---|
| EXT-01 | TPT main particle update scans particle array and applies local element rules; heat transfer to 8 neighbours uses heat-capacity equilibrium and probabilistic `HeatConduct` gate | TPT `302ef02aa7712f4da5b6621a82f8249c96b92913` | `src/simulation/Simulation.cpp:2292-2409` `SimulationImpl::UpdateParticles`; `:2411-2506` `TransitionPhase` | SOURCE_VERIFIED |
| EXT-02 | TPT element metadata has `HeatConduct`, `HeatCapacity`, `Low/HighTemperatureTransition`, update function pointer | TPT same | `src/simulation/Element.h:43-58`; `elements/WATR.cpp:41-44`; `elements/ICEI.cpp:31-45`; `elements/CO2.cpp:34-45`; `elements/FIRE.cpp:35-49` | SOURCE_VERIFIED |
| EXT-03 | TPT air grid update runs before particle update; explicit pressure/velocity stencil with edge mixing and caps; separate air-temperature advection | TPT same | `src/simulation/Air.cpp:260-346` `Air::update_air`, `:79+` `Air::update_airh`; `Simulation.cpp:3727-3737` `BeforeSim`; `Simulation.h:105-122` `bmap/emap/pmap/air/aheat_enable` | SOURCE_VERIFIED |
| EXT-04 | TPT has no exact element/atom ledger or multi-species mass balance; random gates and gameplay transitions | TPT same | inspected `Simulation.cpp`, `Element.h`, `FIRE.cpp`, `WATR.cpp`, `ICEI.cpp`, `CO2.cpp`; no atom/element-conservation symbol found | OBSERVED / UNKNOWN |
| EXT-05 | SS14 gas mixture: moles per gas, ideal-gas pressure `nRT/V`, temperature clamp, nonnegative adjustment, ratio removal with `GasMinMoles` zeroing threshold | SS14 `d42c9c4e0687b8ab9f45336f371b5a9e685ea5de` | `Content.Shared/Atmos/GasMixture.cs:18-67,140-203`; `Resources/Prototypes/Atmospherics/gases.yml` (molarHeatCapacity/molarMass) | SOURCE_VERIFIED |
| EXT-06 | SS14 tile atmosphere archives pre-step mixture so LINDA exchange is independent of tile processing order; `CurrentCycle` prevents double processing | SS14 same | `Content.Shared/Atmos/TileAtmosphere.cs:23-27,150-154`; `Content.Server/Atmos/EntitySystems/AtmosphereSystem.LINDA.cs:11-126,152-192` | SOURCE_VERIFIED |
| EXT-07 | SS14 atmosphere processing is staged and time-budgeted (revalidate, active tiles, excited groups, equalization, high pressure, hotspots, superconductivity, delta pressure, pipe nets, devices pause on `AtmosMaxProcessTime`) | SS14 same | `Content.Server/Atmos/EntitySystems/AtmosphereSystem.Processing.cs:52-106,282-457,533-604`; `AtmosphereSystem.cs:98-103` | SOURCE_VERIFIED |
| EXT-08 | SS14 Monstermos equalizes pressure by zone average moles and conservative redistribution; explosive depressurization applies explicit removed moles/impulse/temperature changes | SS14 same | `Content.Server/Atmos/EntitySystems/AtmosphereSystem.Monstermos.cs:29-178,373-569` | SOURCE_VERIFIED |
| EXT-09 | SS14 reactions are prototype data with priority (lower checked later; equal priority may run either order), temperature/minimum-mole requirements; exothermic heat updates temperature via old/new heat capacity and reports fire result | SS14 same | `Content.Server/Atmos/Reactions/GasReactionPrototype.cs:15-67`; `PlasmaFireReaction.cs:15-83`; `Resources/Prototypes/Atmospherics/reactions.yml` | SOURCE_VERIFIED |
| EXT-10 | RobustToolbox system order is topological via `UpdatesBefore/UpdatesAfter`; `TickUpdate` and `FrameUpdate` iterate computed orders | Robust `e78a51d5ee9b5d86db8ce552dc593df092cd0407` | `Robust.Shared/GameObjects/EntitySystemManager.cs:244-287,326-371`; `EntitySystem.cs:71-77,104-111` | SOURCE_VERIFIED |
| EXT-11 | Robust fixed-tick loop uses accumulator, bounded `MaxQueuedTicks = 5`, tick period/time remainder, and `while (accumulator >= tickPeriod)` | Robust same | `Robust.Shared/Timing/GameLoop.cs:89-91,161-175,211-225`; `GameTiming.cs:132-169` | SOURCE_VERIFIED |
| EXT-12 | Robust map chunks partition into non-overlapping rectangles; `Tile` is a compact value type with empty tile; physics uses islands/sleep thresholds; bounded overflow queue discards oldest; queued local events broadcast at end of tick | Robust same | `Robust.Shared/Map/GridChunkPartition.cs:8-48`; `Map/Tile.cs:9-43`; `Physics/Systems/SharedPhysicsSystem.Island.cs:125-183`; `Collections/OverflowQueue.cs:10-73`; `EntitySystem.cs:153-158` | SOURCE_VERIFIED |
| EXT-13 | TPT is GPL-3.0; SS14 code MIT/assets mostly CC-BY-SA with possible non-commercial assets; Robust code split GPLv3/MIT, assets CC-BY-SA | TPT/SS14/Robust pins above | TPT `LICENSE`, `README.md:13`; SS14 `LICENSE.TXT`, `README.md:61-68`; Robust `legal.md`, `LICENSE-MIT.TXT`, `LICENSE-GPLv3.TXT`, `LICENSE-ASSETS.TXT` | DOCUMENTED / SOURCE_VERIFIED |
| EXT-14 | No external code/data/assets copied; all references treated as data | this package | `LICENSE_MATRIX.md`; git diff of worktree | OBSERVED |

External URLs: `https://github.com/The-Powder-Toy/The-Powder-Toy` (`302ef02...`),
`https://github.com/space-wizards/space-station-14` (`d42c9c4...`),
`https://github.com/space-wizards/RobustToolbox` (`e78a51d...`); raw file URL pattern:
`https://raw.githubusercontent.com/<repo>/<commit>/<path>`.

## Local project sources (baseline `edf378e7f6949f5e3a51b5ea863ffaf34461367d`)

| ID | Local claim / interface | Path / symbol / lines | Class |
|---|---|---|---|
| LOC-01 | Material enthalpy/phase state: cp by phase, fusion/boiling plateaus, solid fraction, `AddHeatEnergy` | `Game/Source/Game/Materials/MaterialProfile.h:25-138`; `MaterialProfile.cpp:102-251` | SOURCE_VERIFIED |
| LOC-02 | Component owns profile, mass fallback, surface/core thermal nodes, burning fuel, `ApplyHeatEnergy`/`ApplyVolumetricHeatEnergy`/`UpdateBurning` | `Materials/MaterialStateComponent.h:19-107`; `.cpp:80-171` | SOURCE_VERIFIED |
| LOC-03 | Chaos PreSolve -> SPSC contact batches -> persistent contact graph; 0.25 s timer; edge expiry 0; wake while ΔT > 1 K or hot; pair conduction scale 20000 and equalization clamp | `Materials/ThermalPropagationSubsystem.h:17-97`; `.cpp:82-285,449-614` | SOURCE_VERIFIED |
| LOC-04 | Contact reactions: 0.25 s timer, self-ignition at 450 K, O(N^2) radius 3000 cm +20 K spread capped 24 sources/tick, contact reaction/oxidation, pair TimeRate clock | `Materials/MaterialContactReactions.cpp:58-176`; `.h:10-27` | SOURCE_VERIFIED |
| LOC-05 | Hard-coded 3-entry reaction table; Arrhenius oxidation/combustion tuning; no element/atom ledger | `Physics/MaterialReactions.cpp:4-106`; `Physics/ChemTuning.h:6-62` | SOURCE_VERIFIED |
| LOC-06 | EM quasi-static network on contact graph: harmonic conductance, 8 Gauss-Seidel sweeps, 0.1 s timer, Joule split equally to endpoints via `ApplyHeatEnergy` | `Physics/EMNetworkSubsystem.h:14-212`; `.cpp:83-184,348-511` | SOURCE_VERIFIED |
| LOC-07 | Field/environment point state and SI-normalized coefficients; humidity applied once in effect package | `Runes/FieldState.h:32-93,95-275`; `Runes/RuneEffectSolver.cpp:73-185` | SOURCE_VERIFIED |
| LOC-08 | Field coverage Full/Partial/Outside, boundary split planes around section centroid, energy ledger `QFieldJ` only in-field pieces | `Runes/FieldResolution.h:11-75`; `.cpp:5-155` | SOURCE_VERIFIED |
| LOC-09 | 44-rune composition over `FFieldState` (`URuneMatrix::ApplyChain` 4-phase chain, pair/triple exceptions) | `Runes/RuneMatrix.h:13-55`; `RuneMatrix.cpp:21-64,206-798`; `Runes/RuneEffects.h:350-395` | SOURCE_VERIFIED |
| LOC-10 | SPH water tiers/caps/ledger/latent pin/lattice convention; freeze/thaw and VFX presentation-only counters | `Runes/WaterSphCore.h:21-115,170-260`; `Runes/RuneShallowWaterSubsystem.h:117-222`; `Materials/MaterialProfile.h:173-194` (property split 334000/2090 vs CSV 350016/2217) | SOURCE_VERIFIED |
| LOC-11 | Budget governor p95 targets, hysteresis, caps levels, census | `World/SimLoadGovernor.h:42-147` | SOURCE_VERIFIED |
| LOC-12 | Terrain lake sparse local thermal cells and freeze/thaw sync | `Terrain/StTerrainLakeVolume.h:25-105` | SOURCE_VERIFIED |
| LOC-13 | Documents: status/next/blocked states, water/SPH/AM review and contracts | `Game/docs/NEXT.md`; `STATUS.md`; `ADAPTIVE-MATTER-REVIEW-20261213.md`; `AM-SPH-INTEGRATION-PREFLIGHT-1/GATE-D.md`; `Game/Source/Game/Runes/water-gates.json` | OBSERVED / DOCUMENTED |
| LOC-14 | SPF bounded control-volume thermal graph reference (not linked): 100000 cells/500000 edges/1000000 substeps, SI ledger, conservative explicit substeps | SPF `f57118ec` `Core/include/spf/SpatialThermal.h:14-100`; `Integration/TerraLab/STATE-OWNERSHIP.md`, `cost-budget.json`; `SPF-STATUS.md` | SOURCE_VERIFIED / DOCUMENTED |
| LOC-15 | SAR contract: bounded cooperative scheduler, stale generation reject, reserve-before-allocate, separate CPU/GPU/RAM/VRAM/IO axes, no actuator; SAR schema match false | SAR `20b3162c` `README.md`, `Core/include/sar/WorkScheduler.h`, `Data/Guides/SCHEDULER_GUIDE.md`, `BUDGET_GUIDE.md` | DOCUMENTED / SOURCE_VERIFIED (headers via file list) |
| LOC-16 | WMS final local status: copper runtime persistence/eviction only; contract not ratified; WMS runtime integration false; water/SPH out of v1 scope; worker thread for disk; default off `ST.Wms.CopperRuntime` | WMS worktree `d46865db` `docs/WMS/WMS-01C-R2/WMS-01C-R2-FINAL-REPORT.md`, `WMS-01C-STATUS.md`, `WMS-01C-R2-IMPLEMENTATION-ADDENDUM.md`, `WMS-01C-SOURCE-MAP.md` | DOCUMENTED / OBSERVED |
| LOC-17 | ARS final freeze: default OFF, NoCollision visuals, stale/tombstone rejection, shadow SAR telemetry no actuator, AM integration NOT_VERIFIED/NOT_RUN, WMS runtime false | ARS worktree `f7a0f533` `Game/docs/ars/ARS-INTEGRATION-READY/FLAGS.json`, `OPEN-BLOCKERS.json`, `API.md` | DOCUMENTED / OBSERVED |
| LOC-18 | Main checkout dirty state and resources observed at preflight | Preflight commands `git status --porcelain`, `git rev-parse`, CIM queries; `00-PREFLIGHT.md` | OBSERVED |
