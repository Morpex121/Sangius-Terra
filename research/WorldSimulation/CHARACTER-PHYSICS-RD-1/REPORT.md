# CHARACTER-PHYSICS-RD-1 — отчёт (RU)

**Статус пакета:** офлайн R&D завершён; production acceptance **NOT_CLAIMED**; production-код,
Config, Content, Build.cs, `.uproject`, существующие контракты и центральная интеграция не
изменялись; merge/push не выполнялись. Независимое read-only ревью замороженного кандидата:
ревью #1 — **REJECT** (валидные замечания), после исправлений ревью #2 — **ACCEPT_WITH_NOTES**
(обе записи в `evidence/independent-review.md`); замечания ревью #2 — только docs-правки,
внесены в этом evidence-коммите; **owner acceptance не заявляется** (принимает владелец).

**Baseline:** `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d`; отдельный worktree
`C:/Users/Hasee/Desktop/projekt/Game-CharacterPhysics-RD-1`, ветка
`terralab/character-physics-rd-1`. Затронут только каталог
`Game/docs/CHARACTER-PHYSICS-RD-1/`.

## 1. Итог по гейтам

| Gate | Статус | Evidence |
|---|---|---|
| A — evidence | **PASS** | `GATE-A.md` (SOURCE_VERIFIED/DOCUMENTED/OBSERVED/UNKNOWN), `SOURCE_MAP.md`, `LICENSE_MATRIX.md`, `00-PREFLIGHT.md` |
| B — спецификация до реализации | **PASS** | `SPEC.json` (v1.0.0-frozen `db0dfe73`, базовый sha256 `72405e83…`; после до-реализационной правки `be8460c8` текущий sha256 `b735867…`), `GATE-B.md`, `SPEC_CHANGELOG.md` (S10 порог 0.8→0.2 m, обоснована `0.5*a*t²=0.25 m`, до первого запуска) |
| C — независимые минимальные эксперименты | **PASS (offline CPU only)** | `GATE-C.md`, `raw/results.json`, `raw/unittest.log`, `tests/test_invariants.py`: 11/11 сценариев, 77/77 критериев, 17/17 unit-тестов, 10/10 мутаций; exit 0 |
| D — архитектурное сопоставление | **PASS (read-only)** | `GATE-D.md`, `INTEGRATION_HANDOFF.md`: реальные символы baseline, минимальные адаптеры (proposed), ownership/lifecycle/rollback |
| E — handoff | **PASS (package); REVIEW ACCEPT_WITH_NOTES; owner acceptance separate** | `REPORT.md`, `SOURCE_MAP.md`, `LICENSE_MATRIX.md`, `SPEC.json`, `scripts/run_all.py`, `tests/`, `raw/`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`, `INTEGRATION_HANDOFF.md`, `manifest.json`; `evidence/independent-review.md` (review #1 REJECT → fixes → review #2 ACCEPT_WITH_NOTES); production acceptance не заявляется |

## 2. Gate A: что установлено по первоисточникам

- **Overgrowth** (Apache-2.0, `WolfireGames/overgrowth` @ `245fe482…`, SOURCE_VERIFIED):
  активный ragdoll через масштабируемую жёсткость суставов (`Skeleton::SetGFStrength`,
  `RiggedObject::SetRagdollStrength`), ragdoll/UnRagdoll, наследование скорости fixed-костями,
  IK-цели/цепочки костей и foot/balance коррекции (`movementobject.cpp:2543-2685`), скриптовое
  состояние `on_ground`/`ledge`/`WasHit`, оружейные атаки с `impact_dir`, `force`, `damage`,
  `cut_plane`, порезы/уколы на теле. Точные уравнения/гейны/итерации солвера — UNKNOWN.
- **Lugaru** (GPL-2.0-or-later код, CC-BY-SA ассеты; `WolfireGames/lugaru` @ `6a58b628…`,
  SOURCE_VERIFIED): 50-joint скелет, мышцы как strength-взвешенная тяга к `targetlength` с
  min/max clamp, ground-констрейнты, оружие с tip-velocity и коллизиями. GPL-код не копировался.
- **Exanima** (closed source, DOCUMENTED): официальные страницы Steam/Bare Mettle описывают
  физически управляемый бой, преимущественно процедурную анимацию, точные коллизии, силу удара
  как фактор урона и защиту по частям тела; внутренние алгоритмы UNKNOWN.
- **Toribash** (closed source, DOCUMENTED): пошаговый физический sandbox, управление суставами
  (4 состояния сустава по официальной странице Steam); внутренний решатель/тормоза UNKNOWN.
- **Rain World** (closed source, DOCUMENTED): комбинация кода и традиционной анимации, мягкость
  и отзывчивость к окружению, процедурная анимация; внутренности UNKNOWN.
- **UE**: официальные страницы Control Rig, IK Rig, Physics-Based Animation (blend weight
  `Set All Bodies Below Simulate Physics`/`Physics Blend Weight`); локально подтверждено
  наличие плагинов `PhysicsControl`, `ControlRig`, `IKRig` в UE 5.8. Runtime не запускался.
- Лицензии сведены в `LICENSE_MATRIX.md`: внешний код/ассеты не копировались; GPL Lugaru
  исключён из proprietary-пути; Overgrowth Apache-2.0 при будущем переиспользовании требует
  notice; закрытые игры — только документальные утверждения.

## 3. Gate B/C: модель, единицы, эксперименты

Модель — оригинальный офлайн CPU-прототип на Python stdlib, SI внутри (`m, kg, s, rad, N, N*s,
J, kg*m^2`), на границе UE — cm через `PhysicalUnits.h`. Кандидаты: `K` кинематический,
`P` PD/impedance active ragdoll, `H` гибрид (авторитетная физика/контакты + PD/impedance
приводы; клипы/IK — визуальная поза; импульсы и локальная гравитация — явные источники).

Ключевые измеренные результаты (полные значения в `raw/results.json`, все пороги — из
`SPEC.json`):

- **Маятник/двухзвенник:** линейный маятник vs аналитика `8.65e-6 rad`, период `2.50e-5`,
  энергия нелинейного маятника `7.87e-13`; две независимые формулировки двухзвенника
  сходятся `2.31e-14 rad`, high-res `3.50e-9`, энергия `2.60e-10`; статическое удержание со
  стартовым отклонением `(0.15,-0.10) rad` (max transient `0.1463 rad`) сходится с ошибкой
  угла `6.66e-16 rad` и момента `1.78e-15 N·m`; IK: 8 различных целей (2 реально
  недостижимых/clamped), ошибка reachable `1.39e-16 m`, clamped residual `0`, singular помечен.
- **PD/impedance устойчивость:** сетка dt `1/240..1/30` и масс `0.2..20 kg` при
  impedance-масштабировании `Kp=Jω², Kd=2ζJω`: ошибка между массами `2.94e-39 rad`,
  финальная `|θ|` `9.48e-27`; при `dt=0.25` — расходится; фиксированные гейны дают разброс
  `0.0943 rad`; `J=0.2` при `dt=1/60` неустойчив; `ζ=0` не затухает (`0.212 rad`).
- **Удар/импульс/энергия:** momentum error `5.68e-14 kg*m/s`, energy ledger `2.56e-13 J`;
  equal-mass elastic exchange error `0`; off-center импульс: linear `3.55e-15`, angular `0`,
  energy `2.84e-14 J`.
- **Баланс после толчка:** push `20 N*s` — max `|θ|` `0.0233 rad`, финал `1.16e-5 rad` за 4 с,
  COM excursion `0.0221 m`, min normal `730.1 N`, max friction ratio `0.247`; grid `{5,10,20}`
  восстанавливается; `250 N*s` — падение (max `4.41 rad`, потеря контакта); passive падает
  (`8.14 rad`); кинематический контроллер игнорирует импульс (ошибка ledger `20 N*s`).
- **Animation↔physics:** корректный handoff копирует позицию и скорость — скачок `0`, ошибка
  импульса `0`; наивный zero-velocity даёт скачок `1.29 m/s`; reverse handoff: визуальный
  скачок `0`, изменение импульса авторитетного тела `0` (интегрирование на шагах blend), конец
  blend `0`; негативные контроли (потеря позы при захвате, пропуск захвата в reverse, лишний
  импульс во время визуального blend) детектируются.
- **Локальная гравитация/рывок/двойной прыжок:** uniform gravity momentum error `3.09e-11`,
  energy rel `4.11e-14`; two-body взаимная ньютоновская гравитация: COM drift `2.17e-19`,
  energy rel `8.07e-14`, ошибка относительного ускорения vs circular-orbit oracle `1.61e-16`;
  dash ledger errors `0`; recoil total momentum error `0`; сохраняются 2 рывка и 2 воздушных
  прыжка (третий отказ по счётчику, **не** по стамине; `stamina_resource_present=false`);
  локальное поле — отдельный ledger (`9.66e-12`).
- **Контакт/tunneling/лимиты суставов:** resting penetration `0`, normal force rel error
  `1.45e-16`, speed RMS `0`; swept/CCD с шагом `≤0.25*t` — `0/40` пропусков, naive discrete —
  `27/40` пропусков; joint limit exceedance `0 rad`, импульс лимита положителен, мутация без
  clamp нарушает лимит.
- **Стоимость 1/10/50 персонажей (офлайн CPython, НЕ UE):** пошаговые замеры (2100 шагов-
  сэмплов на N) p50 `0.0048 / 0.0699 / 0.2199 ms`, p95 `0.0084 / 0.0927 / 0.4652 ms`, память
  `4.2 / 17.2 / 97.8 KB`, показатель масштабирования `0.978`, детерминированный state hash
  совпадает. GPU/UE стоимость — **NOT_MEASURED**; отдельно как HYPOTHESIS: перенос на
  Chaos/ControlRig потребует LOD и бюджета тел (см. ниже), офлайн-числа нельзя использовать как
  frame budget.
- **Стена/восстановление:** wall-run 2D sequential impulse: post-solve проникание `0`
  (pre-projection trial violation `2.78e-4 m` — диагностика), решённый min N `1200 N` (не
  присвоение), friction ratio `0.738`, прирост высоты `0.252 m`, detach без проникания;
  кинематический предписанный путь требует `885.75 N` при нулевом контактном ledger;
  reduced-order recovery 3/3 достигают стояния (max `|θ|` `0.0151 rad`, post-solve penetration
  `0`, pre-projection ~`2.25e-3 m` — диагностика), passive остаётся лежать.
- **Негативные мутации:** 10/10 намеренно сломанных инвариантов/негативных контролей
  обнаружены (fixed gains, zero damping, большой dt, naive handoff, naive collision, no clamp,
  kinematic ignore push, passive balance, missing energy ledger с ошибкой `222.35 J`, missing
  dash source event: `840 N*s` факт против `0` в ledger).

Оговорка честности: S10 recovery использует position projection (пост-решение penetration `0`,
но сырой pre-projection trial violation ~`2.25e-3 m` при dt=1/240; wall contact — velocity-level
sequential impulse, pre-solve trial violation `2.78e-4 m`), это диагностика дискретизации, не
независимое доказательство CCD; S9 — только Python-модель (пошаговые сэмплы, не UE frame budget).
Первый прогон выявил 4 бага самой модели (период, момент импульса, знак контактного импульса,
damping term); они исправлены в модели, критерии не подгонялись. Независимое read-only ревью #1
кандидата `f7c52ec4` дало **REJECT** с валидными замечаниями (массы в two-body гравитации,
жёстко заданные/тавтологичные проверки S5/S10, слабая m10, тавтологичный reverse S6, слабые
цели IK/статика S2, семантика p95); всё исправлено без изменения замороженных критериев.

## 4. Сравнение K / P / H и рекомендация

Кинематический `K` дёшев и точен как визуальная поза, но не держит импульс/энергию (толчок
игнорируется, нулевая реакция стены), поэтому не может быть авторитетным владельцем контакта.
PD-ragdoll `P` проходит динамику/удары/баланс, но требует масштабирования гейнов по инерции,
CCD/лимитов и контроля стоимости. **Рекомендация — гибрид `H`:** авторитетное состояние
персонажа (капсула/корень + малое число физических тел/проб, SI внутри, фиксированный шаг
`RunePhysicsTuning::FixedStepSeconds`), PD/impedance как слой активных суставов/восстановления,
Control Rig/IK Rig/Animation Blueprint — только визуальная поза (physics blend weight); явные
импульсы рывка/двойного прыжка/магии с ledger источников; свобода двух рывков и двойного
прыжка сохраняется, stamina/parry как обязательные ограничения не проектируются.

## 5. Gate D: путь в UE и границы ответственности

- Реальные интерфейсы baseline изучены read-only (см. `GATE-D.md`): `APlayerCharacter`
  (`CharacterMovement`, `GravityScale=1.6`, `JumpZVelocity=620`, `AirControl=0.35`);
  `URuneParkour` (`Dash`/`ExplosionJump`/`GrapplePull`/`AetherTeleport`; важно: `Distance` в
  `Dash` фактически передаётся в `LaunchCharacter` как скорость cm/s); `RunePhysicsTypes`
  (`VDashBaseUU=200`, `VDashPerSqrt=126.5`, `ShiftDashUU=1200`, `FixedStepSeconds=1/60`);
  `PhysicalUnits.h` (`StandardGravity=9.81`); `USwordComponent` (сейчас sweep + мгновенный
  урон без импульса); `URunePhysicsComponent` (ApplyCast/ApplyKinetics/impact load/Chaos field
  controller; gravity status для character не поддерживается); `RuneRoomContact`/
  `RuneRoomPairImpact` (SI ledger-семантика импульсов/энергии, не character API);
  `USimLoadGovernorSubsystem` (FrameBudgetMs=33.3, CalmP95Ms=28, census тел);
  `WorldRules::ActiveBodyBudget=350`; `UCreatureBehaviorComponent` (детерминированный
  `UpdateBehavior`, Tick off по умолчанию).
- **Ограничение бюджета:** 50 персонажей × 8 тел = 400 > 350 активных тел до учёта мира;
  production-hybrid обязан иметь LOD/сокращённое число авторитетных тел (решение владельца).
- **Минимальные адаптеры (PROPOSED, не реализованы, default-OFF):** контактный ledger
  (weapon/limb → SI impulse/work/dissipation → SMS/SPF-совместимый аудит), action-impulse
  ledger (dash/double-jump/grapple, счётчики, локальная гравитация), read-only visual-pose
  snapshot → Control Rig/IK Rig/AnimBP, read-only AI physics features → `CreatureBehaviorComponent`,
  телеметрия стоимости → `SimLoadGovernorSubsystem`. Ownership: авторитетное состояние — у
  персонажа/пауна (без новой глобальной системы), контакты — Chaos, визуал — AnimBP/Rig,
  SI-законы — SPF (read-only), структурные материалы — SMS (кандидат), durable — WMS
  (только будущий утверждённый provider; transient ragdoll не сохраняется).
- **Rollback:** флаг OFF / удаление адаптера возвращает baseline; миграций схем/сохранений нет;
  WMS/ARS/SAR/SPH не меняются. Порядок шагов, детерминизм, fail-closed и ограничения — в
  `GATE-D.md` §D.3–D.4.

## 6. Контакт с SMS/SPF/WMS и признаки для боевого ИИ

- **SMS (кандидат `sms.structural.v1`)**: контакт персонажа — только внешнее событие
  `{character_id, point, normal, impulse_Ns, work_J, dissipation_J, material_tokens, frame,
  generation}`; владелец материала/разрушения — SMS/материальный слой; в baseline production
  SMS runtime отсутствует, API не выдумывается.
- **SPF**: read-only экспорт тех же SI-событий для аудита законов/сохранения; Game не линкует SPF.
- **WMS**: transient-физика персонажа не персистится; durable identity/health/status — только
  через будущий утверждённый provider (в baseline для персонажа отсутствует; OPEN_BLOCKER).
- **Признаки для боевого ИИ** (физически осмысленные, детерминированные, read-only):
  `grounded`, `wall_contact_normal`, `support_margin`/`balance_angle`, недавний
  `impact_impulse` с точкой/направлением, `energy_source_recent`, `joint_limit_saturated`,
  `recovery_state`, `speed_momentum`. Они не раскрывают внутренности солвера и пригодны для
  `UCreatureBehaviorComponent::UpdateBehavior`.

## 7. Открытые блокеры

См. `OPEN_BLOCKERS.json`: (1) UE/UBT/RHI/GPU не запускались — нужен lease и реальная проверка
Chaos/ControlRig/PhysicsControl/IKRig; (2) независимое read-only ревью — завершено:
ACCEPT_WITH_NOTES (notes закрыты docs-правками); owner acceptance — отдельный акт владельца;
(3) бюджет 350 тел vs 50×8 — нужен LOD; (4) нет character-провайдеров SMS/SPF/WMS; (5)
reduced-order модель и recovery projection — не био­механическое доказательство; (6) расхождение
legacy UE гравитации/`LaunchCharacter`-семантики с `PhysicalUnits` — решение владельца;
(7) закрытые внутренности Exanima/Toribash/Rain World — UNKNOWN.

## 8. Воспроизведение

```powershell
cd Game/docs/CHARACTER-PHYSICS-RD-1
python -B tools/run_experiments.py --out raw/results.json
python -B -m unittest discover -s tests -v
python -B scripts/run_all.py
python -B tools/verify_manifest.py
```

Манифест привязан к байтам файлов: `sha256` + `git_blob_sha1` (`sha1("blob <size>\0"+bytes)`) +
размер; проверяется независимо `tools/verify_manifest.py`. Точные SHA коммитов пакета —
в `manifest.json`/истории ветки; кандидат заморожен до ревью, финальная evidence-запись
ревью добавляется отдельным docs-only коммитом.
