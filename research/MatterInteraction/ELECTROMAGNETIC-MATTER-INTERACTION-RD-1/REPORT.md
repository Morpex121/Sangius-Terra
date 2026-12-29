# REPORT — ELECTROMAGNETIC-MATTER-INTERACTION-RD-1

Ветка: `terralab/electromagnetic-matter-interaction-rd-1`; worktree:
`C:/Users/Hasee/Desktop/projekt/Game-ElectromagneticMatterRD1`.
База: `codex/central-integration-1` @ `7abb51be6d543091abc9835c6a63f0f2b225ccae` (ancestry к `edf378e7`
проверен). Изменения ТОЛЬКО в `Game/docs/ELECTROMAGNETIC-MATTER-INTERACTION-RD-1/`. Production-файлы,
`Build.cs`, `Config`, `Content`, `.uproject` не менялись. Ничего не мержено/не запушено; runtime не
активирован. Компиляция C++/HLSL/UBT/UHT/UE Editor/cook/GPU/RHI не запускались.

## 1. Что уже есть (факт, base 7abb51be)

- `Physics/EMNetworkSubsystem.*`: квазистатическая резистивная сеть поверх контактного графа
  (`SolveNetwork` — 8 фиксированных Gauss-Seidel sweeps, clamp ±1000 В, шаг 0.1 с на game thread),
  джоулев нагрев `G*dV^2*dt` с делением E/2 на концы рёбер, заряд узла `InjectAndRelaxCharge`
  (точный экспоненциальный шаг), `InjectCurrent`.
- `Magic/CanonicalSpells.cpp`: Lightning `{Ansuz, Fehu}` -> `InjectCurrent(Target, 500 A, 0.1 s)`
  (комментарий «tuning placeholder»); отдельный бюджет `CastPhysicsLightningAmperes` (2 Ω, 0.043) не
  соединён с этим вызовом.
- `Runes/RunePhysicsComponent.*`: `StoredCharge` (gameplay units, clamp ±1000), Лоренц
  `Charge*Cross(Velocity,MagneticField)`, `ApplyContactChargeDelta`, `StepPassive` разряд при
  `|StoredCharge|>10` через `ArcHeat` с фиксированными +250/+500 K без энергетического ledger,
  `HandleMaterialLightning` -> `MagnetizationLevel++`; `RuneChargeMaterial.h` — безразмерная контактная
  проводимость и `ArcHeat`.
- `Runes/FieldState.h`: `MagneticField` (T) без production-писателя; `ElectricPotential` (clamp ±1000)
  читается только для цены каста; `ApplyFieldDelta` в `MaterialProfile.cpp:284` использует только
  Temperature, игнорируя Charge/E/B.
- `Materials/MaterialProfile.h`: `ElectricalConductivity`, `DielectricStrength` (не используется
  физикой), `bIsMagnetic`, `MagnetizationLevel`; нет permittivity/permeability/BH/conductivity(T)/species.
- Каталог `docs/data/materials.csv`: 5286 строк, 38 столбцов; `elec` 0..108 (4729 нулей, 557 >0, 36
  уникальных значений, медиана положительных 15), `dielectric_strength` 0.05..19.99 (всего 2787
  уникальных), `magic_cond` 6 значений. Это НЕ SI-профили и НЕ полные EM-свойства.
- Save/load: `ZoneSaveGame.h` хранит `StoredCharge`, температуры, `MagnetizationLevel`; состояния
  EMNetwork (NodeCharge/NodePotential/Injections/Joule) не сохраняются. WMS copper-only зеркалит
  `StoredCharge` (третий владелец заряда).
- Gates: `physics-gates.json` C1-EM1 pass (run-20261121-175213); C2-EM1b/C3-EM2 «code-ready-not-run»
  с unity-leak блокером; `em-acceptance.json` — старые EM1–3 (run-20261110-172646). Runtime evidence
  этого пакета не добывалось.

Подробно: `CURRENT_SYSTEM_AUDIT.md` (34 наблюдения), `ROOT_CAUSE_MATRIX.json` (10 корневых причин).

## 2. Что отсутствует

Нет Poisson/Gauss поля, charge density, D/H/polarization/magnetization, индукции/Фарадея, магнитной
диффузии, электрохимии/species, MHD, FDTD, GPU-пути для EM; нет единого владельца charge/current; нет
закрытого энергетического ledger источника рун/Joule; нет temperature-dependent conductivity;
`DielectricStrength` не участвует в физике. Ничего из этого не заявляется как закрытое.

## 3. Какой solver выбран

Иерархия (MODEL_COMPARISON.md): **graph-first + local field patches** для alpha:
MNA/contact graph (E03) <-> локальный EQS-проводящий патч (E02/E13) <-> тепловой Joule ledger
(E04/E14) + магнитостатика диполей/катушек (E05) + Boris/Lorentz DTO (E06) + coenergy электромеханика
(E08) + RL/Faraday и 1D magnetic diffusion (E07); электрохимия Nernst-Planck/SG (E09) — расширяемый
контракт; breakdown-канал (E10) — GAMEPLAY_ABSTRACT; Hartmann low-Rm MHD (E11) и 1D FDTD (E12) —
DEFERRED для production alpha (только reference-модели). Полный Maxwell на весь мир не требуется.

