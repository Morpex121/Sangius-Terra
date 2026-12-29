# REPORT — MATTER-SEPARATION-AND-BIOMECHANICS-RD-1

**Статус: SELF-REVIEW COMPLETE (scoped) · E3 FAIL/OPEN · REVIEW_PENDING · BUILD=NOT_RUN ·
TEST_EXECUTION_CPP=NOT_RUN · UE_NOT_RUN · GPU_NOT_MEASURED · RUNTIME_NOT_RUN ·
PRODUCTION_ACCEPTANCE=false.**

База: `codex/central-integration-1` @ `7abb51be6d543091abc9835c6a63f0f2b225ccae`
(ancestry проверена, baseline не подменялся). Ветка/worktree:
`terralab/matter-separation-and-biomechanics-rd-1` @
`C:/Users/Hasee/Desktop/projekt/Game-MatterSeparationRD1`. SPEC V1 заморожен до
реализации: коммит `a0cba578f2118c36b43155dc45232d0a1dbf3a23`. Изменения только в
`Game/docs/MATTER-SEPARATION-AND-BIOMECHANICS-RD-1/`. Production Source/Build.cs/Config/
Content/.uproject не менялись; компиляторы/UBT/UHT/Editor/Monolith/GPU/RHI/C++ тесты не
запускались; merge/push не выполнялись. CPU-only: Python 3.14.7, NumPy 2.5.2,
SciPy 1.18.1, Windows, i5-10200H, 31.8 GiB, seed `20261224`, SI.

## 1. Итог одним абзацем

У нас уже есть работоспособный, но **узкий** путь «разрезать выпуклую/процедурную
компаунд-геометрию» (SLICE: `SliceRouter` → `SliceGeometry`/`SliceField` →
`MaterialLabSliceBody`, kerf/чипы, mass/energy ledger, повторный рез, сохранение
состояния только для `TT5_Copper`), отдельный тепловой/фазовый слой
(`FMaterialProfile` enthalpy, `ThermalPropagationSubsystem`, thermal shock флаг) и
gameplay-разрушение через Chaos Geometry Collections/voxel с порогами «shock units»,
не являющимися тензором напряжений или энергией разрушения. **Произвольное физически
согласованное разделение пока не готово**: нет единого MaterialId/DTO, нет
конститутивной модели с полем напряжения/повреждения и ledger работы разрушения, нет
транзакционной топологии для произвольной (в т.ч. невыпуклой/объёмной) геометрии, нет
мягкого слоистого организма и функционального графа в runtime, нет структурного WMS
провайдера, а объективность энергии разрушения E3 остаётся **FAIL/OPEN**. Мы написали
изолированный CPU-пакет Python и C++ (исходники, тесты, мутации), подтвердили на CPU
упругие/гиперупругие законы, выпуклый разрез, перенос состояния, тепловую модель,
функциональный граф, handoff, WMS-подобный журнал и контактные импульсы; честно
сохранили F06/E3 FAIL и открытые блокеры. Внешние открытые компоненты пригодны
преимущественно как **reference/reimplement** (SOFA/iMSTK/FEBio/OpenSim/Chrono/
Overgrowth/Cataclysm) или как **кандидат-бэкенд** (Apache-2.0 Manifold); CGAL PMP
(GPL-3.0+) и CGAL-зависимый libigl-копyleft для закрытого кода не подходят.

## 2. Статусы (раздельно, без смешения)

| Статус | Значение |
|---|---|
| SOURCE_VERIFIED | Да: 11 GitHub-репозиториев проверены по pinned commit/file/line/SHA-256 в `raw/open_source_evidence.json`; geometry-central URL 404 → UNVERIFIED; Dwarf Fortress/MGR internals UNKNOWN |
| CPU_EXPERIMENT_VERIFIED | Да: фактически исполнены F01–F13 (F01–F05, F07–F13 PASS; **F06 FAIL**) + 13/13 oracle checks |
| PASS_STATIC | Да: `scripts/static_check_cpp.py` — 8 C++ файлов, сбалансированные скобки, без запрещённых паттернов; это **не** компилятор |
| NATIVE_SOURCE_CANDIDATE_UNVERIFIED | Да: 5 Native-веток прочитаны на точных SHA, не собирались |
| BUILD=NOT_RUN | Да |
| TEST_EXECUTION_CPP=NOT_RUN | Да (C++ тесты написаны, не запускались) |
| UE_NOT_RUN | Да |
| GPU_NOT_MEASURED | Да |
| RUNTIME_NOT_RUN | Да |
| PRODUCTION_ACCEPTANCE=false | Да |
| INDEPENDENT_REVIEW_PENDING | Да; этот отчёт — self-review, не независимая приёмка |

