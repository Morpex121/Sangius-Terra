# SPH-VERIFICATION · INTEGRATION

Что и как переносить в production (без изменений в production в этой кампании).

1. **wall_dx** — в `TransferBedShear` (ветка `WallShearVariant==10` уже есть в порте Opus):
   ```
   if (WallY) Gx *= exp(-WallC * NuDt / (WallL*WallL));
   if (WallX) Gy *= exp(-WallC * NuDt / (WallL*WallL));
   ```
   с `WallL = Dx * 0.01` (м), `WallC = 2.0`. Включать флагом, сравнивать с baseline на UE-сцене.
2. **slowmode2** — не как физика, а как ускоритель сна: гейт `AllSupported && vmax<3*v_micro &&
   no external forcing`; при срабатывании применить `exp(-3νΔt/H²)` к скорости и сдвиг позиции
   `v·H²(1−F)/(3ν)`; откат при выходе за границы.
3. **Критерии сна** не менять.
4. **Леджер** — до исправления знака коррекции и учёта потенциала сна не использовать как аудит.
5. Контракт приёмки для UE: `Game.Water.SphSleepFullPath` должен дать те же 40/472 при 600 кадрах
   (baseline) и 0/512 с wall_dx; отдельно — прогон с наклоном и с движущимся дном.

Точки входа: `SOURCE/sph_verify.cpp` (порт), `TESTS/run_sph_verification.py` (матрица).
