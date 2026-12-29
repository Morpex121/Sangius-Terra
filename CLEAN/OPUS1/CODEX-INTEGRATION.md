# CODEX-INTEGRATION · что менять в production

Базы: production `09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6`, cloud-lab `4a08187aba495364349edd74880856642bd64a55`.
Ничего из перечисленного мной не применялось — только предложения.

## CI-1 · Отклонить патч CL-001 (Haiku)
Файл: `patches/CL-001-water-sph-wall-noslip.patch` в CLOUD-LAB-CAMPAIGN-1.
Причина: регрессия в глубоком бассейне (baseline 4 → фикс 44), нефизичный масштаб длины (H), неверный
учёт импульса/энергии (стенка пишет в дно).
**Действие:** не мержить; в журнал — «отклонено, см. SPH-BOUNDARY-RESEARCH.md §2».

## CI-2 · CL-001: горизонт
- Тест `Game.Water.SphSleepFullPath`: 600 → **700** кадров (или допуск: ≥98 % к 600-му кадру).
- Обновить `ACCEPTANCE.md` CL-001 и записать причину (τ = 3.6 с, 10 с = 2.8τ).
- **Проверка:** baseline даёт [0, 512] на 700 кадрах без изменений физики.

## CI-3 · D-001 / D-002
- `FractureGC.cpp:535`: `HalfState.Charge = w * BodyCharge` (по объёму/массе, как в SLICE).
- `FractureGCTests.cpp:836`: критерий `sum(halves.Charge) == parent` с допуском ULP.
- Добавить `VerifyPartition` (масса, импульс, момент, энергия, заряд) после разреза в тестах.

## CI-4 · Пристеночное замыкание (если CI-2 не принимается)
В `WaterSphCore.cpp` (район `TransferBedShear`):
```
const double DxM = 0.02;                       // ширина пристеночной ячейки, м
const double WF  = std::exp(-2.0 * NuDt / (DxM * DxM));
if (WallY) Fx *= WF;
if (WallX) Fy *= WF;
```
и **отдельный** учёт импульса/энергии стенки (`WallImpulse`, `WallLossJ`), не в дно.

## CI-5 · Знаковая конвенция леджера (D-007)
- `AddFlow`: `Loss` → `+= abs(Amount)`; `Gain` → `-= abs(Amount)`.
- Аудит всех вызовов; `TerraSystemLinks.cpp:1148` — отдельно.

## CI-6 · Единый тепловой леджер
- Слить `BedLossJ`, `WallLossJ`, `WallCorrectionJ`, `SleepLoss*`, джоулев нагрев в один `Heat`.
- Проверка: `Σ потерь ≤ E_initial` на каждом сценарии.

## CI-7 · Источник B (D-003)
- Диполь материала: `B(r) = (μ0/4π)(3(m·r̂)r̂ − m)/r³`, `m` из `MaterialData`.
- Проверка: `ApplyLorentzForce` получает ненулевое B в сценарии с магнитом.

## CI-8 · Регрессионный набор геометрий
- Добавить сцены: std, deep, mid, narrow, shallow (как в `RESULTS/sph_boundary.json`).
- CI-гейт: любое изменение SPH должно давать 0 residual на 700 кадрах во всех.

## Порядок

1. CI-1, CI-2 (или CI-4), CI-3 — сразу.
2. CI-5, CI-6 — после аудита.
3. CI-7, CI-8 — следующая итерация.
