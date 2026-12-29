# STABILITY_ABLATION — Gate C (RU)

Статус: `CPU_EXPERIMENT_VERIFIED_SCOPED` (Python proxy). Критерии заморожены в SPEC.md;
FAIL сохранены. Числа — `raw/rd3_results.json:C_stability`.

## 1. C1 — колонна 4×4×8 dx=0.02, 1.0 с (bc: boundary particles, dt_sub=1/240, α=0.05)

| Вариант | vmax last10 | core ρ err | max |ρ−ρ0|/ρ0 | ρmin/ρmax | iter_p mean | escapes | критерии |
|---|---:|---:|---:|---|---:|---:|---|
| V0 baseline (RD-2 port) | 0.1364 м/с | −0.69% | 13.92% (поверхность) | 860.8/1000.4 | 56.45 | 0 | vmax FAIL, maxρ FAIL; core PASS, escapes PASS |
| V1 boundary factor 2 | 1.0027 м/с | −10.63% | 66.34% | 336.6/1010.1 | 43.32 | 6 | FAIL (все физические, escapes 6) |
| V2 XSPH ε=0.05 | **0.0884 м/с** | **+0.01%** | **0.03%** | 999.95/1000.26 | 61.92 | 0 | vmax FAIL; core PASS, maxρ PASS, escapes PASS |

- V1 (зеркальное давление ×2) **ухудшил** стабильность при адаптивном подшаге —
  отклонён (FAIL сохранён).
- V2 XSPH устраняет поверхностный дефицит плотности (0.03% vs 13.9%) и даёт
  ρmin 999.95, но: (а) vmax 0.0884 м/с всё ещё >0.01 (FAIL); (б) XSPH — диссипативное
  сглаживание скоростей, меняет KE/импульс (W_xsph учтён в ledger; физическая цена,
  trade-off); (в) iter_p вырос 56.45→61.92. Не выдаётся за PASS исходного критерия.
- V0 2 c: vmax 0.097; V2 2 c: vmax 0.0437 — длительный покой не достигнут ни у одного
  (исходная цель 0.01 м/с FAIL).

## 2. C1b — высоты/разрешение (1.0 с)

| Вариант | vmax | core ρ err | max |ρ−ρ0|/ρ0 | iter_p mean |
|---|---:|---:|---:|---:|
| V0 nz=6 (высота 0.12 м) | 0.0934 | −1.78% | 23.35% | 38.55 |
| V2 nz=6 | 0.0948 | +0.01% | 0.03% | 41.76 |
| V0 dx=0.015 | 0.0906 | 0.00% | 0.14% | 66.54 |
| V2 dx=0.015 | 0.0671 | +0.01% | 0.02% | 71.34 |

Вывод: дефицит плотности поверхности на грубой сетке dx=0.02/nz=6 большой (13.9–23.4%),
XSPH его снимает, но цена — диссипация и рост итераций; vmax не достигает 0.01 м/с.

## 3. Остальные сценарии

| Сценарий | Результат | Вердикт |
|---|---|---|
| C2 closed box no-grav V0 | maxρ err 0.0%, vmax 0, iter_p 2.0 | PASS |
| C2 closed box grav V0 (visc 0.05) | maxρ err 0.48%, vmax last10 0.094 м/с, iter 27.66 | maxρ PASS; vmax не критерий C2 |
| C2 closed box grav best (V2) | maxρ err 0.10%, vmax 0.0793, iter 28.92 | maxρ PASS |
| C3 free drop sphere (515, 0.20 с) | mass 4.12→4.12; P drift 8.083440000000033 = Σm·g·t (4.12·9.81·0.2=8.08344; остаток 3.3e-14); vmax 1.962=9.81·0.2; KE 7.93; com_z −0.20029 (дискр. sympl. Euler −0.1962−0.0041); ρ 468…999.97 (surface deficit 53%, finite); 48 substeps | mass/finite PASS; плотность поверхности FAIL (нет когезии/поверхностного натяжения) |
| C4 free patch 1.0 с | KE gain 0.0 PASS; ρ 606.6…999.97, maxρ err 39.34% (surface deficit) | KE PASS; плотность поверхности FAIL |
| C5 dam-break 0.30 с | front 0.1625/0.3415/0.3871 м на 0.1/0.2/0.3 с; ρmax 1062.3; KE 0.55545; escapes 0; iter_p mean 12.0 | escapes/стабильность PASS; KE отличается от RD-2 S3 (0.4905) из-за адаптивного frame (force/CFL подшаги), см. CHANGELOG |
| C6 inclined vessel g=(4,0,-9) | V0: vmax 0.1559, maxρ err 2.76%, slope 2.0666 vs expected 0.5 (rel err 3.13 = 313%); V2: vmax 0.1053, maxρ err 0.02%, slope 2.0452 (rel 3.09) | vmax FAIL; pressure slope FAIL (несмотря на плотность у V2 — гидростатический профиль давления DFSPH не установился за 1 с; см. ENERGY_AUDIT/ACCELERATION_FIELDS) |
| C7 moving piston (0.5 с, 0.05 м/с) | statuses OK, 120 substeps, mass 1.024→1.024, finite, escapes 0, x_max_fluid 0.0637, ρmax 1006.8 | PASS (mass/finite/escapes) |
| C8 floating body | NOT_RUN — нет rigid body coupling в DFSPH (cross-system coupling pending) | NOT_RUN |

## 4. Вывод Gate C

1. Причина S1/S2 FAIL: (a) поверхностный дефицит плотности при cubic h=dx (свободная
   поверхность физически не имеет соседей; DFSPH запрещает только over-density, поэтому
   ρ поверхностных зёрен 860/468/606 — это не «ложная» масса, а измерение дефицита
   поддержки); (b) колебания/медленное затухание без достаточной физической вязкости
   (vmax 0.136 м/с на 1 с, 0.097 на 2 с); (c) boundary factor 2 не лечит, а ломает;
   (d) XSPH снимает дефицит плотности, но вносит диссипацию и не достигает vmax≤0.01.
2. Ни один вариант не проходит исходный RD-2 критерий S1 vmax≤0.01 м/с → **PARTIAL**;
   дальнейшее — либо физическая вязкость/вязкая граница (требует калибровки и ledgerные
   потери), либо переход к представлению REST для спокойной воды (Gate F), либо
   particle shifting/поверхностная коррекция с проверкой conservation (future gate).
3. C7 (moving boundary) работает по mass/finite/escapes; C6 (наклонная гравитация) —
   плотность у V2 хорошая, но pressure-slope FAIL; C8 NOT_RUN.