Минимальный первый slice: рунический источник с ledger -> проводник/изолятор -> ток (solver с residual
gate вместо 8 sweeps/clamp) -> измеримый нагрев (exactly-once атомарный Joule deposit) -> магнитное
воздействие на объект (dipole/coil B -> impulse DTO) -> простая индукция RL. Плазма/MHD/FDTD не
нужны в production alpha, но контракты расширяемы.

## 4. Внешние источники (честно)

Код/ассеты не копировались; все модели реализованы независимо по математике. Проверка 2026-12-24:
MFEM (BSD-3 text), WarpX (BSD-3-style text), Project Chrono (BSD-3 text), The Powder Toy (GPL-3 text)
— лицензии подтверждены raw-файлами; Meep — GitHub API metadata GPL-2.0. Точные commit SHA для них
и всех остальных (Elmer, OpenFOAM, ngspice, GetDP/Gmsh) — UNKNOWN из-за HTTP 403; алгоритмические
файлы/строки на commit не аудировались => статус DOC_ONLY/METADATA_ONLY/UNVERIFIED, SOURCE_VERIFIED
по внешним алгоритмам = PARTIAL/не достигнут. GPL/AGPL/LGPL не считались совместимыми; импорта нет.
Подробно: SOURCE_MAP.md, LICENSE_MATRIX.md, LICENSE_NOTICES.md.

## 5. Что доказано (CPU experiments, scoped)

`scripts/run_all.py` (Python 3.14.7, numpy 2.5.2, scipy 1.18.1, seed 20261224): **15/15 экспериментов
PASS**, все критерии — в `raw/experiment_results.json` и `raw/summary.csv`; **17/17 мутантов killed**
(`raw/mutants.json`), **16/16 negative controls безопасны** (состояние неизменно,
`raw/negative_controls.json`); тесты `tests/test_em_core.py` (13 тестов с golden fixtures) проходят.
Ключевые факты:
- E01: Coulomb/Gauss flux rel <=1e-8, 2D Poisson order 2 (rel L2 n64 ~2e-4, точно в raw), FD gradient.
- E02: 1D слоистый проводник series R exact (rel I <=1e-10 через high-precision проверку),
  Kirchhoff direct residual ~1e-16, 2D variable-sigma manufactured order ~2, insulator current 0,
  disconnected graph finite, contact resistance; production-like GS8 residual 0.027 (audit evidence).
- E03: RC/RL/RLC аналитика (trap 2nd order), energy residual, floating/conflict/open/short cases,
  graph reduction vs MNA rel <=1e-10; BE диагностика first-order.
- E04: Joule rod E/I^2R t, dT, temperature-dependent sigma vs DOP853, phase plateau, rollback,
  generation dedup.
- E05: loop/solenoid/divB/curlA/mu-linear; E05e nonlinear BH = NOT_RUN (нет данных).
- E06: Boris radius/period/energy <=1e-10 drift, Euler drift comparison, dt convergence, E+B drift,
  external magnetic impulse ledger closure (fixed B = open reservoir, исправление SPEC в CHANGELOG).
- E07: Faraday RL error, energy ledger, mutual reciprocity <=1e-10 vs elliptic oracle, magnetic diffusion
  analytic error, skin depth amplitude/scaling.
- E08: force via coenergy FD, energy ledger, closed-cycle no free work.
- E09: diffusion order/mass/positivity, Nernst-Planck SG flux/ Boltzmann, stoichiometry conservation.
- E10: GAMEPLAY_ABSTRACT threshold/hysteresis/deterministic seed/energy reservoir finite.
- E11: Hartmann profile rel L2 <=1e-4, energy balance pressure=viscous+Joule, zero net current,
  Poiseuille limit.
- E12: CN-FDTD discrete energy 1e-14, speed error <=1e-3, PEC reflection 1e-14 sign flip, Mur 5.8e-5;
  production DEFERRED; CFL>1 mutant blow-up kills.
- E13: circuit<->patch interface rel 7e-15, adaptive 90 cells vs uniform 192 cells at equal error
  (ratio 0.469 <=0.5), error 1.19e-3*peak, ledger residual ~3e-15, moving source/coarsening/backlog cap.
- E14: coupled rune->sample->heat->phase->mechanical closed ledger residual ~4e-12, deterministic
  replay/save-load roundtrip, stale/duplicate rejected unchanged, event order.
- E15: 17 real mutants (M01..M17) killed, 16 negative controls (NaN/Inf/dt<=0/sigma<0/eps<=0/BH/singular
  graph/overflow/boundary/units/duplicate/stale/nonconvergent) rejected без мутации состояния.

Gate F CPU benchmarks (Python only, `raw/benchmarks.json`): banded/sparse/PCG vs production-like 8 GS;
Poisson 2D direct vs PCG vs stationary Jacobi; MNA dense/sparse-LU/banded; Boris AoS vs SoA (~63x);
adaptive vs uniform. Подробности и оговорки — PERFORMANCE.md. Это НЕ C++/GPU timing и не FPS.

