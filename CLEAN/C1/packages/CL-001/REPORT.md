# REPORT · CL-001 — Остаток REST после 600 шагов (CPU-порт WaterSph FCore + минимальная no-slip поправка)

## База

- production SHA: `09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6`
- cloud-lab SHA: `4a08187aba495364349edd74880856642bd64a55`
- контракт: central/1 (`solve(case) -> [residual, sleep_to_volume]`, CLI stdin/stdout, exit 2 на нечисловых входах)
- точка сопоставления: `Runes/WaterSphCore.cpp` / `Runes/WaterSphCoreTests.cpp` (`Game.Water.SphSleepFullPath`)

## Воспроизведение дефекта вне UE

Переносимый C++-порт `SOURCE/sph_core_port.cpp` (g++ 14.2, `-ffp-contract=off -fno-fast-math`) воспроизводит
опубликованные данные UE **до поправки** (RESULTS/reproduce.json):

| Показатель | UE evidence | CPU baseline |
|---|---|---|
| residual (активные зёрна из 512) | 40 | 40 |
| SleepToVolume | 472 | 472 |
| first_sleep_frame | 78 | 78 |
| max_substeps | 7 | 7 |
| peak speed, см/с | 150.004 | 150.004 |
| sleep_mass_kg | 3.776 | 3.77600018 |

Причина отказа у всех 40 зёрен одна: `speed_above_micro`. Все 40 — в контакте с вертикальной стенкой
(`|x| = 98` или `|y| = 98`, `z = 2`), движутся тангенциально к стенке со скоростью 1.22–1.24 см/с,
`LowEnergyFrames = 0` (энергетический порог и порог скорости не достигаются).
Затухание до 600-го кадра идёт только через придонное трение: τ = H²/(3ν) ≈ 3.5 с при H ≈ 1.4 см,
то есть за 10 с сценария частицы у стенки «не успевают» уснуть.

## Минимальная поправка (кандидат, не применена к production)

Вертикальные стенки бассейна рассматриваются как твёрдые no-slip поверхности, как и дно: в `TransferBedShear`
для частицы в контакте со стенкой тангенциальная к стенке компонента получает тот же ламинарный сток
`F = exp(-3νΔt/H²)` (Fx умножается на F для стенки по Y; Fy — для стенки по X).
Порог сна, критерии, бюджеты, журнал и массы не меняются; потерянная кинетическая энергия по-прежнему идёт в `BedLossJ`.
Патч: `patches/CL-001-water-sph-wall-noslip.patch` (context = WaterSphCore.cpp @ 09ca678c).

## Результаты

| | baseline | fix |
|---|---|---|
| residual | 40 | **0** |
| SleepToVolume | 472 | **512** |
| sleep_mass_kg | 3.776 | **4.09600019** |
| first_sleep_frame | 78 | 78 |
| max_substeps | 7 | 7 |
| peak speed, см/с | 150.004 | 150.004 |
| масса в объёме, кг | 4000 + 3.776 | 4000 + 4.096 (расхождение 1.9e-7) |

## Инварианты (RESULTS/invariants.json)

- массовый баланс: `volume_initial + sleep_mass == volume_final`, невязка 0.0 при допуске 1e-6;
- импульс: residual_momentum = [0,0,0]; горизонтальные компоненты wall_impulse < 1e-5 (симметрия), вертикальная −118.15 Н·с уходит в дно (bed_impulse +118.15);
- диссипация: `bed_loss + wall_loss + sleep_loss ≤ initial_potential_J`;
- минимальность: трасса fix совпадает с baseline до кадра 122 (первый контакт со стенкой), расхождение — с 122-го.

## Устойчивость

- порядок частиц: 5 перестановок (seed 1,2,3,5,8) → [0,512], sleep_mass 4.096 (RESULTS/order-independence.json);
- шаг времени: dt = 1/30, 1/60, 1/120, 1/240 с при одних и тех же 10 с модельного времени → [0,512] (RESULTS/dt-stability.json);
- размеры: side = 3,4,6,8 → [0, N³]; бассейны [-40..40,0..60], [-100..100,0..50] → [0,512];
- **бассейн [-60..60,0..80] → residual 44** (см. LIMITATIONS.md: поправка не универсальна для более глубоких бассейнов).

## Мутации (RESULTS/mutations.json)

- M0_no_fix (baseline) → [40,472]: контракт ловит;
- M1_x_walls_only → [20,492]: контракт ловит;
- M2_over_damped → [0,512]: контракт не отличает, ловит проверка минимальности (расхождение трассы до кадра 122).

## Нечисловые входы (RESULTS/negative.json)

7 негативных случаев (side=0, dx<0, frames=0, inverted basin, micro=0, side="8", volume=null) — все отклонены с exit 2.

## Стоимость (RESULTS/cost.json)

полный прогон 600 кадров, 512 частиц, 2 vCPU: baseline 0.689 с (median), fix 0.747 с (median) → +8.4 %;
в UE-патче — O(1) на зерно (две булевы проверки и два умножения), без изменения порядка обхода.

## Тесты

`python3 -B TESTS/test_cl001.py` → `Ran 17 tests ... OK` (уникальные проверки: воспроизведение UE, причина,
минимальность, инварианты, порядок, dt, размеры, негативные входы).

## Команды

```bash
cd packages/CL-001
python3 -B TESTS/test_cl001.py
python3 -B EXPERIMENTS/run_all.py
echo '{"side":8,"dx_cm":2,"basin_cm":[[-100,-100,0],[100,100,100]],"volume_kg":4000,"frames":600,"seed":11,"micro_cm_s":1}' | python3 -B SOURCE/solve.py
```
