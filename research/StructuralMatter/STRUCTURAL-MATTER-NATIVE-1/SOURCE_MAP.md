# SOURCE_MAP — STRUCTURAL-MATTER-NATIVE-1

Baseline: `7abb51be6d543091abc9835c6a63f0f2b225ccae` (branch
`terralab/structural-matter-native-1`, worktree
`C:/Users/Hasee/Desktop/projekt/Game-StructuralMatterNative-1`).
База — центральный integration HEAD; `edf378e7` — её предок; `18f305ca` — manifest
`MATTER-INTERACTION-RD-1`, не structural.

## 1. RD-пакеты (read-only, git show на точных SHA)

| Пакет | SHA / указатель | Что использовано | Лицензия/provenance |
|---|---|---|---|
| STRUCTURAL-MATTER-RD-1 | `f9d4885e6f6010cd467822e34b68e040c920bd8d` (content `58eee1ce`) | SPEC, contract-candidate, результаты, prior-art | собственный RD-прототип проекта; self-review; BLOCKED_REVIEW |
| STRUCTURAL-MATTER-RD-2 | `cd4ef79000e6faf0c218873d0d374866a318cf06` (content `87a038b0`) | `fem.py` (`box_mesh` L18, `tet_B` L65, `assemble_stiffness` L92, `element_stress` L168, `solve_thermoelastic` L193), `damage_fem.py` (`exact_epsc` L~40), `pd2.py` (`build_strip2` L98, `state_based_force` L821, `solve_state_based_linear` L865, `local_stress_from_displacement` L1079), результаты HIGH-02..05 | собственный RD-прототип; GPL/AGPL код не копировался |
| STRUCTURAL-MATTER-RD-3 | `51b708d01fa02fc25f1c6ddbb5b1da6b23342b49` | `SmsCore.hpp`, `sms_core.py`, METHOD/CONTRACT-DELTA, Gate B FAIL | собственный RD; не редактировался |
| SMS-RD1-RD2-REMEDIATION-1 | `0313e4ebf0d18251c3908dcce2105a9e6d46e231` (content `d2152ab1`) | `rem_oracles.py` (`lattice_crossing_oracle` L6, `state_based_virial_stress` L100, `thermo_shock_c4e_fixed` L132), `rem_c.py` (`run_state_based_checks`), `damage_fem.exact_epsc`, `FINDINGS-CLOSURE.json` HIGH-01..07 | собственный remediation; independent review внутри пакета `REVIEW_PENDING` |
| STRUCTURAL-REFERENCE-RD-1 | `61db3d35...`, content `951014b8`; SPEC V1 `3adc308a`, V2 `ceb71d2e` | `common.py`, `oracles.py`, `lattice.py` (`bond_stiffness_from_E` L~47, `affine_patch_test`, `cantilever_test`, `sent_geometry`, `fracture_lattice`), `nodebeam.py` (`NodeBeamSystem`, `run_impact`), `fem.py` (`Q4Mesh`, `epsc_from_energy_consistency`, `fem_fracture`), `peridynamics.py`, `connectivity.py`, `lifecycle.py`, `experiments.py` E1–E7, `results/raw/E1..E7`, `tests/run_mutations.py` | независимый CPU-прототип проекта; E3 FAIL сохранён; отчёт REPORT.md указывает REVIEW_PENDING |
| Independent audit SMS RD1/RD2 | `C:/Users/Hasee/AppData/Local/Temp/opencode/sms-audit/INDEPENDENT-REPORT-SMS-RD1-RD2.md` (2026-12-20), verdict `BLOCKED_REVIEW` | HIGH-01 EOL/manifest, HIGH-02 PD nominal area/overdrive, HIGH-03 FEM epsc/D-law, HIGH-04 velocity ledger, HIGH-05 state-based affine, HIGH-06 C4e tautology, HIGH-07 calibration oracle | read-only temp audit; в репозиторий не копировался |

