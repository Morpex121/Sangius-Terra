# SPF-AM-UNIFIED-MATTER-CORE-1 — итоговый отчёт (RU)

**Вердикт: `PASS_SCOPED` (research/reference only).** Production readiness НЕ заявлен; UE/UBT/GPU/Monolith не запускались; контракт не ратифицирован; независимое ревью — `REVIEW_PENDING`. Все PASS вычислены скриптами из evidence (`evidence/summary.json`), не hardcoded.

- Baseline: `master @ edf378e7f6949f5e3a51b5ea863ffaf34461367d`; чистый worktree `C:/Users/Hasee/Desktop/projekt/Game-UnifiedMatterCore`, ветка `terralab/spf-am-unified-matter-core-1`.
- Изоляция: изменены только файлы `Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1/**`; production `Game/Source`, `Config`, `Content` не трогались; чужие worktree (включая Codex `Game-CentralIntegration`) читались read-only.
- SPEC заморожен и закоммичен ДО реализации: commit `4ded723fab83da829b8a3f2b9662e8a154a02635`; sha256 `SPEC.md caef757e...`, `SPEC.json f682a6af...`.

## Вердикты по гейтам

| Гейт | Вердикт | Что доказано (кратко) | Evidence |
|---|---|---|---|
| A | `PASS_SCOPED` | Инвентарь авторитетов, `PROPERTY_SOURCE_SPLIT` количественно (Water CSV vs legacy factory vs EnvNorm vs WaterSph), дефект инициализации Liquid 293 K (Solid/solid=1/E=0) и silent fallback подтверждены фактами источника; внешние R2/R3 наблюдения зафиксированы с SHA. | `evidence/gate-ab.json`, `AUTHORITY-MATRIX.csv`, `PROPERTY-SOURCE-SPLIT.md` |
| B | `PASS_SCOPED` | SPEC заморожен до кода (commit `4ded723f`, в коммите только 3 SPEC-файла); размерности SI, оракулы, критерии, калибровка/holdout, матрица экспериментов и change log объявлены заранее; пост-результатных правок критериев нет. | `SPEC.md`, `SPEC.json`, `SPEC.sha256`, `evidence/gate-ab.json` |
| C | `PASS_SCOPED` | R2-регрессия 293→260.17572→293 K (approved: H 1039597→576809.571→1039597 J, Liquid→Solid(sf=1)→Liquid, residual ≤1e-9); независимый аналитический оракул; плавление/кипение с частичными фазами (T=273 sf=0.5; T=373 gas=0.5); 50 циклов (drift ≤1e-9 J); контакт Water+Water (3 dt, ошибка убывает 0.0894→0.0446→0.0223 K к точному ODE), нулевой поток при равной T, Copper+Water через плавление (T_eq=273, ice solid_fraction=0.5046753); 3 сетки диффузии (L2 8.46e-5→2.00e-5→4.76e-6, порядок 2.08/2.07); нет NaN/отрицательной массы/спонтанной энергии. | `evidence/gate-c.json`, `evidence/gate-c-summary.csv` |
| D | `PASS_SCOPED` | Переиспользован pinned SPF matter separation core (`f57118e`, module sha256 `3e38b06e...`): однородный куб 0.5/0.5 и 0.3/0.7 (validate_proposal pass), смесь Water+Copper (250/4730 кг при резе через воду; граница даёт чистые Water/Copper, T по регионам не суммируется), отказы атомарны; собственный merge/join: масса/импульс/L сохранены, K_loss→тепло в ledger (1 запись), damage=max, plasticity=max, lineage/bonds; гетерогенный merge сохраняет компоненты раздельно (join ≠ mixing); MCS synthetic CONTACT/BOND/SEPARATE, strength=NOT_MODELED; split+dust+tombstone без двойного учёта; prepare/commit/abort/replay/conflict/stale/negative rollback проходят; SMS зафиксирован как REVIEW_PENDING/Gate B FAIL, решатель не выбран. | `evidence/gate-d.json` |
| E | `PASS_SCOPED` | 44 руны enum аудит; parity 18 констант Fehu/Isa/Raidho solo/pair/triple с источником; AB/BA: Fehu+Isa ≡ Isa+Fehu (T 293.15, shock 80), Fehu/Raidho и Isa/Raidho порядко-зависимы (разница 20 K field); repeat/grouping: chain [F,F]=+250 field vs 2 отдельных каста +200 (pair bonus +50); тройка F,I,F shock 300 на Stone; материал разделён (Stone 300/Metal 225/Wood 112.5/Water 0 shock); R2: 11Q = очередь [Fehu,Fehu] Q → 375.0607 K Gas (набл. 375.06073), 1Q1Q = два раздельных Fehu → 358.6486 K Liquid (набл. 358.64856), после льда 342.2364 K, Fehu/Raidho 342.2364 vs Raidho/Fehu 335.6716; max |модель−набл.| = 2.33e-5 K; требуемая энергия до 375.06 Gas 2,691,698 J совпадает с R2 cast_J 2,691,699.5 (наблюдение, не «закон»). | `evidence/gate-e.json`, `RUNE-CAUSE-MATRIX.csv` |
| F | `PASS_SCOPED` | Подтверждены маркеры/пины контрактов SPF/AM/ARS/SMS/WGS/WMS/SAR (включая `SAR_SCHEMA_MATCH=false`, `actuator_grant=NONE`, WMS `INTEGRATION_READY_BLOCKED`, SMS `REVIEW_PENDING`, AM production stepping OFF, ARS representation-only); предложен `mc.state.v1` + транзакция single-owner (prepare/commit/abort/replay/conflict/stale, отказ без частичного коммита, адаптация UE cm/s→SI с отказом при неизвестных единицах) — тесты проходят; существующий/proposed/BLOCKED разделены. | `evidence/gate-f.json`, `STATE-CONTRACT-CANDIDATE.md` |
| G | `PASS_SCOPED` | C++17 ядро компилируется clang++ `-Wall -Wextra -Werror` exit 0; parity Python↔C++ 147 кейсов, mismatches=0, max rel 0.0; детерминизм 3× (C++ hash и Python JSON hash совпадают побайтно); bench p50/p95 и память/сериализация раздельно; 8/8 мутаций реального пути (wrong unit, double heat, mass loss, wrong phase, damage reset, stale revision, repeated tx, wrong property source) обнаружены, clean path проходит. | `evidence/gate-g.json` |
| H | `PASS_SCOPED` | Пакет: REPORT, SPEC(history), AUTHORITY-MATRIX.csv, PROPERTY-SOURCE-SPLIT.md, STATE-CONTRACT-CANDIDATE.md, RUNE-CAUSE-MATRIX.csv, raw JSON/CSV, tests/tools, REPRODUCE.md, OPEN-BLOCKERS.json, CODEX-HANDOFF.md, manifest raw/LF SHA-256 + git blob ID; REVIEW_PENDING. | `manifest.json`, `HANDOFF-COMMIT.txt`, `evidence/summary.json` |

