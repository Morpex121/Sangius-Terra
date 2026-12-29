# WATER-SYSTEM-COMPREHENSIVE-RD-2 — итоговый отчёт (RU)

**Дата:** 2026-12-24. **Центральная база:** `7abb51be6d543091abc9835c6a63f0f2b225ccae`
(`codex/central-integration-1`). **RD-2 worktree/ветка:**
`C:/Users/Hasee/Desktop/projekt/Game-WaterSystemRD2`,
`terralab/water-system-comprehensive-rd-2`.
**RD-1 сохранён:** `terralab/water-system-comprehensive-rd-1` @ `40eb6a52`
(`Game-WaterSystemRD1`) — не изменялся.
**Read-only ветки:** `terralab/am-numerical-core-native-1` @
`72763a869ccb2e389324a36182cabd0811cfb9cf`; `terralab/matter-interaction-native-1` @
`e781300f8fdd00273754effaecbd5ed22f3efcef`.
Статусы: `SOURCE_VERIFIED`, `CPU_EXPERIMENT_VERIFIED`, `NATIVE_SOURCE_UNVERIFIED`,
`GPU_NOT_MEASURED`, `UE_NOT_RUN`, `PRODUCTION_NOT_INTEGRATED`, `REVIEW_PENDING`.

Компиляция/UE/UBT/Editor/GPU/RHI/merge/push/активация production runtime не выполнялись.
Все production-файлы baseline не изменялись; добавлен только пакет
`Game/docs/WATER-SYSTEM-COMPREHENSIVE-RD-2/`.

---

## 1. Baseline reconciliation

- `WaterSphCore.cpp` на `7abb51be` **байт-в-байт** совпадает с базой RD-1 (`edf378e7`):
  blob `4cc34452fc04c3b68dda897446293a9b7d089dfa`; `WaterSphNeighbors.h`,
  `WaterSphCoarsen.cpp`, `WaterIceMotion.cpp`, `RuneShallowWaterSubsystem.*` тоже не
  изменились.
- Единственное изменение среди water-файлов: `Materials/MaterialProfile.h` —
  `MakeWaterProfile()` (строка 174) делегирует в `Materials/TerraWaterCatalog.h`
  (generated из `docs/data/materials.csv`): density 1000, kth 0.6, cp_s 2217,
  cp_l 4217, cp_g 2067, t_melt 273.0, t_boil 373.0, Lf 350016, Lv 2350080.
- `FCore::Step` в production не вызывается (0 совпадений); только `StepIce`
  (`RunePhysicsWorldSubsystem.cpp:388`) и `StepSleep` (`RuneShallowWaterSubsystem.cpp:323`).
  WMS-провайдера воды нет (только медный контур).

## 2. RC-01…RC-15 на `7abb51be`

| id | статус | краткое доказательство RD-2 |
|---|---|---|
| RC-01 | CONFIRMED | S1 WCSPH P_min −633.7 Па, vmax 0.633 м/с; S4 KE gain +0.4353 Дж; AM P_min −65.3 Па, post-CFL FAIL |
| RC-02 | CONFIRMED | S2 WCSPH ΔE/E0 +23.83% (1 мс) при consistent AM −0.175% (1 мс) |
| RC-03 | CONFIRMED | B=2000/γ=7 в WaterSphCore; AM max ρ 1066.6 (+6.66%); Tait depth error 28.9%@1м, 74.9%@10м |
| RC-04 | CONFIRMED | DFSPH dt=1/60 без подшагов: ρ_max 1549.7, vmax 2.274 (FAIL); с 1/240: 1000.4/0.137 |
| RC-05 | CONFIRMED | M1 naive mixed ρ 520–1271 (−48%…+27%), P −1979…8699 Па; merge/split код не менялся |
| RC-06 | CONFIRMED | только AABB clamp; S1 wall corrections 1228 у AM; oriented/moving boundary нет |
| RC-07 | CONFIRMED | у FCore нет rigid body API; Matter-ветка даёт только property proposals/adapters |
| RC-08 | **PARTIALLY_FIXED** | дрейф свойств устранён каталогом; тепло/фазы в SPH, литерал `LatentFusionJPerKg` и 273.0/273.15 остаются |
| RC-09 | CONFIRMED | WaterSphNeighbors.h без изменений; AM/DFSPH CSR только в кандидатах |
| RC-10 | CONFIRMED | код FCore без валидации (D12 RD-1 действителен); Validate только в новом кандидате |
| RC-11 | CONFIRMED | реконструкции поверхности SPH нет; RD-2 SURFACE — только исследование |
| RC-12 | CONFIRMED | SPI stepping OFF, WMS water provider/ARS/SAR bridges отсутствуют |
| RC-13 | CONFIRMED | LegacyLump в WaterSphCore не изменён; Monaghan только в AM/DFSPH кандидатах |
| RC-14 | CONFIRMED | одна константа GravityCmS2 и max(z,0) в WaterSphCore не изменены |
| RC-15 | CONFIRMED | StepSleep не изменился; S1 показывает остаточный гидростатический дефицит/vmax |

