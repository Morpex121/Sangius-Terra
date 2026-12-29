# REPORT — TERRALAB-FIELD-MATTER-COUPLING-RD-2

Роль: независимое source-only R&D вертикальной цепочки «руны → поля → материальная
среда → физический процесс → обратная связь → сохранение». Offline, docs/test-only.
Без правок production/Source/Content/Config/контрактов; без UE/UBT/GPU/Monolith;
без lease; без merge/push.

**Вердикт: RD_COMPLETE_SCOPED. Runtime: NOT RUN.**

## 0. Preflight / изоляция (зафиксировано)

- База RD-1 проверена: ветка `terralab/rune-emergence-rd-1`, HEAD
  `2c3a6fe7e667dfa88deefd43e71a166599a671a8`, дерево
  `9eb8f2b39c8643dee15527f7d12e635d8849483c`, родитель `b2f8c868`; ancestry OK
  (`merge-base --is-ancestor`); манифест RD-1 валиден (19 файлов, RD_COMPLETE_SCOPED).
- Собственная ветка `terralab/field-matter-coupling-rd-2`, worktree
  `Game-Field-Matter-Coupling-RD2` создан от проверенной базы RD-1 (2c3a6fe7);
  пакет RD-1 присутствует. Чужие worktree не переключались.
- UE/UBT/editor/Monolith: не запущены (tasklist).
- Документы прочитаны: AGENTS/CANON/STATUS/NEXT, контракты (GATE-D, PHYSICS_RUNTIME,
  SIM-LOAD), RD-1 пакет, runes.csv, materials.csv, MakeWaterProfile.

## 1. Что нового узнали (открытия)

1. **Гипотеза C1 опровергнута** (ценность — реальная закономерность): `[Fehu]` и
   `[Fehu,Wunjo]` дают РАЗНЫЕ пакеты, потому что смежность Fehu-Wunjo —
   взаимодействующая пара (T+25/LF+0.20). **Парные бонусы первых 10 рун
   предотвращают коллизии**, которые давало бы чисто аддитивное поле. Это
   опровержение предполюзии, сохранено (analyzer/SPEC.md, collisions.json).
2. **Большой вырожденный класс коллизий**: 7 принципиально разных цепей
   (Wyrd/WyrdWyrd/Synthesis/SynthesisCosmos/CosmosSynthesis/JeraKairos/KairosJera)
   → ОДИН пустой пакет. Потерянные каналы Void/Entropy. Illusion/Order/Time
   неразличимы на уровне пакета; различие только в поле/среде/презентации.
3. **Водный сплит количественно**: MakeWaterProfile (MaterialProfile.h:173-194)
   vs CSV:3400 — latent_fusion 334000 vs 350016 (−16016 J/kg, ~4.6%), cp_solid
   2090 vs 2217, t_melt 273.15 vs 273 и др. Три авторитета (MakeWaterProfile/CSV/
   WaterSph). Победитель НЕ выбран (решение владельца).
4. **Balance НЕ термостат** — подтверждено reference-моделью: регулирует
   LifeForce/DeathForce/Entropy к 0.5, температуру НЕ стабилизирует.
5. **Среда — часть уравнения, количественно**: один каст [Fehu,Isa,Fehu] даёт
   шок Stone 300 / Metal 225 / Wood 112.5 / Water 0; влажность делит dT пополам;
   MagicBackground удваивает dT. 10 контрастных пар.
6. **Качество оракулов подтверждено mutation-тестами**: все 5 намеренных ошибок
   (знак Gebo, удаление шок-запроса, отключение капа скорости, positive-part,
   деления на влажность) ОБНАРУЖЕНЫ самопроверками; после восстановления 0 сбоев.
7. **TimeRate имеет реальную временную семантику**: pair-clock min концов
   замораживает обмен при истинном нуле (stellar-gates TimeStopAtHorizon pass);
   потребители — ThermalPropagation/MaterialContactReactions/LakeContact.
8. **EM разделён**: сеть/Джоуль gate-verified (em-gates EM1/2/3 pass), но полевые
   каналы MagneticField/ElectricPotential — island (CANON §13). Это уточняет RD-1.
9. **Параметры среды: реально читаемые vs contract-only** (уточнение аудита):
   - **MagicBackground — CONTRACT-ONLY в production-касте**: механизм
     MagicBackgroundWeight реализован, но `ToEnvironmentState` НЕ sets
     MagicBackground (RunePhysicsTypes.cpp:70-85), поля MB в профиле нет →
     production ApplyCast всегда MB=0; ненулевые записи только в тестах.
     Контраст CT-06 достижим в fixtures, не в обычном касте.
   - **SI-трио FEnvironmentState** (DensityKgPerM3/SpecificHeatJPerKgK/
     ConductivityWPerMK) — CONTRACT-ONLY: пишутся round-trip через
     ToEnvironmentState, читаются только parity-тестами; EnvNorm использует
     hardcoded SI-константы, масса берётся из MaterialProfile.Density_kgm3.
   - **Humidity** активна только для теплоёмкости; утверждение заголовка
     «повышает и проводимость» не реализовано (GetEffectiveConductivity dry).
   - **Legacy DispatchCast — мёртвый код** (0 вызывающих); живой legacy —
     fallback CastChainAtActorDetailed (имя материала из строки, только
     ThermalShock-урон + LifeForce-лечение).

## 2. Что уже возможно (на существующем runtime, без правки ядра)