## Ключевые числа (подробности в evidence)

- Water approved CSV: h(293)=`1039597 J/kg`, h(260.17572)=`576809.57124 J/kg`; legacy factory: `988591.45` / `543767.25` (разница Q −18,0 кДж/кг, Lf −16016). R2 observed `576809.5625` (float32) совпадает с approved.
- R2 rune explanation: keys 1/2/3 = Fehu/Isa/Raidho, Q = cast; fixture water humidity 0.5 → effective HC `2.0310167×1.5=3.046525`, observed field→ΔT coefficient `0.328243`; `[Fehu,Fehu]` pair bonus +50 (100+100+50=250) → +82.061 K → 375.061 K; два раздельных `[Fehu]` → +32.824+32.824 K → 358.649 K. Энергии R2: до 375.06 Gas `2,691,698 J`, до 358.65 Liquid `276,846 J` (ratio 9.72; пересечение полного latent vaporization). Это наблюдение/регрессия, не доказательство всеобщего закона; вклад резонанса/очереди/dt/вторичного нагрева разведён отдельно.
- C++/Python speed (7 warm repeats): Python add_heat n=1/10/100/1000 p50 `0.030/0.045/0.200/2.033 ms`, p95 `0.043/0.049/0.242/2.352 ms`; C++ p50 median `0.0001/0.0003/0.0022/0.0171 ms`. Память: Python RSS Δ около bench `897024 B`, 1000 состояний RSS Δ `344064 B`, их serialized JSON `415660 B` (величины раздельно). GPU FPS не экстраполируется.
- Gate D SPF: parent cube `1 m3`, central volumes `[0.5,0.5]`, masses `[500,500] kg`; mixture Water/Copper masses `500/4480 kg`; merge K_loss = `K_before−K_after`, H_after−H_before=K_loss с точностью ≤1e-9 J.