Внешние reference-проекты (Rigs of Rods GPL-3.0, Cortex AGPL-3.0, BeamNG/Teardown
closed): по SOURCE_MAP/LICENSE_MATRIX RD-пакетов использованы только алгоритмические
принципы/документированные факты; исходный код/ассеты не копировались.

## 2. Существующие компоненты проекта (read-only, @7abb51be)

| Путь:строка | Символ/смысл | Использование в задаче |
|---|---|---|
| `Game/Source/Game/Physics/PhysicalUnits.h:11,18,20,23,31` | `CmPerM`, `ForceToUE`, `EnergyToUE`, `ImpulseToUE`, `StandardGravity` | граница SI↔UE; SMS core только SI, конверсия не дублируется |
| `Game/Source/Game/Materials/MaterialProfile.h:122-123` | `GetYoungModulusPa`, `GetTensileStrengthPa` | существующий источник свойств; в задаче не редактировался, SMS читает через DTO/будущий SPF resolver |
| `Game/Source/Game/Runes/SliceRouter.h:25` | `TrySlice` | Chaos/cut путь; не изменялся |
| `Game/Source/Game/Materials/FractureGC.h:20,90,140,153` | `MaxFragmentsPerObject`, `FractureGCPlanarCut`, `FractureGCRuntimeCut`, `FractureGCProductionFracture` | Chaos/GC путь; не изменялся, SMS не дублирует body |
| `Game/Source/Game/Central/SupportLossStand.h` / `.cpp:18,49,114` | `ASupportLossStand`, `TL.Support`, `SMS_ACTION` | стиль тестового стенда; существующий SMS-стенд не тронут |
| `tools/central/sms/support.hpp:7,9,10,21,27` | `TerraSupportLab::Beam/Support`, `detach`, `step` | существующая 1D guided-beam модель; не тронута, новая реализация не является её заменой |
| `Game/Source/Game/World/SimLoadGovernor.h:44-45` | `FrameBudgetMs`, `CalmP95Ms` | границы бюджета; SMS только read-only counters/token, не actuator |
| `Game/Source/Game/Runes/RuneShallowWaterSubsystem.h:189` | `WakeOnBody` | AM water внешний владелец; не изменялся |
| `Game/Source/Game/WMS/WmsCopperRuntime.h:5-12` | TT5 Copper runtime | durable провайдер structural отсутствует; SMS mapping только proposed |
| `Game/Source/Game/Game.Build.cs` | module build | не изменялся; новые `.cpp` в `Source/Game/SMS/` подхватываются штатным module glob (подлежит подтверждению первым разрешённым build) |

## 3. Новые файлы реализации (ветка `terralab/structural-matter-native-1`)

