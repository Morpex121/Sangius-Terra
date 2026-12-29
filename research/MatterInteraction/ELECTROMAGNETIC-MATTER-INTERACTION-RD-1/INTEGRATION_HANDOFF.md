# INTEGRATION_HANDOFF — Codex handoff (ELECTROMAGNETIC-MATTER-INTERACTION-RD-1)

Ничего не мержено/не запушено; runtime не активирован; production-файлы не изменялись.
Порядок подключения — по этапам, каждый этап с критериями и откатом.

## 1. Ownership matrix (предложение, не ратификация чужих контрактов)

| System | Owns | Reads (snapshot) | Writes via adapter (default-OFF) |
|---|---|---|---|
| EM (new) | charge/current owner, field patch state, magnetic sources, EM ledger, event epoch | material profile (unit-tagged), contact graph (read-only) | Joule deposit plan -> MaterialThermal; force DTO -> SMS/Chaos |
| AM / SPF unified matter | material state, enthalpy, phase, temperature, species baseline | EM charge if material owns charge in future | receives atomic Joule commit with event id |
| SMS / Matter structural | stress/strain, fracture, mechanics | force DTO | applies external impulse/force through existing channel |
| MaterialThermalCore / ThermalPropagation | heat capacity, enthalpy, phase plateau, contact graph | — | receives `ApplyHeatEnergy`/plan; must be exactly-once |
| Water / REST / DFSPH | water volume/SPH (stepping OFF; do not change) | salinity/conductivity proxy if available | no SPH activation here; adapter proposed E11 only |
| Character | player/capsule/input/movement | dash/double-jump preserved | none |
| WMS | copper-only scoped mirror (`WmsCopperRuntime`) | EM charge snapshot | mirror must be read-only after migration; currently notifies |
| WGS / ARS / SAR / TerraLab R3 | world/visual/audio/play layers | — | not touched; no new couplings ratified |
| WorldSim / save | versioned save/load of body fields | EM snapshot candidate | add versioned snapshot/migration in save plan |
| Runes (`RuneMatrix`, `RuneEffectSolver`, `CanonicalSpells`) | rune combos, cast packages, source policy | material/EM state snapshot | Lightning call site becomes adapter to ledgered source (flag OFF keeps old) |

Правила: единый владелец заряда/тока; никаких копий состояния; не менять `RuneMatrix.cpp` пары/тройки и
`RuneFieldChaos` без владельца; не вводить иммунитеты/лимиты игрока; бюджет меняет представление/backlog.

## 2. Patch points (реальные символы base 7abb51be)

1. `Game/Source/Game/Physics/EMNetworkSubsystem.cpp:98` `EMNetwork::SolveNetwork` — заменить/дополнить
   solver (banded/sparse/PCG) с residual gate; сохранить API или добавить `FEMNetworkSolution::Status`;
   убрать/перевести в диагностику clamp `.cpp:175`.
2. `EMNetworkSubsystem.cpp:458-526` `StepNetwork`: ground nodes -> явный reservoir ledger; Joule -> план
   `PlanJouleDeposit` с dedup; не депонировать дважды; убрать split E/2 для идеального pin без ledger.
3. `EMNetworkSubsystem.h:162-179` TMap state -> versioned snapshot + generation; `Deinitialize` не
   должен терять accepted ledger (сохранение через World/save).
4. `Game/Source/Game/Magic/CanonicalSpells.cpp:16-17,86-95` — Lightning -> `FEmRuneSource` adapter
   (энергия/заряд из бюджета), старый 500 A/0.1 s под feature flag OFF по умолчанию.
5. `Game/Source/Game/Runes/RunePhysicsComponent.cpp:56` `ComputeLorentzForce`, `.cpp:510`
   `ApplyLorentzForce` — единицы заряда (C) и B (T, источник с ledger/DTO); оставить формулу знака.
6. `RunePhysicsComponent.cpp:531-585` `StepPassive` lightning arcs и `RuneChargeMaterial.h:25`
   `ArcHeat` — убрать fixed Kelvin deltas/двойной нагрев; заменить energy ledger deposit.
7. `RunePhysicsComponent.cpp:924` `ApplyContactChargeDelta` — убрать hard clamp ±1000 (state loss);
   вместо этого backlog/статус/отказ per EM_CONTRACT.
8. `RunePhysicsComponent.cpp:957` `HandleMaterialLightning` — оставить как GAMEPLAY scalar (не B-H).
9. `FieldState.h:147-150` `MagneticField/ElectricPotential` — ввести реального владельца/сэмплер полей
   (patch/dipole); не писать в тот же struct без ownership.
10. `Materials/MaterialProfile.h:73-118`, `MaterialProfile.cpp:284` `ApplyFieldDelta` — расширить
    профиль unit-tagged опциями (default: никаких новых значений); не читать `elec` как SI S/m.
11. `World/ZoneSaveGame.h:74-152` — добавить EM snapshot candidate versioned; миграция.
12. `WmsCopperRuntime.cpp:862,907,1262,1282` — перевести mirror в read-only.

## 3. Этапы подключения (phased plan)

