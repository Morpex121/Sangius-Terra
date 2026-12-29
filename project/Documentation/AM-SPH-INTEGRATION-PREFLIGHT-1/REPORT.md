# AM-SPH-INTEGRATION-PREFLIGHT-1 — итоговый отчёт владельцу (RU)

**Вердикт: `BLOCKED_WITH_REPRODUCER`.** Preflight-пакет для Codex готов, но production-интеграция
AM/SPH заблокирована физическими и контрактными причинами; production SPH stepping остаётся
**OFF**. Этот пакет не является разрешением на production stepping, merge или активацию.

База: `master` @ `9058f15d63cf09731f010c7a13bc63494ad06069` (рабочий worktree
`C:/Users/Hasee/Desktop/projekt/Game`; чужие изменения не тронуты). Коммиты гейтов: preflight
`f9c47970`, Gate A `2b4cd78d`, Gate B `3b643a86`, Gate C `43c53c96`, Gate D `d2889a9b`,
нормализация логов `659228ea`; кандидат `61efe2dd` прошёл независимое read-only ревью
(`INDEPENDENT_REVIEW_ACCEPT_WITH_NOTES`, замечания закрыты docs-only evidence-коммитом; точный
финальный SHA — в handoff сообщении, т.к. коммит не может содержать собственный хеш). Все
изменённые файлы — только `Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/`; production код не менялся
(diff `9058f15d..HEAD` содержит 0 файлов `Game/Source`).

## Что доказано

1. **SPH-PRESSURE-SI-1 перепроверен и остаётся BLOCKED.** `38ceba62` — предок HEAD; diff по 7
   SPH-файлам между `38ceba62` и базой пуст. Дефект масштаба давления D2 (`100^5`) уже исправлен в
   `WaterSphCore.cpp:321-323`; offline float32-зеркало даёт `actualMS2=8.517316335498617` против
   независимого SI-oracle `8.5173163093` (отн. 3.07e-9, историческое отношение 1e-8 отсутствует).
   Смешанная пара r=2/8 см: a0/a1 совпадают с SI в пределах 7.7e-8.
2. **Gate A (10/10 offline check, не UE-приёмка).** Восстановлена размерностная цепочка Poly6/Tait/
   силы/CFL/энергии; Poly6 нормирован (интеграл 0.99999995), градиент сверен с FD (<1e-5), merge
   аддитивен по объёму (AM-01). Точный SPF pin `d737d47a...`; committed SPF-тесты SPH reference
   выполнены в изолированном архиве: **24/24 OK, exit 0** (`evidence/spf-pin-tests.log`).
   Текущий закон Game = SPF R0 legacy common-H; на паре измерен power defect `-171.4 W` против
   `0` у SPF C1. SPF C1/C2 не приняты: `MIXED_RESOLUTION_SUPPORT=UNSUPPORTED`.
3. **Gate B (9 offline сцен, все scoped-assertions pass).** Воспроизведены: две частицы разных
   масс/радиусов; покоящаяся жидкость (26 зёрен с отрицательным P без clamp, самопроизвольный рост
   K); движущаяся вода→лёд→вода (M/P/L/K/U сохранены, latent ±2800.128133 J, 4096 циклов ошибка 0;
   REST latent ±43752 J); ACTIVE↔REST (гистерезис, T-микс 300 K, spatial front, residual bound,
   375 зёрен thaw локальность); merge/split (масса/импульс, V=16.00000076, Uc merge +0.0213832 J);
   граница разрешений (центральное spurious accel 82.2723 m/s² при документированном 82.27);
   детерминизм (bitwise arrays). Масштабированная 27-зерновая ванна не засыпает (26/27 активны,
   vmax 11.29 cm/s) — воспроизведён класс known-red REST. Террейн-контакт offline не проверяем:
   сохранён существующий reproducer `LAKE-CONTACT-TUNNEL-1`.
4. **Gate C.** Локализованы 5 блокеров (SPH-B1..B5) с воспроизводимыми числами: mixed-resolution
   jump/P; CFL ratios (E-world acoustic 2.9283, L-column 6.2071/2.6565/2.0646); REST non-termination;
   R0 power defect; merge/split Uc jump. Для каждого — варианты исправления с физическим
   обоснованием и сравнением стоимости. **Production-код не менялся**: доказанных узких
   implementation bugs, кроме уже исправленных D2/AM-01, нет; остальное меняет модель/CFL/
   интегратор/семантику допусков и требует решения владельца; UE-слота для компиляции/проверки нет.
