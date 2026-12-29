# ADAPTIVE_INTERFACE_CONTRACT — Gate F (RU)

Статус: `SOURCE_VERIFIED` (read-only ветки), `CPU_EXPERIMENT_VERIFIED_SCOPED`
(TransferLedger/shallow/budget prototype в `scripts/rd3_lab.py` + runner F),
`NATIVE_SOURCE_UNVERIFIED` (`src/cpp/WaterTransferLedger.h`). Production не изменён.

## 1. Области применимости представлений

| Представление | Применимо | Неприменимо / fallback |
|---|---|---|
| **DFSPH patch** (однородный h) | активная локальная жидкость, произвольная 3D-геометрия/гравитация/поля, удар, движущийся поршень, свободная поверхность (с оговоркой surface deficit) | большие водоёмы целиком (стоимость); REST/shallow-представления |
| **REST (hydrostatic volume)** | покой/низкая активность, спокойные водоёмы, хранение mass/enthalpy/phase; активация по событиям (поле/руна, граница, импульс, тело, температура/фаза), не по расстоянию до игрока | не замороженная навсегда жидкость: event-driven wake → DFSPH patch; при бюджете — backlog |
| **Shallow Water** | только при обоснованных предпосылках: `depth/horizontalScale ≤ 0.1`, `|g|>0`, гравитация направлена вдоль нормали бассейна (`-g·n/(|g||n|) ≥ cos30°`), не перевёрнутая/не нулевая | zero-g, inverted, tilted>30°, deep basin, 3D-объём/произвольная жидкость → `NOT_APPLICABLE`, fallback DFSPH/REST + backlog |
| **Rigid/Ice** | замёрзшая фаза, SMS/Chaos-контакты | — |

Shallow oracle (F4): shallow_basin APPLICABLE; deep_basin TOO_DEEP_FOR_SHALLOW; zero_g
ZERO_OR_INVALID_GRAVITY; inverted_g INVERTED_GRAVITY_RELATIVE_TO_BASIN_NORMAL; tilted_60
GRAVITY_NOT_ALIGNED_WITH_BASIN_NORMAL; invalid_geom INVALID_GEOMETRY — все PASS.

## 2. Единый transfer ledger (Python prototype + `src/cpp/WaterTransferLedger.h`)

Поля региона: `regionId`, `owner` (REST/DFSPH_PATCH/SHALLOW/RIGID_ICE), `stableId`,
`generation`, `epoch`, `massKg`, `momentumKgMS` (3), `angularMomentum`,
`enthalpyJ`, `species` map, `phase`, `volumeM3`, `externalWorkJ`, `unresolvedEnergyJ`.
Событие (plan): `eventId`, src/dst, mass, momentum, enthalpy, species, volume, phase,
expected epoch/generation. Флоу: **snapshot → plan → validate → commit/rollback**.

Инварианты (проверено F1–F3, F5):
- mass rel ≤1e-12 (факт 0.0), momentum ≤1e-10 (1.1e-16), enthalpy ≤1e-9 (0.0),
  species ≤1e-12 (6.9e-18), volume ≤1e-9 (0.0);
- duplicate eventId → `DUPLICATE_EVENT` (no-op, состояние не меняется);
- stale epoch → `STALE_EPOCH`; stale generation → `STALE_GENERATION`;
- overdraw (mass/volume/enthalpy/species) → отказ (`OVERDRAW_*`), атомарно;
- injected failure после debit → rollback, DTO/состояние байт-идентичны (PASS);
- owner transition (`REST→SHALLOW` и т.п.) увеличивает generation и epoch, пишет событие;
- deterministic order: одинаковый сценарий дважды → одинаковый SHA256 DTO
  (`bff4e3bc…`), F1 PASS;
- interface flux: 100 шагов pressure-driven transfers, committed масс до 0.745/1.255 кг,
  всегда positive, масса/импульс/энтальпия conserved (F2 PASS);
- DTO save/load: region roundtrip PASS; **это research DTO, НЕ production WMS provider**
  (WMS scope: медный контур, water provider отсутствует).

## 3. Event-driven активация и budgeted continuation (F5)

8 регионов (REST), 10 wake-событий с arrive frame 0..7, work=1, budget 2 события/кадра,
15 кадров. Результат: processed 10/10, backlog_end 0, no_event_lost true, max backlog 1,
drained_by_end true, mass conserved 8.0, events unique, backlog_hist
`[1,1,0,0,0,0,0,0,0,0,0,0,0,0,0]`. Активация — по событиям (не distance-to-player);
при дефиците бюджета очередь сохраняется, события не теряются; стиль/поля ledger
совместимы с `MatterActiveCoarseCore` (read-only `e781300f`) — active chunks + budgeted
continuation с backlog.

## 4. Связь с существующими контрактами (read-only)

- **ARS/SAR:** AMObserveAdapter (`72763a86`) даёт observe-only DTO; SAR v2/v2.1
  schema mismatch остаётся (`SAR_SCHEMA_MATCH=false`), actuator не выдаётся;
  TransferLedger не вызывает ARS/SAR напрямую — только предоставляет snapshot/owner/epoch.
- **SPF water contract:** MatterThermalCore (`e781300f`) даёт enthalpy phase CV
  (cp_s 2217, cp_l 4217, cp_g 2067, Lf 350016, Lv 2350080) и консервативный граф; вода
  заблокирована до `bRatified=true` (`WATER_PROFILE_OPEN`); t_melt 273.0/273.15 — открыт;
  TransferLedger несёт enthalpy/species/phase, SPF — единственный источник фазовых
  процессов (не дублировать в воде).
- **WMS:** `WmsCopperRuntime` покрывает только медь; water provider — отдельный будущий
  гейт; TransferLedger DTO — не production provider.
- **SMS E3 / mixed-resolution blocker:** split/merge ledger консервативен (M4), но
  mixed-resolution гидродинамика не решена (см. MIXED_RESOLUTION.md); для SMS передаётся
  unresolvedEnergyJ и потеря градиентов как явные поля, без обещания восстановления
  микросостояния.

## 5. Rollback / ownership

- Один authoritative owner на объём вещества (region.owner); переход owner — отдельное
  событие с generation/epoch; при stale/duplicate/overdraw/injected failure состояние
  не меняется (atomic commit с backup).
- Feature flags: всё research/default OFF; production runtime не подключён.