## 3. Сводка гейтов

| Гейт | Статус | Ключевые факты / evidence |
|---|---|---|
| A · аудит R3 | сделано (self-review) | `CURRENT_SYSTEM_AUDIT.md`: путь MaterialId→…→WMS; реальные символы/строки; SLICE только convex/compound cm/float; mass/energy ledger без p/L/inertia; Copper-only persistence; thermal gameplay vs SI риск; GC shock units не stress; SPH stepping OFF |
| B · открытые источники | SOURCE_VERIFIED (кроме geometry-central) | `SOURCE_MAP.md`, `LICENSE_MATRIX.md`: реальные file:line/symbol; SOFA LGPL-2.1, iMSTK Apache-2.0, FEBio MIT, OpenSim Apache-2.0, Chrono BSD-3, Overgrowth Apache-2.0, Cataclysm CC-BY-SA-3.0, CGAL PMP GPL-3.0+, libigl MPL-2.0+CGAL GPL, Manifold Apache-2.0; код не копировался |
| C · выбор представления | предложение | `MODEL_COMPARISON.md`: матрица graph/lattice/cohesive FEM/PD/XPBD/voxel/surface cut/tet cut/MPM/hybrid; primary — гибрид SMS structural authority + UE GeometryFramework scoped topology + Chaos contact + SPF material + отдельный functional graph |
| D · геометрия/топология | PROPOSED + CPU scoped | `TOPOLOGY_CONTRACT.md`; F04 PASS: cube half vol err 5.6e-17, tetra ratio 0, 20 random planes sum 2.2e-16, ConvexHull agreement 4.0e-16, compound/sequential conserved, fail-closed tangent/outside/coplanar; F05 PASS residuals (mass 1.8e-16, p 1.0e-12, L 1.2e-13, H 1.8e-16, inertia 2.7e-16, frame 0); F10 PASS crash/rollback/lineage/dedup |
| E · мягкая материя/анатомия | PROPOSED + CPU point/graph | `FUNCTIONAL_GRAPH_CONTRACT.md`; F02 PASS (NH+HGO FD 5.6e-9, objectivity 6.3e-15, near-incompressible |J-1|=9.1e-6); F08 PASS 8/8 synthetic graph incl. necromantic source without structural heal |
| F · эксперименты | **CPU EXECUTED; F06 FAIL** | `SPEC.md`, `SPEC.json`, `CHANGELOG.md`, `raw/all_results.json`, `raw/summary.csv`; F01–F05,F07–F13 PASS (75 criteria); **F06 FAIL 0/4**, E3 open |
| G · адаптивность/производительность | анализ + Python measured | `MODEL_COMPARISON.md` §4, `INTEGRATION_HANDOFF.md` §3; F12 PASS: p50 ≈0.027→2.19 ms (N=64→4096 random graph, Python CPU, run-dependent), measured tracemalloc peak 122,920 B vs estimated 212,912 B; GPU ESTIMATE_NOT_MEASURED |
| H · экспериментальный C++ | PASS_STATIC / BUILD=NOT_RUN | `src/cpp/*` (Types, Topology, FunctionalGraph, SoftMaterial, Tests); `raw/static_check_cpp.json`; реальные функции, fixed capacity, SI, fail-closed; не компилировалось |
| I · интеграционный анализ | сделано (proposal) | `INTEGRATION_HANDOFF.md`: ownership matrix, варианты A–D (primary C hybrid, fallback B Manifold), минимальный slice, долгосрочная модель организма, Qwen/Codex handoff |
| Review | INDEPENDENT_REVIEW_PENDING | независимое read-only ревью точного SHA не проводилось |

## 4. Ответы на обязательные вопросы

**1) Что уже есть у нас.** SLICE-путь выпуклых/процедурных компаундов с kerf,
чипами и mass/energy ledger (`SliceRouter.cpp`, `SliceGeometry.*`, `SliceField.*`,
`MaterialLabSliceBody.*`); повторный рез и impact-split (`SliceContinuation.cpp`);
энтальпийная модель/фазовый solid fraction и two-node thermal shock в
`FMaterialProfile`/`UMaterialStateComponent`; контактный тепловой граф Chaos
(`ThermalPropagationSubsystem`); Chaos GeometryCollection/voxel разрушение по
gameplay-порогам (`FractureGC`, `RunePhysicsComponent`); тест-комнатные
SI-ядра `RuneRoomRigidBody/Contact/SparseVoxel/SparseFracture`; WMS для `TT5_Copper`;
ARS shadow-only контракты; `SimLoadGovernor`; водный SPH-леджер (scoped, production
stepping OFF); процедурное дерево как compound. Детали и строки — `CURRENT_SYSTEM_AUDIT.md`.

