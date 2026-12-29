# REPORT — TERRALAB-GAMEPLAY-REFERENCES-RD-3

Роль: исследование системного геймдизайна и инженерной применимости. Проект «Всюленная» /
TerraLab / Adaptive Matter. Режим: **research + source-only audit + автономные offline reference
models. НЕ production implementation.** База `0d35d8039d01b7827ea79bfa296550372795e687`
(RD-2 HEAD), ветка `terralab/gameplay-references-rd-3`, worktree `Game-Gameplay-References-RD3`.

**Вердикт: RD_COMPLETE_SCOPED. Runtime: NOT RUN. LLM inference: NOT RUN (mock only).**

---

## 0. Preflight / изоляция (зафиксировано)
- Прочитаны AGENTS.md, CANON.md (§1–§13), STATUS.md, NEXT.md, HUMAN-QUEUE.md, RD-1/RD-2 пакеты,
  контракты (PHYSICS_RUNTIME/GATE-D/SIM-LOAD), INTEGRATION-MAP RD-2.
- Git: корень проекта — набор worktree; основной Game master `edf378e7`; RD-2 `0d35d803` (clean),
  RD-1 `2c3a6fe7`; ancestry RD-1→RD-2 проверена (`merge-base --is-ancestor`). Собственный worktree
  создан от RD-2 HEAD; чужие worktree не переключались, не stash/reset. Центральная интеграция
  активна (auto-commit 2026-12-19 17:07) — **не вмешивался**.
- Свежий статус центральной интеграции (read-only, новее задания): `CENTRAL_RUNTIME_PARTIAL_VERIFIED`,
  блокер `WMS.Runtime2.MovingClose` (синхронизация Chaos), 63 unique green / 1 new red, production OFF.
- UE/UBT/editor/Monolith: **не запущены** (tasklist чист). Lease не занимался. GPU/cook/Monolith — нет.
- RD-2 parity selftest **37/37 перепроверен** на базе RD-3 (применимая выдержка, не всё исследование).
- Подсистемы не повышены: SPH stepping OFF, SAR observe-only, ARS default OFF, WMS experimental OFF
  (copper TT5 scoped), EM/Stellar island, WGS test-only. Production diff отсутствует.
- Целевое железо: RTX 3060 Laptop 6 GB, i5 10gen, RAM 32 GB. Производительность runtime не
  обосновывалась на непроверенных предположениях; FPS/latency не заявляются.

## 1. Executive summary
Исследованы 6 основных референсов владельца (Sekiro, Bloodborne, Magicka, Zelda, Red Faction,
собственная NPC-концепция) + точечные дополнительные (Noita, Outer Wilds, Generative Agents;
Prey/Stationeers/Vintage Story/DF/Eco — только как INFERRED-принципы). **Это принципы, не клоны.**
Внешние наблюдения отделены от оригинальных адаптаций (`REFERENCE-EVIDENCE.json`, E01–E12).

**Самые перспективные механики (усиливают друг друга):**
1. **Разрушение как инструмент маршрута** (D1, уже production) + affordance-реестр (A3) —
   ближайший observable опыт в TerraLab, низкий риск.
2. **Честный цикл боя + «Перехват»** (B1/B2) — оригинальная активная защита (устойчивость→
   обезвреживание, не posture-смерть), проверена offline-моделью; требует починки MISSING-швов.
3. **Среда как часть уравнения** (C3, RD-2 NEW-01/02/03 IMPLEMENTED) — термошок/контактный
   каскад/влажность дают эмерджентность без рецептов; multi-solution задачи (C2).
4. **Летопись + субъективная память NPC** (E1/E2) — авторитетные события отдельно от интерпретации,
   LLM только потребитель; проверено offline-mock; требует нового канона (OWNER).
5. **Kairos-честность** (B5) — найденный моделью контракт: event-accurate окна, иначе масштабирование
   времени меняет исход (нечестно).

