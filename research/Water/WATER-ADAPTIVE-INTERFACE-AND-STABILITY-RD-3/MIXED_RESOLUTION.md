# MIXED_RESOLUTION — RD-3 (Gate E)

Статус: `CPU_EXPERIMENT_VERIFIED_SCOPED`. Критерии RD-2 сохранены (interface accel
≤0.981 м/с², θ err ≤5%, M2 vmax≤0.05, pressure rel ≤0.25); FAIL сохранены.
Числа — `raw/rd3_results.json:E_mixed_resolution`.

## 1. Варианты

- **V0 naive production max-h (Poly6)**: ρ=520.2–1270.7, max err 47.98%, P −1979.4…8699.4 Па,
  interface accel 312.55 м/с² (RD-2, воспроизведено) — **FAIL**.
- **V1 symmetric h_ij** (`h_ij=(h_i+h_j)/2`, volume SPH): θ fine 0.9479, coarse 0.7197
  (err 28.03%), range 0.6066–1.3359, interface accel 611.6 м/с² (RD-2) — **FAIL**.
- **V2 graded transition layer**: 1D x-слои fine dx=0.01 (4 слоя) → transition
  dx=0.013333 (2 слоя) → coarse dx=0.02 (2 слоя), V=h³, cubic pair h_ij.
  N=90 (64 fine + 18 transition + 8 coarse), pairs 741.
  θ: fine mean 0.8116, transition 0.7892, coarse 0.6546; range 0.6066–1.0298;
  max err 39.34%; interface accel **191.19 м/с²** (all 224.11), antisymmetry residual 0.
  Эволюция 0.1 с: max speed 1.991 м/с, momentum drift 1.14e-17 (PASS).
  Против V1 accel снизился 611.6→191.2 м/с² (в 3.2×), но критерий 0.981 **FAIL**,
  θ err 39.3% **FAIL**.
- **V3 separate homogeneous patches + transfer ledger** (Gate F): интерфейс не через
  SPH-силу; mass/momentum/enthalpy/species/volume консервируются событиями
  (F1/F2 PASS); давления/сдвиг через интерфейс не передаются как SPH-сила.

## 2. M2 — смешанная гидростатическая колонна (1.0 с)

| Вариант | vmax, м/с | P range, Па | P rel err mean | θ range | вердикт |
|---|---:|---|---:|---|---|
| V1 symmetric h_ij | 0.5201 | −837.4…1349.3 | 1.388 | 0.9254–1.0764 | FAIL (vmax, pressure) |
| V2 graded | 6.2929 | −1999.3…3628.2 | 1.234 | 0.3183–1.1593 | FAIL (коллапс/разлёт, z_max 8.32) |

V2 graded не удержал колонну (Tait-отрицательное давление на поверхности + θ дефицит);
честный FAIL.

## 3. M3 — shear interface (тангенциальный скачок ±0.01 м/с)

- V1: max accel 624.19 м/с² (same interface pressure mismatch), momentum drift 8.5e-18,
  KE 1.28e-5 → 0.04142 Дж за 0.1 с (неустойчивый рост KE при fixed dt=0.0005).
- V2 graded: max accel 917.44 м/с², momentum drift 8.6e-18, KE 6.4e-6 → 0.02977 Дж.
- Примечание: pair force в кандидате — только давление (нет вязкого сдвигового члена);
  сдвиг переносится адвекцией; вязкая связь через интерфейс — открытый вопрос.

## 4. M4 — repeated split/merge ledger (5 циклов)

Mass 2.0 кг, P=(2,0,0), enthalpy 1000 Дж, species water 2.0, volume 2e-3 — сохранены
точно (mass 2.0, momentum [2,0,0], enthalpy 1000.0, species {water:2.0}, volume 0.002).
На каждом merge записан `unresolvedEnergyJ` = KE_children − KE_parent (по 0.04 Дж ×5 =
0.2 Дж); потеря градиентов (velocity variance/DOF) учтена явно; микросостояние после
агрегации не восстанавливается (честно).

## 5. Вывод

1. Физически корректное смешение разрешений **не решено**: ни naive, ни symmetric,
   ни graded transition не проходят interface accel ≤0.981 м/с² и θ err ≤5%; M2 FAIL.
2. Graded transition улучшает интерфейс в 3.2× относительно symmetric (611.6→191.2),
   но остаётся на 2 порядка выше аналитического нуля (равновесие однородной жидкости).
   Причина: локальная плотность числа частиц θ на стыке уровней не равна 1 (нужна
   density/volume-map коррекция или per-level rest density с согласованным constraint
   Jacobian, а не простая формула пары).
3. **Безопасная архитектура для TerraLab:** однородные по h патчи (DFSPH) без
   смешения разрешений внутри одного SPH-патча; переходы разрешений/представлений —
   через TransferLedger (REST↔patch↔coarse/heightfield) с консервативным обменом
   mass/momentum/enthalpy/species/volume и явным unresolvedEnergy; это не закрывает
   mixed-resolution blocker (E3/SMS), а обходит его в runtime.
4. Энергия/момент/масса при split/merge: conserved (PASS); unresolved KE и потеря
   градиентов явно в ledger; смешивать разные разрешения в одном патче запрещено до
   отдельного гейта с volume/density-map coupling (Bender2019) и повторным M1/M2.
