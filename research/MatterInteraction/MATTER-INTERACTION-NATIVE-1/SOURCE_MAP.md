# MATTER-INTERACTION-NATIVE-1 — SOURCE_MAP

Access date: 2026-12-24. Classes: `SOURCE_VERIFIED` = pinned SHA + path/symbol/lines;
`OBSERVED` = git/tool evidence; `PROVENANCE_RD` = read-only RD package pointer;
`PROPOSED` = new local dormant code; `HYPOTHESIS` = advisory/not measured.

## Preflight / git evidence

- Central integration HEAD found by `git worktree list` + `git log`: branch
  `codex/central-integration-1`, worktree `C:/Users/Hasee/Desktop/projekt/Game-CentralIntegration`,
  commit `7abb51be6d543091abc9835c6a63f0f2b225ccae` (2026-12-21 17:00:44). `master` is older
  `edf378e7f6949f5e3a51b5ea863ffaf34461367d`. Ancestry checks: `git rev-list --count
  edf378e7..7abb51be = 443`, `7abb51be..edf378e7 = 0`.
- Parallel native tasks observed at the same agreed SHA during preflight:
  `terralab/character-physics-native-1` = `7abb51be6d54...`, `terralab/am-numerical-core-native-1`
  = `7abb51be6d54...` (later advanced independently; this task stays on the agreed base).
- This task worktree: `C:/Users/Hasee/Desktop/projekt/Game-MatterInteraction-Native-1`, branch
  `terralab/matter-interaction-native-1`, HEAD/base `7abb51be6d543091abc9835c6a63f0f2b225ccae`,
  created with `git worktree add -b ... 7abb51be`. `git status --short` before edits: clean
  (only the new untracked directories appeared after creation).
- RD source package: worktree `C:/Users/Hasee/Desktop/projekt/Game-MatterInteraction-RD-1`,
  branch `terralab/matter-interaction-rd-1`, HEAD `becf3ed7768305ee001b4a19493574fd937ed30e`
  (descendant of `1c234eb5` and `18f305ca`); package path `Game/docs/MATTER-INTERACTION-RD-1/`;
  read-only, not cherry-picked, not edited.
- Build/UE/UBT/GPU/Monolith/tests: NOT executed (source-only regime). Only file
  read/write, git, Python hashing/manifest verification and static text checks were run.

## Local project interfaces read on baseline 7abb51be (read-only)

| ID | Claim / interface | Path:line | Class |
|---|---|---|---|
| LOC-01 | `FMaterialProfile` enthalpy/phase owner; `EnthalpyJPerKgAtTemperature`, `GetStateFromEnthalpy`, `AddHeatEnergy` | `Game/Source/Game/Materials/MaterialProfile.h:27,128,132,135`; `.cpp:40,122,158,222` | SOURCE_VERIFIED |
| LOC-02 | `MakeWaterProfile()` delegates all fields to generated `TerraWaterCatalog` | `Game/Source/Game/Materials/MaterialProfile.h:174`; `Materials/TerraWaterCatalog.h:3,11,13` | SOURCE_VERIFIED |
| LOC-03 | `UMaterialStateComponent` owns profile/mass/heat sink; `ApplyHeatEnergy`, `ApplyVolumetricHeatEnergy`, `UpdateBurning` | `Materials/MaterialStateComponent.h:19-107`; `.cpp:89,99,132` | SOURCE_VERIFIED |
| LOC-04 | Chaos contact graph `UThermalPropagationSubsystem`, 0.25 s timer, `ThermalConductionScale = 20000.0f`, `ApplyPair` equation | `Materials/ThermalPropagationSubsystem.cpp:34,37,555,562`; `.h:17-98` | SOURCE_VERIFIED |
| LOC-05 | Contact reactions timer 0.25 s, gameplay fire radius 3000 cm / +20 K / cap 24 | `Materials/MaterialContactReactions.cpp:16,104,105,109` | SOURCE_VERIFIED |
| LOC-06 | Hard-coded `MaterialReactions` table (name-keyed, no atom ledger) | `Physics/MaterialReactions.cpp:4,64` | SOURCE_VERIFIED |
| LOC-07 | Fields/environment: `FFieldState`, `FEnvironmentState`, `GetHeatCapacity`, `GetConductivity`; `FRuneEffectPackage` | `Runes/FieldState.h:97,197,201,210`; `Runes/RunePhysicsTypes.h:658`; `Runes/RuneEffectSolver.cpp:73` | SOURCE_VERIFIED |
| LOC-08 | Field coverage/resolution: `ECoverage`, `ClassifyCoverage`, `CrossesPhaseTransition`, `SplitByFieldBoundary`, ledger `QFieldJ` | `Runes/FieldResolution.h:13,22,46,72`; `.cpp:48,83,95,139` | SOURCE_VERIFIED |
| LOC-09 | Water/SPH owner: `WaterSph::FVolume`, tiers/caps, latent pin `350016`, production stepping OFF | `Runes/WaterSphCore.h:13,49,114`; `Game/docs/NEXT.md` | SOURCE_VERIFIED |
| LOC-10 | Budget governor `USimLoadGovernorSubsystem`, frame p95 target 33.3 ms | `World/SimLoadGovernor.h:37,44` | SOURCE_VERIFIED |
| LOC-11 | Terrain lake sparse thermal cells/freeze-thaw sync | `Terrain/StTerrainLakeVolume.h:25,43,108` | SOURCE_VERIFIED |
| LOC-12 | WMS envelope schema/provider copper-only constants | `WMS/wms_envelope.h:9,10` | SOURCE_VERIFIED |
| LOC-13 | ARS read-only snapshot port / contracts | `ARS/ArsContracts.h:140,151` | SOURCE_VERIFIED |
| LOC-14 | SI constants and UE cm boundary conversions (`MolarGasConstant = 8.314462618`) | `Physics/PhysicalUnits.h:9,36` | SOURCE_VERIFIED |
| LOC-15 | Water catalog generated from `materials.csv`: latent 350016, cp_s 2217, cp_l 4217, t_melt 273.0, t_boil 373.0 | `Materials/TerraWaterCatalog.h:3-14` | SOURCE_VERIFIED |
| LOC-16 | SPF reference `spf::em::SpatialThermal` limits (100000 cells / 500000 edges / 1000000 substeps / safety 0.5) | `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework/Core/include/spf/SpatialThermal.h:14-20` | SOURCE_VERIFIED / PROVENANCE_RD |
| LOC-17 | RD frozen SPEC/E-values and review trail | `Game/docs/MATTER-INTERACTION-RD-1/SPEC.json`, `SPEC.md`, `evidence/independent-review.md` in RD worktree at `becf3ed7` | PROVENANCE_RD |