**Что уже есть:** production cut/shatter (SLICE/GC, масса/энергия/наследование), grapple
force-authored, 11 рунических каналов, контактный граф тепла, OnRuneCastObserved-шов,
FNPCCastRequest-шов, clock, zone persistence (copper scope), Creature FSM/ecology, non-depleting
резонанс, TimeRate pair-clock. **Чего нет:** стамина, combat-цикл/телеграф, input bindings,
sword production owner, stagger lifecycle, affordance/структурный граф, navigation, NPC
когниция/летопись/perception/persistence, LLM inference, runtime terrain deformation.

**Покрытие:** 19 механик (≥15), 6 сквозных сценариев (≥5), 3 playable slices, 5 handoff-гейтов
(3–5), 3 offline-модели (**30/30 оракулов PASS, 18/18 мутаций обнаружены**, post-restore 0,
воспроизводимо). JSON валидны, хеши в manifest. Независимое review — §8.

## 2. Что из задумок владельца можно попробовать УЖЕ в TerraLab (без нового канона)
- **Разрушаемая опора → смена маршрута** (Slice 1 / X1 урезанный): существующие SLICE/GC +
  grapple + малый affordance-реестр. Observable, низкий риск, WMS off.
- **Термошоковый пресс / градиентный раскол / контактный каскад / влажностный селектор**
  (RD-2 EXP-01/NEW-01/02/03, IMPLEMENTED): один каст — разные среды, эмерджентность.
- **Multi-solution задачи T1/T3/T5** (доступ/преграда/сохранение): ≥3 штатных пути, без recipe-check.
- **Прибор/журнал гипотез** (C1): предпросмотр пакета predicted/actual поверх OnRuneCastObserved +
  PlayableLabDirector journal — нулевой риск ядра.
- **Blink / локальное время / импульс-салазки** (RD-2 EXP-14/15/12, IMPLEMENTED): демонстрируемы.
- **Починка parkour-дефектов** (air-jump cap, bind teleport, cost gating) — малые правки.
Всё это — на существующих production-механизмах; UE-прогон за Codex после разрешения владельца.

## 3. Что потребует ещё одного небольшого гейта
- **Честный бой Slice 2** (G2/G3): combat-цикл + «Перехват» + input + stagger lifecycle + стамина +
  Kairos-окна + среда-взаимодействие. Много MISSING-швов, но один учебный противник, не framework.
  **Критично: OWNER D3 (Void-авторитет) ДО G2.**
- **Affordance-реестр** (G1, малый адаптер) — уже в Slice 1; **граф опор D2** (OWNER D4) — отдельный
  гейт, если нужна структурная эмерджентность (T4 устойчивость BLOCKED до него).
- **LOG-09 A-phys переходы** (импульсные mantle/dash) — отдельный малый гейт после A-min.
- **MagicInjectionJBySource inheritance** (D9) — малое расширение Transfer.
- **Doc/code drift reconciliation** (D8) — docs-only сессия.

## 4. Что относится к будущей большой RPG
- **NPC/память/системные последствия Slice 3** (G4 mock → G5 LLM): летопись, субъективная память,
  perception, validator, persistence, два системных сценария. **Новый канон NPC authority (OWNER D6).**
  Этап 3 деревня (10-15 NPC, фракции, репутация). LLM inference (G5) — отдельная задача, BLOCKED
  до OWNER D7 + замеров на RTX3060; mock сначала.
- **Масштабируемая сценовая разрушаемость D3** (XL): spatial partitioning, debris-bed aggregation,
  general body governor, coarsening-канон, performance-замеры. После D1/D2 + OWNER D5.
- **Планета/мир/экосистема/сюжет** (канон §10/§12, этапы 4-6): NPC-автономия (сон/охота/страх/лагеря),
  торговля/экономика последствия, Кровь Дракона, локальные финалы — позже, мир сначала (канон §12).
- **Navigation/AI re-routing, runtime terrain deformation** — MISSING, отдельные большие гейты.