**2) Почему произвольное разделение пока не готово.** (а) Нет физического критерия
разрушения от поля напряжений/деформации/повреждения и ledger работы: GC/SLICE
используют gameplay shock units или вообще не проверяют нагрузку; (б) нет
унифицированного MaterialId/DTO и единого ledger (mass/COM/p/L/inertia/H/composition)
— SLICE хранит только массу/энергию и cm/float, Copper-персистентность проверяет
только Copper; (в) геометрия только выпуклая/процедурная, статические меши и
невыпуклые/объёмные/открытые формы отвергаются; (г) нет транзакционной топологии с
generation/lineage/dedup/crash-recovery в production; (д) нет мягких слоистых тел и
функционального графа; (е) E3/объективность G_f не достигнута (F06 FAIL, RD-2/RD-3
FAIL, native HIGH-04 не закрыт); (ж) нет общего события/порядка между механикой,
теплом, топологией и WMS — риск двойного учёта тепла/импульса.

**3) Какие открытые компоненты пригодны.** Для идей/формул (reimplement/reference):
FEBio (MIT) — NH/фибры/контакт; iMSTK (Apache-2.0) — PBD cutting/embedding; SOFA
(LGPL-2.1) — topological change/carving архитектура; Chrono (BSD-3) — coupled
multibody/deformable; OpenSim (Apache-2.0) — actuators/joints как концепция
функциональных связей; Cataclysm-DDA (CC-BY-SA-3.0) — только абстракция анатомии.
Для возможного внешнего геометрического бэкенда — **Manifold (Apache-2.0)**;
CGAL PMP (GPL-3.0+) и libigl copyleft/cgal (CGAL GPL) исключены для закрытого кода.
UE GeometryFramework/DynamicMesh/Chaos уже в проекте — основной практический путь.
Полная таблица URL/commit/file:line/license/cost — `SOURCE_MAP.md`, `LICENSE_MATRIX.md`.

**4) Как связать физическое и геометрическое разделение.** Пройти контракт
`TOPOLOGY_CONTRACT.md`: solver (SMS) выдаёт план разделения (плоскость/поверхность/
локальное поле) → топологический сервис считает кандидатов мешей/крышки/коллизии →
валидация замкнутости/ориентации/объёма и ledger (масса/COM/p/L/H/состав/инерция/
работа, явные каналы и residual, допуски F05) → при провале rollback без изменения
родителя → commit (retire parent, stable child IDs/lineage, одно событие) → WMS
commit с generation/dedup/hash → read-only ARS/visual. Геометрический разрез сам по
себе не доказательство физической допустимости (F04 проверяет геометрию, F05 —
ledger; F06 показывает, что энергия разрушения пока не объективна).

**5) Как моделировать составные мягкие материалы и функциональные сети.**
Слои `FUNCTIONAL_GRAPH_CONTRACT.md`: эластичная оболочка, мягкая матрица
(почти несжимаемая NH с защитой от locking), направленные активные фибры (HGO),
жёсткие элементы, жидкостные резервуары (отдельный AM/SPH ledger), и отдельный
типизированный граф `support/signal/resource/actuator`. Доступность актуатора =
support-путь к ядру И активный сигнал И достаточный ресурс; потеря связи меняет
доступность, не уничтожая локальное состояние компоненты; некромантия — отдельный
источник сигнала/работы, не восстанавливающий структурную связность; никаких
иммунитетов Жнецу и скрытых параметров для AI; stamina gates не вводятся, два dash и
double jump не ломаются. Проверено на CPU-фикстуре F08 и точечно по материалу F02;
полноценный soft-body solver и active-stress loop — открыты.