## Что НЕ доказано / ограничения

- Нет UE/UBT/Editor/RHI/GPU/Monolith прогонов; нет свежих automation/RHI/скриншотов; база — master `edf378e7` (Codex-ветка `7abb51be` новее и не mergилась/не трогалась; её R2/R3 отчёты использованы только как внешние read-only наблюдения).
- Нет production acceptance, нет ратификации контракта, нет независимого ревью (`REVIEW_PENDING`), нет приёмки владельца.
- Pressure/EOS/pV работа не моделируются (U vs H различие явно объявлено; конденсированная модель хранит H_ref); плазменная фаза не моделируется.
- SPH/AM stepping OFF и физические блокеры (mixed resolution, REST, Uc jump, CFL) не решены; WMS water provider/quiescence не ратифицирован; SMS fracture objectivity открыта; ARS/SAR только предложения без runtime.
- Полная причинность рун (очередь/цель/резонанс/вторичный +20 K spread) и 44 руны в композиции не покрыты — проверены только Fehu/Isa/Raidho и enum audit; эффекты остальных не выдумывались.
- R2-числа взяты из внешнего read-only аудита Codex; в baseline их нет; R2 trace token Q раскрыт по внешнему ORDER-INPUT (1=Fehu, 2=Isa, 3=Raidho, Q=cast).

## Решения владельца

1. Канонический источник свойств Water / вариант строки CSV и судьба legacy `MakeWaterProfile`/`MakeAirProfile`; решение по Copper `t_boil` (0 vs 3134).
2. Стратегия исправления инициализации/отказов (Liquid 293 K, solid=1/E=0, silent clamps) и UE-слот для регрессионной проверки.
3. Ратификация `mc.state.v1`/транзакции и порядок интеграции (см. `STATE-CONTRACT-CANDIDATE.md`); WMS water provider/quiescence; SPH bundle/stepping; ARS/SAR read-only; SMS остаётся REVIEW_PENDING.
4. Назначение независимого ревью точного финального коммита.

## Минимальные изменения для Alpha14 (НЕ выполнялись; только план с зависимостями и rollback)

Зависимости: (D1) решение о свойствах Water; (D2) UE-слот; (D3) ратификация контракта.
1. `properties`: единый resolver Water/Copper (catalog row + provenance) + explicit legacy source; tests: parity CSV, initial-state 293 Liquid sf=0, partial plateaus, отказ на неизвестный материал/источник. Rollback: удалить resolver, вернуть factory (default OFF).
2. `state-init`: убрать зависимость от lazy-init; `MatterState`/Game profile initialization before first read; structured refusal instead of clamps. Rollback: feature flag default OFF.
3. `state-contract`: адаптер существующих `UMaterialStateComponent`/`FZoneBodyRecord` → `mc.state.v1` envelope (только чтение/запись в отдельном scope после ратификации), single-owner transaction; WMS provider отдельно. Rollback: удалить адаптер, WMS не откатывать назад по revision/tombstone.
4. `rune-cause`: журнал причин (Cast vs Contact vs Area/Secondary +20K, resonance, queue/target, dt) без изменения канона/лимитов; negative controls. Rollback: только diagnostics default OFF.
5. `SPH/AM`: не подключать до решения владельца и UE re-baseline; production stepping остаётся OFF. `SMS/WGS/ARS/SAR`: только read-only/handoff, без actuator/производства.

## Артефакты

`SPEC.md`, `SPEC.json`, `SPEC.sha256`, `AUTHORITY-MATRIX.csv`, `PROPERTY-SOURCE-SPLIT.md`, `STATE-CONTRACT-CANDIDATE.md`, `RUNE-CAUSE-MATRIX.csv`, `OPEN-BLOCKERS.json`, `CODEX-HANDOFF.md`, `REPRODUCE.md`, `REPORT.md`, `manifest.json`, `HANDOFF-COMMIT.txt`, `tools/` (matter_core.py/.hpp/.cpp/cpp_main.cpp, analytic_oracle.py, gate_*.py, run_all.py), `tests/test_core_unit.py`, `evidence/*.json|csv`, `evidence/summary.json`.