- **Stage 0 (this package)**: audit/spec/experiments/C++/HLSL candidates; no runtime. Gate: verifier
  manifest PASS, all experiments raw PASS, 17/17 mutants killed, 16/16 negative controls safe.
  Rollback: delete package/commit only (nothing production touched).
- **Stage 1 (Codex local compile + CPU unit tests, no runtime)**: скомпилировать `src/cpp/EmTests.cpp`
  (C++17 standalone) и добавить в будущий native пакет; criteria: golden tests PASS, BUILD/TEST_EXECUTION
  recorded; rollback: revert candidate files.
- **Stage 2 (read-only integration probes)**: адаптеры default-OFF: единый charge snapshot, EM solver
  заменён в тестовом harness; критерии: C1-EM1 регрессия зелёная, новые тесты E02/E03/E04 analogues
  на реальных узлах, no state change for negative controls; rollback: flag OFF.
- **Stage 3 (alpha slice minimal TerraLab)**: rune source ledger -> conductor/insulator -> Joule ->
  magnet dipole -> simple induction, один локальный патч; критерии: closed ledger <=1e-6, Joule once
  (dedup), no clamp state loss, save/load roundtrip, runtime evidence PIE/RHI; rollback: feature flag.
- **Stage 4 (extension)**: electrochemistry transport adapter (E09) к MatterReactionCore, adaptive
  patches (E13) под нагрузкой; deferred unless owner approves.
- **Stage 5 (deferred)**: MHD (E11) с DFSPH/REST adapter только после закрытия SPH=mixed-resolution
  ограничений (не активировать SPH), plasma/FDTD (E10/E12) — контракты уже есть, реализации нет.

## 4. Failure policy / save-load / rollback

- Любая ошибка валидации -> статус, состояние не меняется (E15 controls). Stale/duplicate -> reject.
- Ledger закрывается по каналам source/thermal/elastic/loss; residual логируется; при расхождении > порога
  транзакция не коммитится.
- Save/load: snapshot(version, epoch, charge owner, patch, ledger, seen window) + миграция; после load
  события с generation < loaded epoch отклоняются (E14 stale/duplicate).
- Budget: adaptive cap/backlog, deferred events записываются, состояние не теряется.

## 5. Что Codex запускает первыми (тесты по порядку)

1. `python scripts/run_all.py` (полный CPU runner, ~35 s) и `python scripts/verify_manifest.py`.
2. `python -m unittest discover -s tests -v` (golden fixtures + frozen criteria + mutants + controls).
3. После разрешения компиляции: `cl /nologo /std:c++17 /EHsc /I src\cpp src\cpp\EmTests.cpp` (или
   аналог в составе native package) — ожидается ALL PASS; до этого BUILD=NOT_RUN.
4. Далее по одному: E02 layered+contact, E04 Joule/dedup/rollback, E07 RL/Faraday, E06 Boris,
   E14 coupled ledger, E15 negative controls на реальных структурах; затем интеграционные тесты
   Stage 2/3 под UE automation (не в этом пакете).

## 6. Что можно отложить без изменения фундаментального контракта

E05e нелинейная B-H (нет данных), E09 реальная электрохимия (synthetic only), E10 плазма/PIC,
E11 полная MHD/DFSPH adapter, E12 production FDTD/оптика, E13 multi-patch distributed load,
GPU compute path (source-only). Контракт владения/ledger/валидации остаётся тем же.

## 7. Qwen brief (кратко)

- Top risks: (1) unit conflation game-scale conductivity/gameplay charge vs SI (RC-01);
  (2) fixed 8-sweep GS without residual gate + ±1000 V clamp (RC-02);
  (3) three charge stores and no save of network state (RC-05/07);
  (4) ground infinite sinks/no source ledger + instant Kelvin arcs (RC-03/06);
  (5) catalog missing permittivity/permeability/BH/T-dependence (RC-08);
  (6) MagneticField has no production writer (RC-04); (7) external exact commits unknown & some
  licenses UNVERIFIED; no code copied; (8) C++/HLSL not compiled/tested; no GPU/UE runtime evidence;
  (9) adaptive ratio criterion is sensitive to mesh/error definition (documented SPEC correction);
  (10) production EM gates C2/C3 code-ready-not-run with unity-leak blocker — not verified here.
- Exact SHAs: base `7abb51be6d543091abc9835c6a63f0f2b225ccae`; context branches listed in SOURCE_MAP.md;
  package manifest pins every file SHA256 + git blob SHA1.
- Files: see manifest.json; main docs REPORT.md, CURRENT_SYSTEM_AUDIT.md, EM_CONTRACT.md.
- Commands: `python scripts/run_all.py`, `python -m unittest discover -s tests -v`,
  `python scripts/verify_manifest.py`.
- Criteria: frozen SPEC.json; raw results raw/experiment_results.json, raw/mutants.json,
  raw/negative_controls.json, raw/benchmarks.json.
- 10 most dangerous checks: unit/SI scaling; Kirchhoff residual; energy ledger double deposit; state
  mutation on error/stale/duplicate; phase plateau/double heat; Lorentz/Faraday sign; diffusion skin
  depth; CFL/energy in FDTD; adaptive conservative interface; save/load charge continuity.