- 11 IMPLEMENTED каналов с активными физическими потребителями (SOURCE-MAP.json).
- 4 приоритетные демонстрации: EXP-01 термошоковый пресс, EXP-15 time-stop,
  EXP-14 blink, EXP-18 некроз+вампиризм (выбраны из 6 RD-1, низкий риск,
  видимый причинный исход). Запасные EXP-17/28.
- Средовая связность: градиентный раскол (NEW-01), контактный каскад (NEW-02),
  влажностный селектор горения (NEW-03) — эмерджентность из среды, не рецептов.
- Контактный теплоперенос (EXP-25, НЕ тепловой двигатель), регулятор Balance
  (EXP-24, НЕ термостат), ракетные салазки (EXP-12), термометр памяти (EXP-19, запись).

## 3. Что НЕ доказано (гипотезы / пробелы, явно)

- **Линейная суперпозиция полей** — не доказана; персистентного/пространственного
  поля нет (CANON §4 PH2 отложен). Вариант B требует канон-решения.
- **Тепловой двигатель** — одновременный нагрев+импульс НЕ является двигателем:
  нет доказанного преобразования heat→work. Контактный перенос — не работа.
- **Replay эха памяти** — UNSUPPORTED (запись есть, воспроизведение только тест).
- **Левитация** — невозможна через гравитационный канал (дельта только вниз).
- **Универсальный регулятор T** — не реализован (Balance только норм. канал).
- **Джоулевый баланс** — FEnergyLedger contract-only, gameplay не потребляет;
  UNKNOWN вклады; замкнутость не заявляется.
- **Reference-модель обратной связи** — ГИПОТЕЗА (вдохновлена константами), не UE.
- **Физическая работоспособность комбинаций** — модель поля/пакета не знает
  геометрии/массы/контактов; синтаксис ≠ работоспособность.

## 4. Что стоит реализовать первым

1. **Вариант A (минимальный адаптер)**: приборы (OnRuneCastObserved predicted/actual),
   редактор пакетного предпросмотра, журнал кастов — максимум наблюдаемости при
   нулевом риске правки ядра.
2. **RD2-G1**: 4 демонстрации (EXP-01/15/14/18) в TerraLab, WMS off — UE-прогон
   за Codex после разрешения владельца.
3. **Вариант C (регулятор-компонент)** — после решения владельца о регуляторе T
   (замкнутые контуры без правки ядра).
4. Вариант B (расширенный контракт полей) — только после OWNER RATIFICATION.

## 5. Решения, нужные от владельца (OWNER RATIFICATION)

1. Единый авторитет свойств воды (CSV vs MakeWaterProfile) — FB-01.
2. Прямой пакетный исход Order-рун (вырожденность) — FB-06.
3. Регулятор T / replay эха (вариант C) — FB-07.
4. Выбор архитектуры A/C/B; допустимость правки ядер (B) — FB-08.
5. EM field-интеграция / Stellar acceptance — FB-04/05.
6. WMS multibody (отдельный гейт, не расширять scoped) — FB-03.
7. SPH model/CFL/REST — FB-02.
8. Джоулевый баланс (FEnergyLedger) — FB-09.

## 6. Покрытие и проверки (фактически выполнено)

- **44/44 руны** (SOURCE-MAP.json, из инвентаря RD-1 + трассировка каналов).
- **17 каналов**: 11 IMPLEMENTED / 2 ISLAND / 4 SOURCE_ONLY; каждый с file:line.
  Уточнение RD-2: канал Wind — write-only snapshot (SOURCE_ONLY, читается только
  тестом); реальное ветровое поле живёт в URuneWindSubsystem и обходит канал.
- **11 параметров среды**: реально читаемые vs contract-only.
- **10 контрастных пар** (≥8 требуется) + 3 новых средовых применения (≥3).
- **3 архитектурных варианта** (A/C/B) + сравнение.
- **4 приоритетные демонстрации** (3–5 требуется) из 6 RD-1.
- Анализатор: parity **37/37**; RD-2 анализы (collisions/env/feedback/mutations);
  **mutation 5/5 обнаружены**, post-restore 0 сбоев.
- JSON валидны; хеши в manifest.json; **production diff отсутствует**.
- Красные результаты сохранены (C1 опровергнута; BLOCKED/ISLAND не повышены).

## 7. Границы / что НЕ делалось

- Никаких UE/UBT/GPU/Monolith-запусков; lease не занимался; FPS не заявляется.
- Никаких production/Source/Content/Config/контрактных правок; тесты/пороги не менялись.
- Анализатор — модель поля/пакета + гипотетическая reference-модель, НЕ UE-верификация.
- Self-review выполнен; **не называется независимым**. Независимое read-only review
  точного кандидата — отдельным агентом (статус в §8 / manifest).
- Один атомарный docs/test-only коммит; clean worktree; без merge/push.
- Не дублировалась центральная ветка / MULTIBODY PREFLIGHT.

## 8. Независимое review

Статус фиксируется после запуска отдельного read-only агента на точном кандидате
(см. manifest.json `independent_review`). Если недоступно — REVIEW_NOT_RUN,
self-review не подменяет независимое.

## 9. Deliverables

REPORT.md, SOURCE-MAP.json, FIELD-PACKET-LOSS.md, MATTER-COUPLING-MATRIX.json,
ENERGY-FEEDBACK.md, RUNE-MACHINE-CONCEPT.md, EXPERIMENT-CATALOG-R2.json,
INTEGRATION-MAP.md, OPEN-BLOCKERS.json, CODEX-HANDOFF.md, manifest.json,
index.html, analyzer/ (rune_model.py, rd2_analysis.py, gen_sourcemap.py,
gen_manifest.py, SPEC.md, README.md, results/).
