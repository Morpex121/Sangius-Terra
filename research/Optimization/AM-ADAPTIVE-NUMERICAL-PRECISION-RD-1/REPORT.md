# AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1 — итоговый отчёт (RU)

**Вердикт: `PASS_SCOPED` (offline CPU-only R&D, research/reference only).** Production acceptance НЕ заявлен; UE/UBT/GPU/Monolith не запускались; контракт не ратифицирован; независимое ревью точного SHA — `REVIEW_PENDING`. Все PASS/FAIL и рекомендации вычислены скриптами из raw evidence (`evidence/summary.json`, `PRECISION-VERDICTS.json`), не hardcoded.

- База: `terralab/spf-am-unified-matter-core-1 @ b9582e2bd83840fd21ba852cd843882cf9cf3415` (SPF-AM-UNIFIED-MATTER-CORE-1 handoff; content `5ae0b88e`, SPEC freeze `4ded723f`, master `edf378e7`). Чистый worktree `C:/Users/Hasee/Desktop/projekt/Game-AdaptivePrecision`, ветка `terralab/am-adaptive-numerical-precision-rd-1`.
- Изоляция: изменены только файлы `Game/docs/R&D/AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1/**`; production/Config/Content/asset не тронуты; Codex `Game-CentralIntegration`, `Game-AM-SPH-CANDIDATE`, `Game-SPH-ADAPTIVE-WATER-RD-1` (`1d30178d`, content `1c703a00`), locked `Game-SPH-HYDRODYNAMIC-CORRECTION-RD-2`, SMS (`0313e4eb`), WMS/ARS/WGS/SAR/SPF читались read-only.
- SPEC заморожен и закоммичен ДО реализации: commit `9fcdf7ca79c18d6fd2c2a53ea40949c949285d05`; sha256 `SPEC.md edc44382…`, `SPEC.json 1111505a…`.

## 1. Что доказано (по гейтам/экспериментам)