5. **Gate D.** Карта AM↔SPF/WMS/ARS/SAR с точными SHA/схемами/единицами/потоками/lifetime/
   ошибками/idempotency/rollback (`DEPENDENCY-MAP.json`, `evidence/gate-d-pins.json`). Двойной
   симуляции не найдено (один FCore-владелец; SPF/SAR/ARS не слинкованы; Chaos — контакты);
   двойной энергопуть не доказан: масса = `Volume.MassKg` + активная жидкость (FrozenCells —
   подмножество объёма, повторно не суммировать), latent в ledger FCore и внешнем MaterialState
   разведён; остаток Cast всего озера +4 194 304 J (~1.4e-7) — известный float-предел.
   **Найден PROPERTY_SOURCE_SPLIT (HIGH):** CSV каталог Game/SPF идентичен после LF-нормализации
   (`4d1e1bbb...`; Water — логическая запись 3400, ссылки на `:3031` устарели), но
   `MakeWaterProfile()` хардкодит `cp_solid=2090` (CSV 2217), `t_melt=273.15` (CSV 273),
   `latent_fusion=334000` (CSV/WaterSph 350016), `latent_vaporization=2260000` (CSV 2350080).
   WMS: water provider отсутствует, FCore/лёд вне AM-02/WMS формата; ARS: AM-контракт
   NOT_AVAILABLE, ARS-03..08 и integration docs не закоммичены; SAR: AM-адаптер отсутствует,
   `SAR_SCHEMA_MATCH=false`, actuator NONE.

## Что НЕ доказано

- **Свежие UE/UBT/RHI/Monolith прогоны не выполнены: LEASE_BLOCKED** (активны чужие `cl.exe`,
  `MSBuild.exe`, `dotnet.exe`; эксклюзивный слот не выделен). Вся UE-приёмка в пакете — только
  историческая ссылка; offline-зеркало не является UE-бинарником и не заменяет `GameEditor`
  automation. Свежая проверка 75/79 + 13/13 и known-red REST не проводилась.
- Нет физически обоснованного кандидата mixed-resolution SPH, нет энергетически согласованного
  закона сил в production, нет исправления CFL/REST, нет решения контакта с террейном
  (`LAKE-CONTACT-1A`/`TUNNEL-1` остаются blocked).
- Нет persistence/quiescence контракта FCore↔WMS, нет ARS/SAR runtime-мостов, нет проверенного
  межрепного паритета схем (только contract-only SPF-SAR-2.1 на стороне SAR/SPF).
- Нет приёмки владельца. Независимое read-only ревью кандидата `61efe2dd` выполнено:
  `INDEPENDENT_REVIEW_ACCEPT_WITH_NOTES` (`evidence/independent-review.md`); это не owner acceptance
  и не разрешение production stepping.

## Какие решения нужны владельцу

1. **SPH-модель/интегратор (главное):** выбрать бандл — (a) принять `OPT-M2` (C2 uniform-patch
   policy с отказом `MIXED_RESOLUTION_UNSUPPORTED`) + `OPT-F1` (C1 force внутри однородного патча)
   + локальный CFL `OPT-C1`/`OPT-C2`, либо (b) оставить diagnostics-only baseline. Любой вариант
   требует отдельного UE-слота и пере-базирования тестов/чисел.
2. **Источник физических свойств воды:** единственный authority для всех thermal-полей
   `MakeWaterProfile`/`EnvNorm` (CSV/каталог или pinned resolver); исправить дрейф значений и
   устаревшие ссылки на строку CSV. Не править `MakeWaterProfile` в этом preflight.
3. **WMS:** утвердить объём water provider (поля `FVolume`/particle/ice, aggregate ledger,
   quiescent boundary, identity namespace) и порядок close; вне текущего copper v1.
4. **ARS/SAR:** утвердить read-only AM visual snapshot/invalidation port (ARS) и read-only
   telemetry/бюджетные предложения через существующий `SimLoadGovernor` (SAR); actuator не выдавать.
5. **Слот и приёмка:** выделить эксклюзивный UE 5.8 slot для GameEditor + automation/RHI/perf
   пере-базиса; назначить независимое ревью финального коммита.

## Следующий шаг Codex

1. Прочитать `INTEGRATION_HANDOFF.md`, `DEPENDENCY-MAP.json`, `GATE-A..D.md`, `manifest.json`.
2. Запустить offline-проверки без UE (команды в handoff) и сверить SHA/логи.
3. Не переносить production-код (его изменений нет) и не включать stepping. Принять решение по
   пункту 1–4; при выборе (a) — выделить слот, начать с узкого `OPT-C2`/`OPT-M2`+`OPT-F1` на
   отдельной ветке с predeclared критериями и полным UE ре-базисом, затем независимое ревью.
4. При отказе от кандидата — удалить/откатить только `Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/`;
   база `9058f15d` не затронута.
