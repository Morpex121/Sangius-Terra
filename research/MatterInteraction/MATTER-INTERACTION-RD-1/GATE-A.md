# Gate A — primary sources and current-project evidence

Status: **PASS (offline evidence only)**. No production acceptance, no UE run, no independent
review claimed. Every claim below is classified; full citations are in `SOURCE_MAP.md` and
`evidence/gate-a-sources.json`.

## 1. External primary sources (pinned 2026-12-24)

| Claim used for design/alternatives | Class | Primary source |
|---|---|---|
| TPT is a per-pixel cellular element simulator: full particle scan, local update function, temperature/phase thresholds on elements, neighbour/air heat exchange, probabilistic `HeatConduct` gate | SOURCE_VERIFIED | TPT `src/simulation/Simulation.cpp` 2292-2506 (`UpdateParticles`, `TransitionPhase`), `Element.h` 43-58, `elements/FIRE.cpp` 35-49, `elements/WATR.cpp` 41-44, `elements/ICEI.cpp` 31-45, `elements/CO2.cpp` 34-45 |
| TPT air is a coarse grid updated before particles; pressure/velocity use explicit local stencil with edge mixing and caps; air temperature has separate `update_airh` | SOURCE_VERIFIED | TPT `src/simulation/Air.cpp` 260-346 (`Air::update_air`), 79+ (`update_airh`), `Simulation.cpp` 3727-3737 (`BeforeSim`) |
| TPT has no exact species/element ledger and uses probabilistic gates; it is a gameplay cellular model, not a conservative multi-species solver | OBSERVED/HYPOTHESIS | TPT `Simulation.cpp` 2449-2506; `Element.h` 43-58; no element/atom ledger symbols found in inspected paths |
| SS14 gas mixture is ideal-gas moles per species, `P = nRT/V`, with temperature clamp, nonnegative mole adjustment, ratio-based removal and `GasMinMoles` zeroing threshold | SOURCE_VERIFIED | SS14 `Content.Shared/Atmos/GasMixture.cs` 25, 43-67, 140-203; `Resources/Prototypes/Atmospherics/gases.yml` |
| SS14 atmosphere is tile/control-volume grid with active tiles, excited groups, archived pre-step gas for order-independent LINDA exchange, and time-budgeted cooperative processing stages | SOURCE_VERIFIED | SS14 `AtmosphereSystem.Processing.cs` 320-457; `AtmosphereSystem.LINDA.cs` 11-126, 152-192; `TileAtmosphere.cs` 23-27, 150-154; `AtmosphereSystem.cs` 98-103 |
| SS14 Monstermos equalizes pressure by zone-average moles and conservative redistribution; depressurization has explicit removed-mole/impulse/thermal updates | SOURCE_VERIFIED | SS14 `AtmosphereSystem.Monstermos.cs` 29-178, 373-569 |
| SS14 reactions are data-driven prototypes with priority/temperature/minimum-mole requirements and exothermic heat injected through heat capacity/temperature update | SOURCE_VERIFIED | SS14 `GasReactionPrototype.cs` 15-67; `PlasmaFireReaction.cs` 15-83; `Resources/Prototypes/Atmospherics/reactions.yml` |
| RobustToolbox orders entity systems topologically from `UpdatesBefore`/`UpdatesAfter`; fixed-tick loop accumulates time with bounded `MaxQueuedTicks = 5`; maps partition chunks into non-overlapping rectangles; physics uses islands and sleep; overflow queue discards oldest when full; queued events broadcast at end of tick | SOURCE_VERIFIED | Robust `EntitySystemManager.cs` 244-287, 326-371; `EntitySystem.cs` 71-77, 153-158; `GameLoop.cs` 89-91, 161-175, 211-225; `GridChunkPartition.cs` 8-48; `Tile.cs` 9-43; `SharedPhysicsSystem.Island.cs` 125-183; `OverflowQueue.cs` 10-73 |
| Powdertoy/SS14/Robust are reference designs only; none is a drop-in match for Adaptive Matter's sparse active + SPF/SPH + rune-field architecture | HYPOTHESIS / architectural judgement | comparison in `REPORT.md` and `SPEC.json` |

Explicit non-claims: SS14's `GasMinMoles` threshold means its displayed code is not an exact
zero-loss species guarantee at sub-threshold values; TPT is a pre-scheduled-in-advance CA with
random gates and is not accepted as a physical conservation oracle; RobustToolbox is not a
physics reference for SPF/SPH. No closed-source implementation was reconstructed.

## 2. License findings (details in `LICENSE_MATRIX.md`)

- TPT: GPL-3.0 (`LICENSE`; `README.md` line 13). Reference-only; no TPT code/assets copied.
- SS14: code MIT (`LICENSE.TXT`); most assets CC-BY-SA 3.0 and some non-commercial CC-BY-NC-SA
  (`README.md` 61-68). No SS14 code, YAML data or assets copied.
- RobustToolbox: code before 2019-03-13 GPLv3, after that MIT; assets CC-BY-SA 3.0
  (`legal.md`); no code/assets copied.
- SPF/SAR/WMS/ARS/WGS: project-internal read-only references; no license added or changed.
- Unverified transitive dependency versions in TPT/Robust are recorded as PARTIAL/UNKNOWN, not
  assumed compatible.