## 5. Что рекомендовано НЕ внедрять (конфликт с физикой/лором/железом/scope)
- **Левитация Gebo / телепорт вместо физического действия** (Gebo down-only FB-10; LOG-09).
- **Полная Chaos-боёвка каждого удара** (pawn кинематический, окна/детерминизм, дорого на 6GB).
- **Копия posture/rally/кадров/оружия/персонажей/UI референсов** (не наш мир).
- **Меню 85k рецептов / система элементов Magicka** (конфликт с композицией операторов/порядком).
- **Тепловой двигатель / термостат Balance** (не доказано, RD-2).
- **Runtime terrain deformation / navmesh / сценовая D3 в первых срезах** (MISSING/XL, бюджет/железо).
- **LLM-в-цикле-каждого-агента / всеведение / облачная LLM** (6GB VRAM, cost/latency E11 §7, Event Bus).
- **Бесконечный scope** (climbing/wall-run/полный parkour/большой combat framework).
- **WMS multibody / SPH stepping / EM full path / Stellar** (BLOCKED/OFF, не расширять без гейта).

## 6. Первое решение владельца (рекомендация)
**Принять Slice 1 (RD3-G1) «Разрушаемая опора и маршрут» как первый связный опыт в TerraLab** —
на существующих production-механизмах, малый affordance-реестр, observable, низкий риск, без
нового канона. Параллельно **D3 (Void-авторитет)** — критично ДО Slice 2; **D1/D2** (варианты
траверсала/защиты) — для планирования Slice 2. D4/D6/D7 — later по мере принятия срезов.
Приёмка G1 — владелец + UE evidence за Codex с lease; агент не self-accept. (OWNER-DECISIONS.md.)

## 7. Deliverables / проверки
- REPORT.md, REFERENCE-EVIDENCE.json, MECHANIC-CATALOG.json (19), MOVEMENT-COMBAT-RD.md,
  RUNE-SYSTEMIC-PLAY-RD.md (5 задач, T4 BLOCKED), DESTRUCTION-RD.md (3 уровня), NPC-MEMORY-RD.md
  (2 сценария), CROSS-SYSTEM-MATRIX.json (6), PLAYABLE-SLICES.md (3), CODEX-HANDOFF.md (5 гейтов),
  OWNER-DECISIONS.md (D1-D12), OPEN-BLOCKERS.json, manifest.json, index.html.
- reference_models/: SPEC.md (предзаявленные оракулы), combat_model.py, npc_memory_model.py,
  structure_model.py, run_all.py, README.md, results/*.json.
- **Модели: 30/30 оракулов PASS, 18/18 мутаций обнаружены, post-restore 0 сбоев, воспроизводимо**
  (sha256 повторного прогона идентичен). Python 3.14.7 stdlib, seeds фиксированы.
- JSON валидны; хеши сверены (manifest.json); production diff отсутствует; один атомарный
  docs/test-only commit; clean worktree; без merge/push.
- External access AVAILABLE; ограничения/403/слабые выдачи честно помечены (REFERENCE-EVIDENCE.json).

## 8. Независимое review
Статус фиксируется после запуска отдельного read-only агента на точном кандидате (manifest.json
`independent_review`). Self-review НЕ называется независимым. Если недоступно — REVIEW_NOT_RUN.
Блокирующие замечания исправляются в docs/offline scope, SHA перепроверяются.

## 9. Границы / что НЕ делалось
- Никаких UE/UBT/GPU/Monolith/cook запусков; lease не занимался; FPS/latency не заявляется.
- Никаких production/Source/Content/Config/canonical docs/build files/test gates правок.
- Никаких загрузок моделей/inference/сети/GPU; LLM — детерминированный mock.
- Модели — HYPOTHETICAL_REFERENCE_MODELS_NOT_UE, не runtime-верификация; числа PROPOSED,
  кроме CANON-ANCHORED; синтаксис ≠ работоспособность.
- Статусы подсистем не повышены; ISLAND/BLOCKED/OFF сохранены; центральная интеграция не нарушена.
- Не копировались UI/анимации/персонажи/образы/звук/тексты/сюжет/названия атак/уровни/числовые
  таблицы референсов; наш баланс/названия/художественный язык/физический канон.
- Новые руны/параметры/численные законы/NPC authority/персистентность/структурное разрушение/
  пространственные поля — OWNER_RATIFICATION_REQUIRED, не утверждались агентом.
