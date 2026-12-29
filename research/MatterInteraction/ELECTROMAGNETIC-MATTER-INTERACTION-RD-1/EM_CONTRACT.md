# EM_CONTRACT — единый контракт электромагнитного расширения Adaptive Matter

Статус: предложение для центральной интеграции (Codex). Runtime НЕ активирован; производственные
файлы не менялись. Все величины внутренние SI; на границе UE: cm / 100 -> m, энергия cm^2 / 1e4 -> J
(обратно *1e4). Контракт расширяем: alpha slice — EQS-проводник + нагрев + диполь/катушка + простая
индукция; плазма/MHD/FDTD — вне первого слайса.

## 1. Владение (ownership) и единственный источник истины

| Объект | Владелец | Не владеет | Примечание |
|---|---|---|---|
| Заряд/ток узла (Q, I, phi) | единый EM charge/current owner (AM/SPF material state extension + один EM component) | URunePhysicsComponent::StoredCharge (заменить адаптером), WMS mirror (только чтение) | одна запись; снапшот; epoch/generation |
| Поле внутри патча (phi, E, rho) | EM field patch (локальная область) | глобальный мир, термо/структура | патч не дублирует владение полем (E13) |
| Тепло Joule | MaterialThermalCore / ThermalPropagation (через существующий ApplyHeatEnergy) | EM owner (только план передачи) | один депозит на событие, dedup (source,generation,step) |
| Источник рун (Q/E) | Rune source как внешний источник с ledger | не бесплатное нарушение сохранения | энергия/заряд источника учитываются |
| Магнитное поле B (диполи/катушки) | EM magnetostatic sampler | поля из rune без ledger | линейная mu; нелинейная B-H UNSUPPORTED |
| Механическая сила/импульс | SMS/Chaos body | EM owner формирует DTO импульса | обратная связь через DTO (E08) |
| Электрохимия species | MatterReactionCore (химия) + EM transport adapter | не дублировать реакции | E09 модель; реальные реакции без данных не заявляются |

Правило: один писатель на файл/состояние; остальные читают snapshot (read-only). Состояние загружается
и сохраняется через единый versioned snapshot; pending-события отклоняются при stale epoch.

## 2. Единицы и типы

- SI: C, A, V, ohm, S/m, F/m, H/m, T, Wb, J, W, N, m, s, K. Double для ledger/энергии; float допустим
  только для представления поля на GPU с FP64 ledger на CPU.
- Разделять: `charge_density_rho` [C/m3], `free_charge`, `bound_charge` (P), `current_density_J` [A/m2],
  `E` [V/m], `D` [C/m2], `B` [T], `H` [A/m], `polarization_P`, `magnetization_M`, `temperature_T`, `species`.
- Запрещено смешивать W и J в одном поле; мощность * dt -> J; Joule heat депонируется один раз.
- Внешние константы: eps0=8.8541878128e-12, mu0=1.25663706212e-6, c=299792458 (SI). Производственное
  `PhysicalUnits::VacuumPermittivity=8.854e-12` не перезаписывается; при переходе — явный адаптер и тест
  совместимости (расхождение 2.1e-5).
- Материал без свойства: `UNSUPPORTED` / явный proxy (см. MATERIAL_PROPERTY_MATRIX.json); не выдумывать
  константы. Game-scale `elec` из каталога НЕ трактовать как S/m без явного адаптера/тега.

## 3. Интерфейсы (минимальные, future C++ symbols)

1. `FEmMaterialProfile`: `unit_tag`, `sigma_Sm(T,phase)`, `eps_r(T,phase)`, `mu_r` (linear), `rho_mass`,
   `cp`, `T_melt`, `L_f`, опционально `species`; отсутствующие -> status `UnsupportedProperty`.
2. `FEmChargeState { generation, Q_C, nodes[], patch_id, ledger }`.
3. `FEmFieldPatch`: `grid`, `phi`, `sigma`, `source`, `residual`, `status`, `epoch`; solve API валидирует
   входы до мутации, возвращает статус (`Ok/NonFinite/InvalidSigma/NotConverged/...`), не clamp-ит
   физические величины молча.
4. `FEmCircuitGraph`: узлы/ветви R,C,L, источники; solve MNA (sparse/banded) или graph reduction;
   floating nodes -> gauge/статус; ideal source conflict -> `Conflict` без мутации состояния.
5. `FEmJouleDepositPlan { event_key(source_id,generation,step), energy_J, target_body_id, epoch }`:
   `Plan -> validate -> Commit | Rollback`; duplicate -> `Duplicate`, stale -> `StaleGeneration`, состояние
   неизменно; энергия в ledger (double).
6. `FEmMagneticSource`: диполи/катушки/соленоиды (Biot-Savart/аналитика); `Sample(r)->B`; energy/coenergy
   force DTO `FEmForceImpulse { body_id, impulse_Ns, work_J, epoch }`.
7. `FEmRuneSource`: внешний источник заряда/энергии/поля с `event_id/generation/epoch`, ledger;
   rune effect = параметры источника, не отдельный damage spell.
8. `FEmSnapshot`: versioned, fields (charge owner, patch summary, ledger, seen event window), migration
   hook; read-only snapshot для других систем.

## 4. Порядок связи и подшаги (coupling order)

Один кадр/шаг: (1) принять/провалидировать rune-source события (epoch/dedup), (2) solve network/field
patch для потенциалов/токов (bounded iterations, residual gate), (3) сформировать Joule-deposit plans на
всех узлах/патчах, (4) atomic commit в MaterialThermal (с dedup), (5) обновить свойства от T/phase
(sigma(T), phase plateau), (6) вычислить механический DTO (Lorentz/force) и передать SMS/Chaos,
(7) записать ledger: source work, field energy, heat, mechanical work, losses, residual. При отказе
любого шага — rollback; состояние не меняется. Substep для diffusion/induction при необходимости;
CFL/устойчивость проверяется явно; бюджет меняет представление (adaptive patch/backlog), не уничтожает
состояние (никаких безусловных clamp-ов заряда/потенциала; вместо этого backlog/статус).

## 5. Политика отказов и ошибок

Статусы: `Ok, InvalidArgument, NonFinite, InvalidDt, InvalidSigma, InvalidPermittivity, InvalidBoundary,
SingularGraph, NotConverged, Duplicate, StaleGeneration, UnitMismatch, Overflow, UnsupportedProperty`.
Валидация до мутации; finite checks; bounded iteration; transaction plan/commit/rollback; detерминированный
порядок (stable IDs, sort by ID); epoch/generation. Ошибка не оставляет NaN/Inf и не меняет состояние.
Не вводить иммунитеты/лимиты игрока вместо физики; вычислительный бюджет = представление/отложенная
работа с сохранением состояния.

## 6. Совместимость с пространственно-временным исследованием (не принято за факт)

Будущие решения (timestamp/local clock/frame/metric/field transport через границу) не ратифицируются
здесь. Наш контракт лишь совместим: события имеют timestamp/step, epoch, локальный патч-регион и
граничный поток (flux/ledger) на интерфейсе; если внешний контракт появится — адаптер default-OFF.