**6) Как сохранить состояние при адаптации.** Лестница L0 functional/aggregate →
L1 reduced-order (rigid + retained modes) → L2 локальная деформируемая область → L3
fine topology. ARS выбирает по активности/контакту/градиенту/ошибке/функциональной
доступности, не только по расстоянию. SAR/budget при исчерпании дают явный
backlog/continuation/контролируемую аппроксимацию/отказ, не молча удаляют материю;
никакой глобальный лимит фрагментов не является физическим законом (baseline cap 200
— implementation cap, должен репортиться). Coarsening сохраняет mass/p/L/H/damage и
не восстанавливает прочность/связи (F09: 20 циклов, потеря внутренней энергии 1.06%
в фикстуре, high-mode fixture отвергнут; F10: crash/rollback/lineage/generation
идемпотентность). GPU/VRAM — только оценки `ESTIMATE_NOT_MEASURED`.

**7) Какие исходники написаны (в этом пакете).**
- Python `src/matter_rd/`: `common.py, geometry.py, topology.py, mechanics.py,
  connectivity.py, thermal.py, functional.py, handoff.py, wms.py, contact.py,
  fracture.py, scaling.py, experiments.py, mutations.py`.
- C++ изолированный `src/cpp/`: `MatterSeparationTypes.h`,
  `MatterSeparationTopology.{h,cpp}`, `MatterSeparationFunctionalGraph.{h,cpp}`,
  `MatterSeparationSoftMaterial.{h,cpp}`, `MatterSeparationTests.cpp`, `README.md`
  (BUILD=NOT_RUN, TEST_EXECUTION_CPP=NOT_RUN).
- Скрипты/тесты: `tests/run_experiments.py`, `tests/test_oracles.py`,
  `scripts/static_check_cpp.py`, `scripts/run_all.py`, `scripts/gen_manifest.py`,
  `scripts/verify_manifest.py`, `scripts/summarize_raw.py`, fetch-скрипты Gate B.
- Документы: `CURRENT_SYSTEM_AUDIT.md, SOURCE_MAP.md, LICENSE_MATRIX.md,
  MODEL_COMPARISON.md, SPEC.md, SPEC.json, CHANGELOG.md, TOPOLOGY_CONTRACT.md,
  FUNCTIONAL_GRAPH_CONTRACT.md, INTEGRATION_HANDOFF.md, FILE_OWNERSHIP.md,
  OPEN_BLOCKERS.json, ACCEPTANCE_MATRIX.json, manifest.json, REPORT.md`.
- Сырые результаты: `raw/F01..F13.json, all_results.json, summary.csv, run_log.txt,
  run_meta.json, mutations в F13.json, tests.json, static_check_cpp.json,
  open_source_evidence.json`.

**8) Что подтверждено CPU (фактические прогоны).** `F01` PASS 4/4: affine patch
u err 9.5e-16, stress 1.3e-14, uniaxial tip 2.8e-15, rigid rotation energy ratio
4.7e-14. `F02` PASS 8/8: NH/HGO FD gradient 5.5e-9/5.6e-9, objectivity 6.3e-15,
near-incompressible lateral 4.5e-6, stress 2.7e-5, |J-1|=9.1e-6, isochoric diff 0,
anisotropy Δ=1073 J/m³. `F03` PASS 4/4: 30 random trials 0 mismatches vs full/union-find;
chain 2 components, local examined 1024<2048. `F04` PASS 9/9 (числа выше). `F05` PASS
9/9 (числа выше). `F06` **FAIL 0/4** (см. §5). `F07` PASS 10/10: CN L2 6.18e-6,
closed slab drift 9.5e-14, enthalpy heater 0, plateau 0, partial fraction 1.7e-16,
50-cycle residual 0 J, free/constrained/thermoelastic errors 0. `F08` PASS 8/8.
`F09` PASS 5/5: conservations 4.4e-16, lost fraction 1.06%, final energy ≤ initial,
functional exact, invalid transitions rejected, high-mode refusal. `F10` PASS 7/7:
duplicate/stale/order-commute/4 crash points/rollback/lineage/invalid inputs. `F11`
PASS 6/6: impulse exact, momentum residual 0, KE loss rel 8.1e-16, double apply
rejected from both sides, PROPOSED_ONLY. `F12` PASS 3/3 (Python CPU measured).
`F13` PASS 2/2: **12/12 real source mutations CAUGHT**, negative controls 9/9 rejected
unchanged. `tests/test_oracles.py`: 13/13 PASS.