## 6. FAIL / NOT_RUN / OPEN / DEFERRED

- FAIL по экспериментам: нет (после исправлений SPEC-ошибок до первого коммита raw; см. CHANGELOG —
  пороги не ослаблялись). Честные ограничения: внешний source audit не доведён до exact commit SHA
  (UNKNOWN); C++/HLSL не компилировались; UE/GPU/runtime не запускались.
- NOT_RUN: E05e nonlinear B-H (нет валидированных данных); C++ BUILD; C++ TEST_EXECUTION; UE tests.
- DEFERRED production: плазма/PIC, полная MHD/DFSPH adapter, FDTD/оптика, нелинейный гистерезис.
- OPEN: известные ограничения проекта не закрываются (E3 fracture energy FAIL, HIGH-04 PD ledger,
  SPH stepping OFF, DFSPH mixed resolution/hydrostatics FAIL, WMS copper-only, SAR/SPF schema mismatch,
  legacy thermal float/double/catalog); интеграция в production не выполнена; Qwen audit pending.
- `OPEN_BLOCKERS.json` содержит все блокеры; `ACCEPTANCE_MATRIX.json` — статусы и evidence.

## 7. Стоимость и что переносить

- CPU Python: полный прогон ~35 с (15 экспериментов + 17 мутантов + 11 benchmark-блоков), без тяжелых
  движковых процессов; максимальный отдельный эксперимент E13 ~6 с.
- Переносить как **native source candidate** (после компиляции/ревью Codex): `src/cpp/EmTypes.h`,
  `EmLayeredConduction.h`, `EmChargeThermalTransaction.h`, `EmBorisPusher.h`, `EmInduction.h`,
  `EmTests.cpp` (C++17, без UE-заголовков). HLSL кандидаты (не компилировались):
  `EmPoissonRedBlackCS.hlsl`, `EmBorisPushCS.hlsl`. PORT_MATRIX.json явно перечисляет непортируемое.
- Интерфейсы к изменению (patch points): EMNetworkSubsystem SolveNetwork/StepNetwork/state maps;
  CanonicalSpells Lightning call; RunePhysicsComponent Lorentz/StepPassive/ApplyContactChargeDelta/
  FieldState; MaterialProfile/ApplyFieldDelta; ZoneSaveGame; WMS mirror. Все адаптеры default-OFF,
  никаких изменений в этом пакете.

## 8. Итоговые статусы (раздельно)

- SOURCE_VERIFIED: PARTIAL (внутренний base-аудит VERIFIED_READ; внешние лицензии частично
  LICENSE_VERIFIED, точные commit SHA UNKNOWN, алгоритмические строки не верифицированы)
- CPU_EXPERIMENT_VERIFIED_SCOPED: PASS (15/15, 17/17 mutants, 16/16 controls, raw/…)
- PASS_STATIC: PASS (manifest verifier — см. raw/verify_output.json; не независимый ревью)
- NATIVE_SOURCE_CANDIDATE_UNVERIFIED: true
- BUILD = NOT_RUN
- TEST_EXECUTION_CPP = NOT_RUN
- UE_NOT_RUN = true
- GPU_NOT_MEASURED = true
- RUNTIME_NOT_RUN = true
- PRODUCTION_ACCEPTANCE = false
- INDEPENDENT_REVIEW_PENDING = true (Qwen независимый аудит ещё не выполнен)

## 9. Первые шаги для Codex

1) `python scripts/run_all.py`; 2) `python scripts/verify_manifest.py`;
3) `python -m unittest discover -s tests -v`; 4) после разрешения компиляции — `EmTests.cpp`
(ожидается ALL PASS); 5) Stage 2/3 поэтапно по INTEGRATION_HANDOFF.md (unit-tagged адаптер,
атомарный Joule plan, единый charge owner, residual gate, save/load snapshot), каждый этап с rollback.

## 10. Файлы пакета

`FILE_OWNERSHIP.md`, `SPEC.md`, `SPEC.json`, `CHANGELOG.md`, `CURRENT_SYSTEM_AUDIT.md`,
`ROOT_CAUSE_MATRIX.json`, `SOURCE_MAP.md`, `LICENSE_MATRIX.md`, `LICENSE_NOTICES.md`,
`MODEL_COMPARISON.md`, `EM_CONTRACT.md`, `MATERIAL_PROPERTY_MATRIX.json`,
`CIRCUIT_FIELD_INTERFACE.md`, `RUNE_FIELD_MAPPING.md`, `ENERGY_BALANCE.md`, `PERFORMANCE.md`,
`GPU_ARCHITECTURE.md`, `INTEGRATION_HANDOFF.md`, `PORT_MATRIX.json`, `OPEN_BLOCKERS.json`,
`ACCEPTANCE_MATRIX.json`, `REPORT.md`, `scripts/run_all.py`, `scripts/em_core.py`,
`scripts/benchmarks.py`, `scripts/verify_manifest.py`, `scripts/gen_manifest.py`, `tests/test_em_core.py`,
`tests/fixtures/golden.json`, `src/cpp/*`, `src/hlsl/*`, `raw/*`, `manifest.json`.