Итог: 14 CONFIRMED, 1 PARTIALLY_FIXED. `RC_RECLASSIFICATION.json`.

## 3. Сравнение решателей (одинаковые сценарии S1–S5)

**S1 гидростатика (4×4×8, dx=0.02, 1 с):**

| | WaterSphCore | AMSphHydroCandidate | DFSPH-порт |
|---|---|---|---|
| core ρ | 1032.9 (+3.29%) | 1045.6 (+4.56%) | 993.1 (−0.69%) |
| ρ min/max | 947.0/1126.5 | 995.3/1066.6 | 860.8/1000.4 |
| P min/max, Па | −633.7/2604.2 | −65.3/1141.6 | нет EOS |
| vmax, м/с | 0.6326 | 0.1479 | 0.1374 |
| критерии | vmax FAIL, P_min FAIL | vmax FAIL, P_min FAIL | vmax FAIL, max ρ err 13.9% FAIL; core/no-penetration PASS |

DFSPH без подшагов (dt=1/60): ρ_max 1549.7, vmax 2.274 — FAIL. SPlisHSPlasH по
умолчанию ограничивает dt (maxTimeStep 0.005, CFL 0.5), поэтому порт работает с
внутренними подшагами (4×1/240).

**S2 замкнутый патч:** WCSPH ΔE/E0 +23.83% / −2.38% / +4.98% (1/0.25/0.0625 мс);
AM Poly6 consistent −0.175% / +0.965% / −0.376% (R_num/E0 −0.00175/+0.00965/−0.00376,
критерий ≤1e-3 FAIL); AM cubic 1 мс +4.52%; DFSPH inward: dKE/KE0 −3.40%,
W_pressure=−5.2e-5 Дж, residual 0, импульс 3.7e-18; но свободный патч распался
(ρmean 610.6, max 847.6, ошибка 68.2% FAIL).

**S3 dam-break (0.30 с):** фронт 0.1/0.2/0.3 с: WCSPH 0.137/0.245/0.374 м (ρmax 1267.5,
KE 0.347); AM 0.118/0.220/0.347 (статус CFL_POST_CHECK_FAILED, max ratio 1.102,
ρmax 1213.1, KE 0.292); DFSPH 0.163/0.342/0.389 (ρmax 1062.3, KE 0.491, iter_p mean
12.81, 0 escapes).

**S4 свободная поверхность в покое:** KE gain: WCSPH 0.4353 Дж FAIL; AM 0.2303 Дж +
CFL_POST_CHECK_FAILED FAIL; DFSPH 0.0 PASS (<1e-6), но ρmin 606.6 (дефицит поверхности).

**S5 DFSPH closed-box ledger (вращение ω=2):** ΔKE/KE0 = −70.41%, W_pressure = ΔKE,
R_num = 0; импульс сохранён; ρ 995.4–1000.2. Вывод: pressure-проектор убирает
нормальную к стенке компоненту скорости; это нужно явно учитывать в ledger диссипации.

## 4. DFSPH CPU-эксперимент

Реализован порт SPlisHSPlasH (MIT, SHA `043c3730...`): cubic B-spline h=dx,
density/factor, divergence solve (Jacobi, maxErrorV 0.1%, maxIterV 100), constant-density
solve (minIter 2, maxIter 100, maxError 0.01%), boundary particles (2 слоя, V_b=h³,
static, pressure-factor 1.0 = буквальный SPlisHSPlasH Akinci-член), Monaghan viscosity
α=0.05, адаптивный подшаг. Литеральный порт без подшагов и/или с крупным dt даёт FAIL
(сохранён в результатах); с подшагами 1/240 стабилен: S1 ρ_max 1000.4 (mid-substep
1006.6, +0.66%), 0 проникновений, vmax 0.137 м/с, iter_p mean 56.45; S3 ρ_max 1062.3;
S4 KE gain 0; S5 импульс точен. Слабые места: свободная поверхность (13.9% дефицит),
стоимость итераций, отсутствие когезии/поверхностного натяжения, смешанное разрешение,
тепло/фазы.

## 5. Энергетический баланс

Учитывались KE, U_g (вектор g), U_eos (баротропная внутренняя энергия Tait), W_wall
(boundary ΔKE), W_visc (диссипация вязкости), R_num; для DFSPH — W_pressure и
boundary impulse. Полные таблицы — `ENERGY_BALANCE.md`.
- WCSPH current: R_num/E0 = +0.2383 / −0.0238 / +0.0498 — энергия не сохраняется.
- AM consistent: R_num/E0 = −0.00175 / +0.00965 / −0.00376 — улучшение на 2 порядка,
  но критерий ≤1e-3 не достигнут (FAIL сохранён).
- DFSPH: R_num = 0 точно (ΔKE = W_pressure); в S5 70.4% KE ушло в pressure-проектор
  (политика учёта — решение владельца, B-RD2-07).

## 6. Mixed-resolution (M1/M2)