**9) Что осталось открытым.** F06/E3 FAIL/open (G_f_nom 330.0/369.2/347.4 кДж/м²
vs 300, spread 11.25%, max dev 23.1%, through-crack false, solver_limit at 8×8/12×12;
post-peak при displacement-control остановился на механизме/singularity — не закрыто);
HIGH-04 dynamic PD ledger; native candidates unverified; WMS structural provider
отсутствует; общий thermal SI/ledger и дубликат Ice latent 334000 vs water 350016;
SPH stepping OFF / SPH-PRESSURE-SI-1 BLOCKED / PROPERTY_SOURCE_SPLIT; произвольная
невыпуклая/объёмная топология, skinning/UV/material-slot mapping; полноценный
soft-body solver/active stress/fluid coupling; WMS/ARS/SAR runtime; CROSS-SYSTEM-
COUPLING-NATIVE-1 pending; geometry-central UNVERIFIED; BUILD/TEST_CPP/UE/GPU/RUNTIME
NOT_RUN; INDEPENDENT_REVIEW_PENDING; PRODUCTION_ACCEPTANCE=false.

**10) Что именно должен сделать Codex (будущий разрешённый этап).** Взять primary
вариант C: адаптировать SMS DTO/kernels из `terralab/structural-matter-native-1`
(`6f23e8ea…`) как единственный структурный authority/ledger после ревью и разрешения
сборки; встроить adapter SI↔Chaos и вызвать валидацию из `SliceRouter::FinishCut`/
`SliceContinuation::Transfer`; заменить Copper-only `ZoneBodyPersistence::CommitCut`
на общий провайдер с generation/event-id/hash/crash-recovery; убрать material-name
ветку Wood density в `SliceRouterField` в явные data-поля; перестать называть
gameplay shock units физическим напряжением или ввести честный material threshold
contract; не трогать E3/HIGH-04 без доказательств; при необходимости невыпуклой
топологии рассмотреть Manifold (Apache-2.0) за интерфейсом (не CGAL/libigl-cgal);
сохранить старые пути за feature flag для rollback; будущие тесты запускать только
после разрешения точными именами `build_ue.ps1 -Tests "..."` (wildcard запрещён);
production acceptance — только после независимой приёмки точного SHA. Детали
patch points/rollback/acceptance — `INTEGRATION_HANDOFF.md` §8; для Qwen — §7.

## 5. Что означает F06 FAIL (честно, без подгонки)

F06 — **масштабированная coarse-аналогия** prior E3 (2D треугольная решёточная SENT
модель 0.6×0.3 м, Gc=300 кДж/м², фиксированная A_nominal=0.15 м², dx=0.10/0.075/0.05,
вырезы `n_c=10/13/19` независимым перебором пересечений, e_b=Gc*A_nom/n_c, порог
деформации из энергии связи). На всех трёх разрешениях сквозная трещина **не
достигнута**; `G_f_nom = 330.0/369.2/347.4` кДж/м² (`G_f/Gc = 1.10/1.231/1.158`),
spread 11.25% > 10%, max dev 23.1% > 10%, на 8×8 и 12×12 — `solver_limit_reached`
(ранний singular/механизм при потере связей). Мы не нормировали по фактической
площади, не объявили частичную трещину PASS, не скрыли solver limit. E3 остаётся
открытым блокером; prior FAIL (RD-1/RD-2/RD-3/Reference) сохранён по точным SHA.

## 6. Воспроизведение

Из `Game/docs/MATTER-SEPARATION-AND-BIOMECHANICS-RD-1/`:
- `python tests/run_experiments.py` → F01–F13 + `raw/all_results.json`,
  `raw/summary.csv`, `raw/run_log.txt`, `raw/run_meta.json` (~1–2 с CPU).
- `python tests/test_oracles.py` → 13/13 PASS, `raw/tests.json`.
- `python scripts/static_check_cpp.py` → `PASS_STATIC`, `raw/static_check_cpp.json`.
- `python scripts/run_all.py` → всё последовательно.
- `python scripts/gen_manifest.py --content-commit <artifact-commit-SHA>` →
  `manifest.json`; `python scripts/verify_manifest.py` → `RESULT=PASS`.
- Gate B network cache: `raw/open_source_evidence.json` (pinned URLs/SHA-256/excerpts).

## 7. Ограничения отчёта

Всё — offline CPU self-review; независимая приёмка отсутствует
(`INDEPENDENT_REVIEW_PENDING`). C++ не компилировался и не исполнялся
(`BUILD=NOT_RUN`, `TEST_EXECUTION_CPP=NOT_RUN`); UE/GPU/RHI/cook не запускались.
Ни один результат не является заявлением о production readiness, полноценной
боёвке, мягкотканевой симуляции, медицинской точности или праве копировать код
открытых проектов. F06 FAIL и открытые блокеры сохранены в `OPEN_BLOCKERS.json`.