| Путь:строка | Символ | Provenance |
|---|---|---|
| `Game/Source/Game/SMS/SmsTypes.h:223,261` | `SmsSelectModel`, `SmsValidateProblem`, DTO/ledger | новый локальный контракт; SI, fail-closed |
| `Game/Source/Game/SMS/SmsHash.h:42` / `SmsHash.cpp:143` | `SmsHashWithLfPolicy`, `SmsCompareHashRecord` | HIGH-01 policy; portable SHA-256 |
| `Game/Source/Game/SMS/SmsOracles.h:73,95` / `SmsOracles.cpp:197,282` | `SmsCrossingDensityOracle`, `SmsExactEpscCrackBand`, `SmsExactOneElementDissipation`, `SmsLatticeElasticConstants`, `SmsTimoshenkoCantilever` | RD reference oracles.py / RD-2 damage_fem.py / rem_oracles.py, перенос на C++ |
| `Game/Source/Game/SMS/SmsSparse.h:62` / `SmsSparse.cpp:66` | `SmsSolveDirichlet` | новый RCM+skyline Cholesky; заменяет scipy spsolve |
| `Game/Source/Game/SMS/SmsNodeBeam.h:123` / `SmsNodeBeam.cpp:171` / `SmsNodeBeamImpact.cpp:12` | `FSmsNodeBeamSystem::StepYoshida`, `StepVerlet`, `SmsRunImpact` | RD reference nodebeam.py; V2 Yoshida-4 + Velet для диссипации |
| `Game/Source/Game/SMS/SmsLattice.h:38,101` / `SmsLattice.cpp:135` / `SmsLatticeFracture.cpp:76` | `SmsTriangularGeometry`, `SmsLatticeAffinePatch`, `SmsSolveCantileverMesh`, `SmsSentGeometry`, `SmsFractureLattice` | RD reference lattice.py; улучшенный work-ledger (CHANGED_LEDGER) |
| `Game/Source/Game/SMS/SmsFEM.h:74,107` / `SmsFEM.cpp:330` / `SmsFEMFracture.cpp:166` | `FSmsQ4Mesh`, `SmsFemAffinePatch`, `SmsFemCantilever`, `SmsBuildFemSentMesh`, `SmsFemFracture` | RD reference fem.py (V1 source model), Q4 -> skyline |
| `Game/Source/Game/SMS/SmsFEMPostPeak.cpp:14` | `SmsFemPostPeakCandidate` | экспериментальный test-only continuation; `EXPERIMENTAL_UNVERIFIED/BLOCKED` |
| `Game/Source/Game/SMS/SmsPeridynamics.h:42,68` / `SmsPeridynamics.cpp:63` / `SmsStateBasedPD.cpp:261` | `SmsPdAffinePatch`, `SmsPdCantilever`, `SmsRunStateBasedAffineCheck` | RD reference peridynamics.py; RD-2 pd2.py/rem_oracles.py state-based |
| `Game/Source/Game/SMS/SmsThermal.h:27` / `SmsThermal.cpp:122` | `SmsThermoShockC4eFixed` | RD remediation rem_oracles.py thermo_shock + RD-2 fem.py 3D tetra; HIGH-06 |
| `Game/Source/Game/SMS/SmsConnectivity.h:9` / `SmsConnectivity.cpp` | `SmsComponentsFull`, `FSmsLocalGraphConnectivity`, `FSmsLocalVoxelConnectivity` | RD reference connectivity.py, C++ перенос |
| `Game/Source/Game/SMS/SmsFragments.h:42,59` / `SmsFragments.cpp:10,74` / `SmsLifecycle.cpp` | `SmsAggregateFragments`, `SmsConservationFromEdges`, `SmsDiskCollision`, `FSmsLifecycleManager`, `FSmsFragmentRegistry::TryCommitSplit` | RD reference lifecycle.py + новые transaction/stale/token DTO |
| `Game/Source/Game/SMS/SmsCriteria.h:13,18` | `SmsCriteriaAffine`, `SmsCriteriaE2`, `SmsCriteriaE3Series`, `SmsCriteriaE4Baseline`, `SmsResidualToE0`, `SmsClassifyVelocityLedger` | замороженные критерии SPEC для позитивных/мутационных тестов |
| `Game/Source/Game/SMS/SmsTests*.cpp` | 16 automation tests `Game.SMS.Native.*` | E1–E7 + HIGH-01..07 + mutation negative cases; guarded `WITH_DEV_AUTOMATION_TESTS` |

## 4. Явные не-переносы / границы

- Не реализованы как production: адаптивные coarsen/refine, 2D hybrid FEM↔PD,
  phase-field/cohesive, ghost dynamic, полный динамический state-based PD velocity-ledger
  (HIGH-04 helper/E0-нормировка + NB ledger перенесены; полный 30000-шаговый сценарий —
  вне scope/не запускался), WMS/ARS/SAR/SPF runtime bridges, Chaos dispatcher.
- Внешние RD-прототипы не редактировались; production Source/Config/Content не менялись.
