# CURRENT_SYSTEM_AUDIT — ELECTROMAGNETIC-MATTER-INTERACTION-RD-1

Base audited: `codex/central-integration-1` @ `7abb51be6d543091abc9835c6a63f0f2b225ccae`
(read-only git object reads; no production file changed). All paths below are relative to the UE
project root `Game/` of that base. Status classes: `PRODUCTION`, `TEST_ONLY`, `DEBUG_ONLY`,
`STUB/PLACEHOLDER`, `DATA`, `RUNTIME_EVIDENCE=UNKNOWN`.

## 1. What exists today (Gate A summary)

| ID | SHA | path:line | symbol | observation | status | risk |
|---|---|---|---|---|---|---|
| A01 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.h:125` | `UEMNetworkSubsystem` | WorldSubsystem timer 0.1 s (`.cpp:276`), quasi-static resistive network on thermal contact graph; no async | PRODUCTION | global game-thread timer; no save of network state |
| A02 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.cpp:98` | `EMNetwork::SolveNetwork` | Sparse conductance Laplacian, fixed `SolverIterations=8` `.h:37`, Gauss-Seidel; no convergence test; potentials clamped `+/- ElectricPotentialLimit` `.cpp:175` | PRODUCTION | non-converged potentials; clamp hides divergence; E02g reproduces 8-sweep scaled residual 0.027 |
| A03 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.h:80` | `FEMNetworkNode` | float SigmaEffSm/EpsilonR; comment `.h:14` interprets `ElectricalConductivity` as "S/m on the game scale (Iron 1.0, Copper 5.8, Wood 1e-4)" | PRODUCTION (non-SI scale) | SI mismatch: real Cu ~5.8e7 S/m; cannot feed SI Maxwell/thermal without explicit rescale |
| A04 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.cpp:25` | `ClassifyMaterial` | Hard-coded FName table (Water/Ice/Soil/Wood/Charcoal/Iron/Copper/Metal/Flesh/Crystal/Air/Fiber/Food); unknown -> Stone | PRODUCTION | catalog has 5286 rows/20 categories/9 phystype; most materials collapsed into Stone dielectric |
| A05 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.cpp:48` | `PhaseFactor` | Water+Solid -> 1e-6 (ice non-conducting), everything else 1 | PRODUCTION | no ice conductivity/temperature law; binary factor |
| A06 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.cpp:65` | `RelativePermittivity` | Table water 80, ice 3, stone 6, wood 2, metal 1; default 1 documented debt | PRODUCTION | per-material permittivity data absent in catalog; not derived per row |
| A07 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.cpp:86` | `HumidityFactor` | `0.1 + 0.9*humidity`; ambient humidity global `UEMNetworkSubsystem::AmbientHumidity` | PRODUCTION | per-body humidity debt; no temperature/electrolyte |
| A08 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.cpp:102` | `EdgeConductance` | G = harmonic_mean(sigmaA,sigmaB)*Area/L; area from contact view, L center-to-center/100 | PRODUCTION | contact geometry approximation; no constriction/contact resistance term |
| A09 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.cpp:458` | `StepNetwork` grounded nodes | Soil/Water nodes pinned V=0 (`bFixedPotential`), treated as infinite sinks; Joule heat split E/2 per endpoint including grounded bodies | PRODUCTION | charge injected into ground is not stored/ledgered; "ground" is a gameplay abstraction, not a physical boundary |
| A10 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.cpp:505` | `StepNetwork` Joule | Loop edges: `E = G*dV^2*dt`, half to each endpoint via `ApplyHeatEnergy`; accumulators per body | PRODUCTION | energy ledger not tied to rune source budget; grounded sink breaks conservation bookkeeping |
| A11 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.cpp:219` | `InjectAndRelaxCharge` | Exact exponential step `Q'=Q e^-dt/tau + I tau (1-e^-dt/tau)`; conductor Q->0; perfect dielectric accumulates | PRODUCTION | float state; NodeCharge map not persisted; tau uses `Epsilon0*EpsilonR/sigma` with game-scale sigma |
| A12 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.cpp:289` | `InjectCurrent` | Adds Amperes to `Injections` map for `Seconds`; no energy/source ledger | PRODUCTION | source is a free current reservoir unless externally budgeted |
| A13 | 7abb51be | `Source/Game/Magic/CanonicalSpells.cpp:12-17` | `EMLightningImpulseAmperes/Seconds` | Lightning spell `{Ansuz,Fehu}` is a current impulse 500 A / 0.1 s "tuned to game-scale network ... tuning placeholder"; call at `.cpp:95` `InjectCurrent(Target, 500, 0.1)` | PRODUCTION (placeholder tuning) | mismatch with `RunePhysicsTypes.h:411-418` CastPhys budget formula (2 ohm ref, 0.043 fraction) |
| A14 | 7abb51be | `Source/Game/Runes/RunePhysicsTypes.h:411-418` | `CastPhysicsLightningAmperes` | Budget J -> I = sqrt(J / (2 ohm * 0.1 s)) | PRODUCTION | not connected to CanonicalSpells 500 A constant |
| A15 | 7abb51be | `Source/Game/Runes/RunePhysicsComponent.cpp:56` | `ComputeLorentzForce` | `Charge * Cross(Velocity, MagneticField)` | PRODUCTION | Charge is gameplay unit (not C); field not SI-scaled; float |
| A16 | 7abb51be | `Source/Game/Runes/RunePhysicsComponent.cpp:510` | `ApplyLorentzForce` | Converts velocity cm/s->m/s, applies `AddImpulse(F*dt*UECmPerMeter)`; called at `.cpp:891,1369` with `StellarField.MagneticField` | PRODUCTION | MagneticField never written by production code (see A22); Lorentz force effectively 0 in production unless tests set it |
| A17 | 7abb51be | `Source/Game/Runes/RunePhysicsComponent.cpp:531-585` | `StepPassive` lightning discharge | If `|StoredCharge| > 10` (`EMTuning.h:5`) and `StellarField.TimeRate>0`: scans registered components; if non-contact target with K>1 -> zero charge, `ArcHeat` target +250 K and source +500 K (`EMTuning.h:8-9`), broadcast, log | PRODUCTION | instant Kelvin deltas (not energy ledger) for any material; O(N) scan; uses bounds proximity for contact |
| A18 | 7abb51be | `Source/Game/Runes/RunePhysicsComponent.cpp:924` | `ApplyContactChargeDelta` | Adds DeltaCharge, clamps to `+/- ChargeMax=1000` (`RunePhysicsTypes.h:153`), finite check, wakes body, WMS notify | PRODUCTION | charge clamp is a hard state loss at cap (violates "do not destroy state" for budget) |
| A19 | 7abb51be | `Source/Game/Runes/RunePhysicsComponent.cpp:957` | `HandleMaterialLightning` | If `bIsMagnetic || ElectricalConductivity>0` then `MagnetizationLevel += LightningMagnetizationStep` | PRODUCTION | gameplay scalar, not B-H hysteresis; no field produced/consumed |
| A20 | 7abb51be | `Source/Game/Runes/RuneChargeMaterial.h:8` | `RuneChargeMaterial::Conductivity` | Dimensionless contact k normalized to copper (`CopperK/100`); comment explicitly "never treat Spark units as coulombs" | PRODUCTION | two conductivity semantics in codebase: EMNetwork S/m-like scale vs RuneChargeMaterial dimensionless |
| A21 | 7abb51be | `Source/Game/Runes/RuneChargeMaterial.h:25` | `ArcHeat` | Applies `mass*cp*DeltaK` via `ApplyVolumetricHeatEnergy` then `ApplyContactHeatDelta` | PRODUCTION | double heat path risk: volumetric + contact heat delta on same body |
| A22 | 7abb51be | `Source/Game/Runes/FieldState.h:147-150` | `FFieldState::MagneticField`, `ElectricPotential` | Fields declared (T / V); `ElectricPotential` clamped at `.h:110`; production rg shows no writer/reader of `MagneticField` outside tests/Stellar ctor; `ElectricPotential` only read for cast energy pricing `RunePhysicsTypes.h:346-349` | FIELDS STUB/DEAD for production | Magnetic field physics is island-only; ElectricPotential is not solved by Poisson |
| A23 | 7abb51be | `Source/Game/Runes/RuneEffects.cpp:286,307,376` | `Spark_ChargeDelta`, `TheOne_ChargeDelta`, asset Charge scalar | Charge is a rune matrix scalar produced by rune effects (`RuneMatrix`/`RuneEffects`), not by an EM solver; `FieldState.h:135` gameplay units | PRODUCTION | rune charge source has no coulomb/energy mapping; two charge stores (A25) |
| A24 | 7abb51be | `Source/Game/Materials/MaterialProfile.h:73-118` | `ElectricalConductivity`, `DielectricStrength`, `bIsMagnetic`, `MagnetizationLevel`, `GetEffectiveConductivity` | `GetEffectiveConductivity = max(0, sigma*(1-OxidationLevel))`; `DielectricStrength` stored but never read by physics (rg only data/tests); no permittivity/permeability species fields | DATA/PARTIAL | oxidation is only modifier; dielectric strength unused; catalog values game-scaled |
| A25 | 7abb51be | `Source/Game/Materials/MaterialProfile.cpp:284-289` | `ApplyFieldDelta` | Uses ONLY `Delta.Temperature*dt`; ignores `Delta.Charge`, `Delta.ElectricPotential`, `Delta.MagneticField` | PRODUCTION | field->material coupling only thermal; EM fields do not act on materials via this path |
| A26 | 7abb51be | `Source/Game/Data/MaterialData.cpp:160,169` | CSV loader `dielectric_strength`, `elec` | Reads catalog columns directly into profile floats | DATA | no unit validation; CSV `elec` 0..108 (557 nonzero rows), `dielectric_strength` 0.05..19.99 (5286 rows); not SI S/m or V/m |
| A27 | 7abb51be | `docs/data/materials.csv` (5286 data rows) | catalog | 38 columns; `elec` 36 unique values (4729 zero, max 108), `magic_cond` 6 values, `phystype` 9 classes; no permittivity, permeability, B-H curve, carrier/species, conductivity(T) columns | DATA | 5286 rows are NOT full EM profiles; missing properties must be explicit unsupported/proxy |
| A28 | 7abb51be | `Source/Game/World/ZoneSaveGame.h:74,80-86,152` | `StoredCharge`, `TemperatureK`, `MagnetizationLevel` | Per-body save fields exist; EMNetwork `NodeCharge/NodePotential/Injections/TotalJouleEnergyJ` (`.h:162-179`) are transient maps NOT saved | PARTIAL | world reload loses network potentials/charge/joule ledger; charge continuity across save/load not guaranteed |
| A29 | 7abb51be | `Source/Game/WMS/WmsCopperRuntime.cpp:862,907,1262,1282,1753` | copper runtime mirror | `StoredCharge` mirrored into WMS copper state and applied back via `ApplyContactChargeDelta`; WMS copper-only scoped | PRODUCTION (scoped) | a third copy of charge state (Rune component, EMNetwork NodeCharge, WMS mirror) |
| A30 | 7abb51be | `Source/Game/Physics/physics-gates.json:7-9` | gates C1/C2/C3 | C1-EM1 pass (run-20261121-175213, 7 network tests); C2-EM1b and C3-EM2 listed `code-ready-not-run` with unity-leak halt note; `em-acceptance.json` EM1-3 old run-20261110-172646 | RUNTIME_EVIDENCE partial/UNKNOWN current | do not claim C2/C3 verified from this package; we did not run UE |
| A31 | 7abb51be | `Source/Game/Physics/EMNetworkSubsystem.cpp:26-44,458` | no fields solvers | No Poisson E-field, no magnetostatics/vector potential, no induction/Faraday/diffusion, no charge-density transport, no electrochemistry, no MHD, no FDTD, no GPU path (game-thread timer) | ABSENT | hierarchy must be added as extension contracts, not as lightning spell damage |
| A32 | 7abb51be | `Source/Game/Physics/PhysicalUnits.h:40` | `VacuumPermittivity = 8.854e-12` | SI eps0 truncated to 4 significant digits ("game-scale value"); `SpeedOfLight` present; no mu0 constant in PhysicalUnits | PARTIAL | 2.1e-5 relative offset vs SI eps0; must not mix with SI oracle silently |
| A33 | 7abb51be | `Source/Game/Runes/RunePhysicsComponent.cpp:58` vs `RunePhysicsComponent.cpp:891` | Lorentz uses `F = q v x B` sign | Correct magnetic force sign for positive charge; uses external `StellarField.MagneticField` only; `StoredCharge` decays via `ComputeChargeOutflow` | PRODUCTION (formula correct, units game) | sign verified; no back-reaction/field momentum, fixed external field is an open source reservoir |
| A34 | 7abb51be | `Source/Game/Runes/RuneEffectSolver.cpp:227-240` | `ComputeChargeOutflow` | Exact exponential passive+contact outflow of charge; source/sink channels enumerated in `RunePhysicsTypes.h:549` | PRODUCTION | outflow energy/value not coupled to EMNetwork charge store (separate stores) |

## 2. Rune input -> effect -> save trace (real path)

1. Input: rune chain assembled in `RuneLoadoutComponent` / `RuneCasterComponent`; canonical spell table
   `CanonicalSpells.cpp:39` maps Lightning = `{Ansuz, Fehu}`.
2. Field state: `URuneMatrix::ApplyChain` / `URuneEffectSolver::Solve` (`RuneEffectSolver.cpp:6,109`)
   produce `FFieldState` scalar changes (Temperature, Charge from `RuneEffects.cpp:307` etc.).
3. Cast execution: `URuneEffectSolver::BuildPackage` (`RuneEffectSolver.cpp:160-186`) sets
   `Package.TemperatureDelta`, `Package.ChargeDelta`; `URunePhysicsComponent::ApplyPackage`
   (`RunePhysicsComponent.cpp:216`) clamps `StoredCharge` to +/-1000.
4. Lightning special path: `CanonicalSpells.cpp:86-95` bypasses ChargeDelta and calls
   `UEMNetworkSubsystem::InjectCurrent(Target, 500 A, 0.1 s)` (if a target actor exists).
5. Network tick: `UEMNetworkSubsystem::TickNetwork` -> `StepNetwork(0.1)` -> contact graph from
   `UThermalPropagationSubsystem::GetContactEdges` -> `SolveNetwork` (8 GS sweeps) -> node potentials
   published, edge currents, Joule heat `ApplyHeatEnergy` to endpoints, node charge relaxation.
6. Passive discharge: `URunePhysicsComponent::StepPassive` turns `StoredCharge>10` into arc heat
   (+250/+500 K) on nearest non-contact conductor when `StellarField.TimeRate>0`, zeroing charge.
7. Material response: `AddHeatEnergy`/`ApplyVolumetricHeatEnergy` in `MaterialProfile`; oxidation via
   FI2 path; `HandleMaterialLightning` increments `MagnetizationLevel`.
8. Save/load: `ZoneSaveGame.h` saves per-body `StoredCharge`, temperatures, `MagnetizationLevel`;
   EMNetwork maps (`NodeCharge`, `NodePotential`, Joule counters, pending injections) are transient.

Missing on this path (no implementation found): Poisson/Gauss E-field and charge density; D/B/H
polarization magnetization; induction EMF; Lorentz force from production field (MagneticField never
written); conductivity temperature dependence; dielectric breakdown; electrolyte/species transport;
mechanical/electrochemical coupling; field energy; source ledger for EMNetwork injections; GPU.

## 3. Data audit (catalog, read-only)

`Game/docs/data/materials.csv`: 5286 data rows + header, 38 columns (BOM on first column).
- `elec`: nonempty 5286, 36 distinct values, 4729 zeros, 557 >0, max 108, median of positive 15.
  Clearly gameplay/index values (not S/m: real copper 5.8e7; code default Copper 5.8, Iron 1.0).
- `dielectric_strength`: 5286 values, 0.05..19.994, all >0; never read by physics code (A24).
- `magic_cond`: 6 distinct values 0.3..2.0; CANON says Affinity is authoritative and MagicalConductivity
  is a derived cache; not consumed by EMNetwork.
- `phystype` 9 classes, `category` 20 classes; EMNetwork `ClassifyMaterial` matches only 13 FNames.
- Absent columns: permittivity, permeability/susceptibility, B-H curve, conductivity(T), carrier
  density/species, electrolyte composition, breakdown field in V/m, electrochemical potentials.
These are UNSUPPORTED / explicit proxy (documented in `MATERIAL_PROPERTY_MATRIX.json`); no values
were invented or added to the catalog.
