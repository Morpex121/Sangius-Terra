# INTEGRATION · CL-001

## Базы

- production: `09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6`
- cloud-lab: `4a08187aba495364349edd74880856642bd64a55`

## Точка сопоставления

`project/Source/Game/Runes/WaterSphCore.cpp`, функция придонного трения (в патче — `TransferBedShear`, район строк 234–244 @ 09ca678c).

## Изменение

Перед применением ламинарного стока вычислить множители:

```cpp
double Fx=Factor,Fy=Factor;
const bool WallX=P.Pos.X==Boundary.Min.X+P.RadiusCm || P.Pos.X==Boundary.Max.X-P.RadiusCm;
const bool WallY=P.Pos.Y==Boundary.Min.Y+P.RadiusCm || P.Pos.Y==Boundary.Max.Y-P.RadiusCm;
if(WallY) Fx*=Factor;
if(WallX) Fy*=Factor;
...
P.Vel.X*=Fx;
P.Vel.Y*=Fy;
```

(точный diff — `patches/CL-001-water-sph-wall-noslip.patch`).

## Что ожидать в UE

- `Game.Water.SphSleepFullPath`: residual 40 → 0, SleepToVolume 472 → 512, sleep_mass 3.776 → 4.096 кг;
- первые 122 кадра трассы не должны измениться (проверка минимальности);
- остальные Water-тесты не ослаблять и не менять пороги.

## Ограничение

Поправка проверена CPU-портом; для бассейна [-60..60, 0..80] обнаружен остаток 44 — интеграцию
стоит помечать как PARTIAL до решения Opus по геометронезависимой модели (OPUS-HANDOFF.md).

## Стоимость

O(1) на зерно в придонной ветке; полный CPU-прогон +8.4 % (0.689 → 0.747 с).