- M1 (fine dx=0.01 + coarse dx=0.02, однородное состояние): pair-consistent
  переменная поддержка `h_ij=(h_i+h_j)/2`, `θ=ΣV_j W`, `F_ij=−V_iV_j(P_i+P_j)∇W`
  сохраняет импульс (drift 1.1e-17) и антисимметрию пар (0), но θ coarse 0.720
  (−28%), θ range 0.607–1.336, паразитное ускорение на стыке 611.6 м/с² — **FAIL**.
  Наивный production max-h: ρ 520–1271, ошибка 48%, P −1979…8699 Па, 312.5 м/с² —
  **FAIL**. Политика AM (no interaction): 0 сил, но давления не передаются — физический
  **FAIL**.
- M2 (fine низ + coarse верх, 1 с): колонна схлопнулась (zmax 0.037 м), vmax 0.520 м/с,
  средняя ошибка давления 138.8% — **FAIL**.
- Вывод: одной формулы пары недостаточно; нужно согласованное density/volume-map
  coupling (Bender2019) или обмен через представления AM (REST↔однородный патч↔
  heightfield/coarse grid), без смешения h в одном патче для первой TerraLab.

## 7. Реконструкция поверхности (M1–M4)

Сфера dx=0.02, R=0.10 (515 зёрен), сетка 29³, валидированный marching tetrahedra
(аналитический шар −0.5%; линейный куб 0.500000000002). Эррат RD-1 D10: старый
хелпер завышал объём; новые числа:

| Метод | ошибка объёма | iso ±10% разброс | temporal std |
|---|---:|---:|---:|
| M1 Poly6 iso 0.6·ctr | −16.18% | 11.12% | 0.055% |
| M2 Cubic iso 0.6·ctr | −14.53% | 10.11% | 0.135% |
| **M3 θ number-density iso 0.5·ctr** | **−5.90%** | **8.85%** | **0.075%** |
| M4 anisotropic prototype | −53.43% | 0.51% | 74.99% (FAIL) |

Победитель среди проверенных — M3 (cubic number-density); M4 прототип не откалиброван
(FAIL); для production — GPU marching cubes и отдельная калибровка iso.

## 8. Экспериментальный C++/HLSL кандидат

- `src/cpp/WaterDfsphCandidate.h/.cpp`: полный DFSPH-кандидат (SI double, cubic
  kernel, counting-sort CSR grid, boundary particles, factor/delta/pressure accel/
  aij_pj, divergence & constant-density Jacobi, Monaghan viscosity, ledger KE/
  W_pressure/W_visc/boundary impulse, Validate, adaptive substeps ≤MaxSubstepDt/CFL).
  `NATIVE_SOURCE_UNVERIFIED` (не компилировался).
- `src/hlsl/WaterDfsph.hlsl`: compute-шейдеры DFSPH (density/factor, delta, pressure
  accel, aij_pj, init/divergence/pressure Jacobi, apply velocity, integrate, Monaghan).
  `NATIVE_SOURCE_UNVERIFIED`, `GPU_NOT_MEASURED`.
- Лицензия: алгоритм SPlisHSPlasH MIT; код новый, уведомление — `LICENSE_NOTICES.md`.

## 9. Сохранить / заменить / адаптировать (итог)

- **Сохранить:** FVolume/FLedgerEntry (double ledger), WakeFromVolume решётчатый спавн,
  wake/anti-list, TerraWaterCatalog/EnvNorm (CSV row 3400), presentation-only VFX,
  FCore как диагностический эталон, AM-кандидат как reference.
- **Заменить:** pressure solver → DFSPH; ResolveCells → boundary particles; TMap-grid →
  CSR counting sort; CflSubstepCount → адаптивные подшаги; наивный merge/split →
  отключить для активного патча; LegacyLump → Monaghan; surface → M3-подход.
- **Адаптировать (MIT):** SPlisHSPlasH DFSPH/kernel/boundary/CFL defaults,
  CompactNSearch/cuNSearch CSR/sort, splashsurf surface, fluid-engine-dev FLIP/APIC
  (резерв/долгосрочно); DualSPHysics — идеи (LGPL-2.1, без копирования кода).

## 10. Блокеры и следующий шаг

Открытые блокеры — `OPEN_BLOCKERS.json` (B-RD2-01…13): решение владельца по solver,
UE/GPU слот, остаточные S1 vmax/поверхность, подшаги, когезия, mixed-resolution,
политика диссипации pressure-проектора, coupling с телами/теплом, поверхность,
стоимость итераций, 14 CONFIRMED RC, нескомпилированный кандидат.

**Следующий шаг:** CROSS-SYSTEM-COUPLING-NATIVE-1 определяет контракт вода↔поля/
тепло/тела (ledger, identity, dissipation channel); Qwen — независимый аудит формул
порта и воспроизводимость чисел; Codex — узкий гейт на master (убрать дублирующий
литерал `LatentFusionJPerKg`, заморозить контракт ledger), затем отдельный worktree/
слот: скомпилировать `WaterDfsphCandidate` в изоляции, перенести S1–S5 в UE automation,
затем CSR/boundary → GPU/HLSL → RTX 3060 замеры. Третий production SPH не создаётся:
единый путь — DFSPH (активный патч) + REST/heightfield представления AM.