| Блок | Статус | Ключевые факты (raw evidence) |
|---|---|---|
| C SPEC freeze | PASS_SCOPED | До реализации заморожены представления, бюджеты (T 1e-3 K, H 1e-2 J, fraction 1e-4, mass 1e-6 kg, position 1e-2 cm и т.д.), seeds/оракулы (Decimal 50 цифр, аналитические), критерии и правила FAIL; пост-результатных правок нет. |
| B Инвентарь | PASS_SCOPED | `PRECISION-MATRIX.csv`: 36 строк — поля/пути SPF/AM/SPH/SMS/WMS/WGS/ARS/SAR и `mc.state.v1`: единицы, диапазоны, динамический диапазон, накопление, пороги, реальный тип из источника, владелец, категория (UI/сериализация/active state/intermediate/accumulator), reducibility, рекомендация. Реальные типы подтверждены: `FMaterialProfile` float; `WaterSph` смешанный (FVector double LWC, FVolume/FLedgerEntry double, FParticle mass/density/pressure/energy float); `FFieldState`/`RuneTuning` float; SPF double; WMS integer revision/epoch + SHA-256 string; WGS ids/seeds; SAR exact MEMORY/MB; ARS presentation float32; SMS Python/NumPy float64. |
| D E1 слабое тепло | PASS_SCOPED | 0.037 K/step, alt/same sign, N=1e2..1e6: FP64 same-sign err 2.19e-7 K; **FP32 plain** падает с N=100, err 140.027 K на 1e6 (bias округления при больших T); FP32+FP64RES 2.19e-7; **FP16/BF16 plain** теряют шаг целиком (37000/37001 K); QUANT 0.1/0.01 same-sign 37000/3000 K; INT64 1e-3/1e-6 K+RES и QUANT_0.001+RES проходят. |
| D E2 фазовые циклы | PASS_SCOPED | 50 циклов 293→260.17572→293 K, плато плавления/кипения: FP64/FP32/FP32+RES drift 0, mid-fusion 273/0.5, mid-vapor 373/0.5; **FP16_J overflow 51** (h=1039597 >65504); BF16_J drift 787 J, sf err 5.74e-3 (бюджет 1e-4 fail); FP16_kJ drift 403 J, sf err 7.1e-4 fail; INT64/INT32 mJ exact 0, sf 0. |
| D E3 руны | PASS_SCOPED | 44-рунный enum/константы Fehu/Isa/Raidho (источник SPF-AM-UNIFIED Gate E); FP64/fixed int32 1e-3 K exact field err 0; FP32 absolute T err 2e-5 K (нарушает exact 1e-9, но R2 T в пределах 1e-4 K); BF16 field err 0.85 K, FP16 0.15, QUANT0.1 0.05; AB/BA Fehu-Isa эквивалентны, Fehu-Raidho порядко-зависим; R2 `11Q` 375.0607 Gas / `1Q1Q` 358.6486 Liquid сохраняются (запас 2.06 K над кипением); resonance cost: FP32 plain rel 8.47e-6 fail 1e-6, **FP32+FP64RES 9.96e-9 pass**, BF16 0.870, FP16 0.274 fail; резонанс отдельно от материала. |
| D E4 контакт+диффузия | PASS_SCOPED | Контакт Water 1/2 кг 350/300 K, dt=0.5/0.25/0.125: precision vs FP64: FP32 max 2.24e-4 K pass, FP32+RES 0; FP16 19.7 K, BF16 27.7 K, QUANT0.1 2.7 K fail; INT32/QUANT0.001 B 2.0e-3 K fail. **FP64 vs analytic 0.0223 K — модельная/интеграторная ошибка явного Эйлера (dt), записана и НЕ маскируется**. Phase contact Cu+Water: FP32 sf err 7.4e-7 pass, BF16 0.0596 fail, FP16 overflow. Диффузия 3 сетки: FP64/FP32 rel 7.23e-6 pass; INT64 7.12e-6, INT32 7.04e-5; FP16 6.26e-3, BF16 7.22e-2, QUANT0.001 8.04e-3, QUANT0.01 7.25e-2 fail. |
| D E5 разделение/merge | PASS_SCOPED | Слабый масс-леджер 800000 + 512×0.008 кг: **FP32 теряет все зёрна (err 4.096 кг)**; FP64 1.6e-8; FP32+RES 1.6e-8; BF16 1284 кг; INT64/INT32 scale 1e-3 кг exact 0. Координаты: FP32 world 0.00234 см на 512/2000 м (pass ≤0.01 см), **0.1 см на 100000 м fail**; local frame err 4.7e-9 см pass; INT32 0.001 см overflow на 100 км, INT64 ok. Merge: FP64 exact vs Decimal; FP32 err_p 4.79e-7 >1e-9 fail; FP16/BF16 gross fail. SPF separation core (f57118e) читается read-only: central 0.5/0.5 pass; FP32 plane 1/3 err ~1e-8; quantized 0.001 м сетка err 3.33e-4 м³; 1e-6 м err 3.3e-7; ядро KEEP_FP64. |
| E адаптивное представление | PASS_SCOPED | 3 уровня FP32/MIXED/FP64 с гистерезисом 0.8/0.2 бюджета, hold 5: adaptive max err 4.01e-4 K ≤1e-3, 3 перехода; без гистерезиса 5 переходов (теряет точность на критических импульсах); FP32 plain 5.08e-3 K fail; FP64 1.5e-11. Транзакции prepare/commit/replay/conflict/stale/abort/reload — все true; owner mismatch/refusal покрыт мутацией. 50 refine/coarsen + unload/reload: FP64 mass/H/p/COM err 0; MIXED err_mass/H 0, COM 4.0e-10 м, p 0; FP32 H err 0.0506 J fail; детерминизм 3/3 повторов; metadata 2176 B vs FP64 1024 B, serialized 122 vs 105 B, cycle p50 0.302 vs 0.106 мс (Python; MIXED медленнее в этой задаче); microstate loss declared. |
| E7 SPH known FAIL | PASS_SCOPED (FAIL preserved) | SPH-ADAPTIVE `1d30178d` B2/B4 FAIL подтверждены (B2 vmax 11.451 см/с, pressure err 0.8755; B4 front err 0.7553). Precision variants (FP64/FP32 storage/MIXED/FP16/fixed) ВСЕ остаются FAIL: FP32 storage pressure err 0.993, FP16 1.520, fixed 1.574; B4 front err 0.750..0.755. Никакого повышения статуса; production SPH stepping OFF. |
| E8 SMS | PASS_SCOPED в рамках модели; SMS production BLOCKED | В пределах remediation формулы `exact_epsc` (источник проверен read-only): elastic bar FP64/FP32 pass (FP32 rel 2.5e-8), FP16 NaN (overflow), BF16 4.6% fail, QUANT fail; damage threshold ramp 1e-5: FP64/FP32 exact step 2542, FP16 −130 шагов раньше, BF16/QUANT stall. SMS остаётся REVIEW_PENDING / Gate B FAIL; решатель не выбран. |
| F мутации | PASS_SCOPED | 9/9 мутаций реального пути обнаружены, clean path проходит, 3 детерминированных повтора: drop_residual, hidden_overflow_clamp, wrong_scale, damage_reset, double_count, wrong_sign, round_every_step, phase_threshold_shift, invalid_owner_transition. |
| G C++17 native CPU | PASS_SCOPED | clang++ 17 `-std=c++17 -O2 -Wall -Wextra -Werror` exit 0; `sizeof`: StateFP64 168, StateFP32 84, StateFP16Emulated 20, StateMixedFP32FP64RES 48, AdaptiveScalarC 56 B; 3× детерминизм; bench 1e6 ops p50: FP64 1.011 мс, FP32 2.287, FP32+RES 5.658, INT64+RES 14.421, adaptive 8.867; conversion p50 1000/1e5/1e6 = 0.0035/0.361/3.476 мс; Python RSS 19.91→20.68 МБ, serialized sizes отдельно; GPU NOT_RUN; эмуляция ≠ аппаратное ускорение. |
| H handoff | PASS_SCOPED | Package deliverables, raw JSON/CSV, tests, manifest raw/LF SHA-256 + git blob, HANDOFF-COMMIT, clean status; REVIEW_PENDING. |