## 3. Current project map (observed)

- **Matter/phase state**: `FMaterialProfile` (`Materials/MaterialProfile.h` 25-138) owns mass-
  independent specific enthalpy (`EnthalpyJPerKgAtTemperature`, `GetStateFromEnthalpy`,
  `AddHeatEnergy`) with fusion/vaporization plateaus and `SolidFraction`; `UMaterialStateComponent`
  adds surface/core nodes and burning fuel. Enthalpy change is in J/kg through `AddHeatEnergy`
  (`MaterialProfile.cpp` 120-251).
- **Thermal network**: `UThermalPropagationSubsystem` reads Chaos PreSolve collision constraints
  into a game-thread persistent contact graph keyed by particle UniqueIdx
  (`ThermalPropagationSubsystem.cpp` 101-285, 449-478), runs every 0.25 s, applies pair flux with
  `ThermalConductionScale = 20000` and equalization clamp (`:554-580`), expires absent edges with
  `ContactExpiryTicks = 0`, and wakes sleeping islands while ΔT > 1 K or hot (`:507-528`).
- **Reactions/chemistry**: `MaterialContactReactions` runs on a 0.25 s timer, ignites at 450 K,
  spreads fire by a 3000 cm proximity rule with arbitrary +20 K pulses capped at 24 sources/tick
  (`MaterialContactReactions.cpp` 89-135), then runs contact reactions/oxidation on the contact
  graph. `MaterialReactions.cpp` 64-105 has a hard-coded 3-entry table; no element/atom ledger or
  stoichiometric conservation is present. This is explicitly a gameplay rule layer.
- **EM/other fields**: `UEMNetworkSubsystem` reuses the same contact graph for quasi-static
  Kirchhoff/Gauss-Seidel (8 sweeps, 0.1 s timer), harmonic-mean edge conductance and equal split
  Joule heat into both endpoints via `ApplyHeatEnergy` (`EMNetworkSubsystem.h` 14-117, `.cpp`
  348-511). `FFieldState`/`FEnvironmentState` carry point field/environment values
  (`Runes/FieldState.h` 95-275); `FieldResolution` classifies field coverage (Full/Partial/Outside)
  and plans boundary splits around a section centroid, with `QFieldJ` deposited only into
  `bInField` pieces (`FieldResolution.cpp` 5-155). `URuneMatrix::ApplyChain` composes rune
  effects over `FFieldState` and uses environment brittleness/threshold for thermal shock;
  `URuneEffectSolver::BuildEffectPackage` converts the result to `TemperatureDelta`/`ThermalShock`
  and applies humidity once (`RuneEffectSolver.cpp` 73-185).
- **Water/SPH sparse state**: `WaterSph::FCore` has Rest/LocalActive/Far tiers, variable grain
  radius, caps (512 local / 4096 global), wake/sleep hysteresis, ledger (mass/volume/enthalpy in
  double), freeze/thaw latent heat pin 350016 J/kg, and lattice grain convention
  (`WaterSphCore.h` 21-115, 170-260). `URuneShallowWaterSubsystem` is the world facade with
  wake/freeze/thaw/VFX presentation-only counters (`RuneShallowWaterSubsystem.h` 117-222).
  Existing water property split is real: `MakeWaterProfile()` uses latent fusion 334000 and
  cp_solid 2090 while catalog/CSV Water has 350016/2217 and SPH pins CSV; production stepping is
  OFF and `SPH-PRESSURE-SI-1` is BLOCKED (`NEXT.md`).
- **Budget/active control**: `USimLoadGovernorSubsystem` observes frame p95 and body/SPH census,
  degrades caps in levels with hysteresis/cooldowns; target 33.3 ms p95
  (`World/SimLoadGovernor.h` 42-60). Terrain chunks have Near/Mid/Far rings; water has separate
  REST/LOCAL/FAR; lake volume has sparse local thermal cells (`StTerrainLakeVolume.h` 25-105).
- **No general atmospheric network**: there is no gas volume graph, no species moles inventory,
  and no general element-conservation ledger in `Game/Source/Game`. Air exists as a material
  profile (cp 1005, ρ 1.2, k 0.026) and in rune environment normalization only.
- **No global ordered event queue / generation guard** for matter events: thermal, reactions and
  EM each have independent world timers (0.25 s, 0.25 s, 0.1 s); only pair-clock `TimeRate` and
  SPH ledger entries/stable ids exist. Stale-event ownership is therefore a design requirement,
  not an existing guarantee.
- **Related contracts**: SPF `SpatialThermal.h` already defines a bounded control-volume thermal
  graph (cells/edges/BCs, SI units, conservative substeps, energy ledger, bounds 100000 cells /
  500000 edges / 1000000 substeps) and `Integration/TerraLab/STATE-OWNERSHIP.md`; it is reference
  only, not linked to Game. SAR `WorkScheduler.h`/README defines bounded cooperative queue,
  stale-generation reject, reserve-before-allocate, budgets separate by resource, no actuator.
  WMS owns durable envelope/lineage/eviction for copper only; water/SPH out of v1 scope. ARS is
  render-only default OFF with NoCollision and stale/tombstone rejection; AM mutable contract and
  runtime integration are not available.