## RD → native C++ provenance (all new, namespace `MatterNative`, SI doubles)

| Source RD module (becf3ed7) | Native C++ file | Units / notes |
|---|---|---|
| `src/matter_rd/common.py` (`Refused`, `digest`, tolerances) | `Materials/Matter/MatterTypes.h` | refusal enum/result; deterministic FNV-1a over double bits (not a cryptographic digest; tests compare equality only) |
| `src/matter_rd/thermal.py` (`EnthalpyMaterial`, `PhaseCV`, `conduction_1d_cn`, `analytic_cosine`, `OpenThermalBoundary`) | `Materials/Matter/MatterThermalCore.h/.cpp` | K, J, J/(kg K), W/(m K), W/K, m, s; graph/ledger/field event added locally per task |
| `src/matter_rd/gas.py` (`GasVolume`, `GasChain`) | `Materials/Matter/MatterGasCore.h/.cpp` | m^3, K, mol, Pa, mol/(Pa s); `R = PhysicalUnits::MolarGasConstant` |
| `src/matter_rd/reaction.py` (`ATOMS`, `MOLAR_MASS_G`, `Reactor`, `FireCascade`) | `Materials/Matter/MatterReactionCore.h/.cpp` | local DTO tables only; CH4/O2/CO2/H2O/N2 + C/H/O/N; cascade `GAMEPLAY_ABSTRACT` |
| `src/matter_rd/active.py` (`DiffusionGrid`, `hot_grid`) | `Materials/Matter/MatterActiveCoarseCore.h/.cpp` | 2D 64x64 / chunks 8; budgeted continuation added |
| `src/matter_rd/coarse.py` (`FineVolume`, `coarsen`, `refine`, closure, gradient loss) | `Materials/Matter/MatterActiveCoarseCore.h/.cpp` | m^3, kg, J, K; doubles |
| `src/matter_rd/order.py` (`ArchivedChain`, `NaiveInplaceChain`, orders) | `Materials/Matter/MatterOrderCore.h/.cpp` | seed orders exact Python `random.Random(seed).shuffle(range(32))` constants in `FIXTURES.json` |
| `tests/test_matter_rd.py` + `exp_e*.py` | `Materials/Matter/MatterNativeCoreTests.cpp`, `MatterNativeAdapterTests.cpp` | thresholds from `SPEC.json`; UE automation test names `Game.Materials.Matter.*`; NOT RUN |
| `INTEGRATION_HANDOFF.md` (Gate D proposals) | `Materials/Matter/MatterAdapters.h/.cpp` | read-only snapshots + dormant commit adapter; no production call site |

No external code, assets or data were copied. External references in the RD package
(TPT GPL-3.0 `302ef02a...`, SS14 MIT/CC-BY-SA `d42c9c4e...`, RobustToolbox GPLv3/MIT
`e78a51d5...`) remain algorithmic-principle provenance only; see
`Game/docs/MATTER-INTERACTION-RD-1/LICENSE_MATRIX.md` in the RD worktree. Native code was
written from the local RD Python prototype and local project interfaces only.

## New code inventory (PROPOSED, dormant)

- `Game/Source/Game/Materials/Matter/MatterTypes.h` — types/hash/mutation enum.
- `Game/Source/Game/Materials/Matter/MatterThermalCore.{h,cpp}` — enthalpy CV, CN slab,
  conservative thermal graph with ledger + field event.
- `Game/Source/Game/Materials/Matter/MatterGasCore.{h,cpp}` — gas CV chain, ideal gas,
  conservative archived substeps, open-boundary ledger, transactional injection.
- `Game/Source/Game/Materials/Matter/MatterReactionCore.{h,cpp}` — local chemistry fixture,
  stoichiometric reactor, element ledger, abstract cascade.
- `Game/Source/Game/Materials/Matter/MatterActiveCoarseCore.{h,cpp}` — active-chunk grid +
  dirty-frontier budgeted continuation, conservative coarsen/refine.
- `Game/Source/Game/Materials/Matter/MatterOrderCore.{h,cpp}` — archived vs naive order.
- `Game/Source/Game/Materials/Matter/MatterAdapters.{h,cpp}` — material/field/SMS/owner/WMS/ARS/
  SAR proposals + local coupling mailbox.
- `Game/Source/Game/Materials/Matter/MatterNativeCoreTests.cpp`,
  `MatterNativeAdapterTests.cpp` — `#if WITH_DEV_AUTOMATION_TESTS` tests.

No shared/existing file, registry, Build.cs, Config, Content or .uproject was edited.