## 2. Рекомендации по полям (сводка; полный список в `PRECISION-VERDICTS.json` / `PRECISION-MATRIX.csv`)

- **KEEP_FP64**: активные T/энтальпия-аккумуляторы; массовый леджер; `FVolume/FLedgerEntry` double; SPH pressure/density/velocity compute (до решения модельных блокеров); rune material thermal state и `MagicInjectionJBySource` ledger; SPF separation/stateful/property authority; WMS/WGS ID/revision/checksum/JSON numbers; SAR MEMORY/MB; merge p/L/COM/inertia; contact energy ledger; `mc.state.v1` ledger-поля.
- **FP32**: промежуточная арифметика контакта (2.24e-4 K ≤1e-3), поле диффузии (7.23e-6 ≤1e-3), ARS presentation transforms/LOD, UI температура.
- **MIXED**: thermal scalar storage FP32+FP64RES (только с residual; иначе FP32 plain падает); resonance cost (FP32+RES 9.96e-9); local-frame позиции (FP32 local + FP64 origin); адаптивный precision-кандидат с гистерезисом/residual; derived fraction/temperature readout; residual metadata.
- **QUANTIZED_CANDIDATE**: целочисленные rune field deltas (INT32 1e-3 K exact); хранение массы INT64 1e-3 кг (exact); bounded energy INT64/INT32 mJ; UI fraction display. Никогда не глобальное правило.
- **BLOCKED**: FP16/BF16 general physics (overflow/потеря точности); INT16/unbounded INT32 (overflow); глобальная квантизация 0.1/0.01/0.001; world-absolute FP32 позиции за локальным диапазоном; production SPH integration; SMS production elastic/damage/fracture; WMS water provider; любые GPU/VRAM/FPS заявления.

## 3. Что НЕ доказано / ограничения

- Нет UE/UBT/Editor/RHI/GPU/Monolith прогонов; FP16/BF16/fixed — программная CPU-эмуляция; hardware FP16/BF16/FP32 в UE/Chaos и GPU память/скорость не измерены; GPU FPS не экстраполируется.
- `mc.state.v1` и precision-контракт — кандидаты, не ратифицированы; локальный PASS не независимая приёмка; external review `REVIEW_PENDING`.
- SPH B2/B4 known FAIL сохранены; mixed resolution/CFL/REST/force-power/transition jump не решены; production SPH stepping OFF.
- SMS: REVIEW_PENDING, Gate B/C FAIL, fracture objectivity open, solver not selected; E8 — только синтетическая проверка чувствительности в пределах remediation-формул.
- E4 FP64 vs analytic контактная ошибка 0.0223 K — ошибка явного Эйлера (модель/dt), не скрыта и не приписана точности.
- Pressure/EOS/pV, химия/смешивание, универсальная прочность связи не моделируются; WMS/WGS/ARS/SAR ограничены своими scope (SAR observe-only, без actuator).
- Массовые/энергетические бюджеты проверены на выбранных сценариях (не полный перебор 5286 материалов/всех тел); extrapolation на другие материалы требует отдельного gate.

## 4. Решения владельца / следующие шаги

1. Ратифицировать или отклонить precision-контракт-кандидат (`CONTRACT-CANDIDATE.md`) и `mc.state.v1`; назначить независимое ревью точного финального SHA (сейчас `REVIEW_PENDING`).
2. Принять решение по SPH bundle/CFL/REST и SMS fracture (оба блокируют production независимо от точности); WMS water provider/WGS water shape/ARS/SAR read-only — отдельными гейтами.
3. Для `FVolume/FLedgerEntry`/`MagicInjectionJBySource`/частей LMS: перевод float-аккумуляторов в double/FP64+residual выполнять отдельным UE-гейтом с регрессией известных тестов, не в этом R&D.
4. Если нужен GPU/UE-план: отдельный lease/slot, реальные структуры/память/скорость измерить заново; не использовать CPU эмуляцию как GPU PASS.

## 5. Минимальные изменения для Alpha14 (НЕ выполнялись; с зависимостями и rollback)

Зависимости: (D1) ратификация precision-контракта; (D2) UE-слот; (D3) решение по SPH/SMS.
1. Precision-дескриптор в `mc.state.v1`: `precision_level/residual/err_bound/owner/revision/epoch/microstate_loss_declared`; default FP64; conversion only via transaction; tests — бюджеты из `ERROR-BUDGET.md`. Rollback: убрать поле/адаптер (default FP64).
2. Заменить float-аккумуляторы `InternalEnergy_J`, `MagicInjectionJBySource`, `FLedgerEntry.EnergyJ/DeltaEnergyJ` на double/FP64+residual (локально, с регрессией WaterSph ledger/latent). Rollback: feature flag OFF, вернуть float.
3. Rune field delta accumulator — целочисленный (INT32 1e-3 K) + FP64 thermal state; resonance cost FP32+FP64RES; не менять канон/лимиты. Rollback: flag OFF.
4. Local-frame позиции (FP64 origin + FP32 local) — только после UE LWC/Chaos проверки; world absolute остаётся FP64. Rollback: flag OFF.
5. FP16/BF16/глобальная квантизация — НЕ внедрять; только bounded fixed с overflow-refusal и residual после отдельного решения.
6. SPH/SMS/WMS/WGS/ARS/SAR — не менять production; сохранить OFF/REVIEW_PENDING/blocked статусы.

## 6. Deliverables

`REPORT.md`, `SPEC.md`/`SPEC.json`/`SPEC.sha256`, `PRECISION-MATRIX.csv`, `ERROR-BUDGET.md`, `BENCHMARKS.csv`, `CONTRACT-CANDIDATE.md`, `PRECISION-VERDICTS.json`, `OPEN-BLOCKERS.json`, `CODEX-HANDOFF.md`, `REPRODUCE.md`, `manifest.json`, `HANDOFF-COMMIT.txt`, `tools/` (prec_lib.py, oracle_prec.py, exp_core.py, exp_adaptive.py, exp_sph_sms.py, mutations_prec.py, cpp_prec.cpp, run_all.py, gen_manifest.py), `tests/test_precision_core.py`, `evidence/*.json|csv`.
