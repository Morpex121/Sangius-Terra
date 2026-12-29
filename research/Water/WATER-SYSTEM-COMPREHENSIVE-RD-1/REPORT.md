# WATER-SYSTEM-COMPREHENSIVE-RD-1 — итоговый отчёт (RU)

**Дата:** 2026-12-24. **Baseline:** `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d`.
**Ветка/worktree:** `terralab/water-system-comprehensive-rd-1`,
`C:/Users/Hasee/Desktop/projekt/Game-WaterSystemRD1`.
**Пакет:** `Game/docs/WATER-SYSTEM-COMPREHENSIVE-RD-1/`.

**Главный вывод.** Текущая вода проблемна не одной случайной ошибкой, а связкой
доказанных причин: (1) свободная поверхность/границы без boundary-частиц дают
отрицательное давление до −2000 Па и самопроизвольное движение; (2) парная форма
давления не вариационна, энергия не сохраняется при любом dt; (3) EOS с B=2000 Па
даёт физически неприемлемую сжимаемость на глубине; (4) CFL считается грубо и не
обеспечивает устойчивость; (5) merge/split/coarsen ломают поддержку ядра; (6) нет
твёрдых границ/двусторонней связи с телами; (7) нет тепла/фаз в SPH; (8) ядро
отключено от production и AM (WMS/ARS/SAR). Текущий WCSPH-решатель **непригоден
как production-вода** без смены модели. Рекомендуемый путь: **incompressible
velocity-based SPH (DFSPH, резерв PBF) с boundary particles** для локального
активного представления + REST-объём (hydrostatic) + heightfield/coarse для дальних
вод, в рамках единого AM-контракта (одна физическая истина, ledger).

Статусы: `SOURCE_VERIFIED`, `CPU_EXPERIMENT_VERIFIED`, `NATIVE_SOURCE_UNVERIFIED`,
`GPU_NOT_MEASURED`, `UE_NOT_RUN`, `PRODUCTION_NOT_INTEGRATED`, `REVIEW_PENDING`.
Ни один production-файл не изменён; C++/HLSL не компилировались; UE/GPU не запускались.

---

## 1. Почему вода проблемна (доказанные причины)

Подробно — `CURRENT_WATER_AUDIT.md` и `ROOT_CAUSE_MATRIX.json`. Коротко:

| id | Причина | Доказательство |
|---|---|---|
| RC-01 | Дефицит соседей на свободной поверхности → P=−1979 Па, tensile instability | SOURCE `WaterSphCore.cpp:252–280`; CPU D0 (surface ρ=520.2, P=−1979.4), D1 (vmax 63–128 см/с при пороге 1; P_min −435…−1935 Па), D10 (P_min −1997 Па); UE-история: свободный блок +0.231 Дж, REST known-red (477/512, vmax 245 см/с) |
| RC-02 | Парная форма `(Pi+Pj)/(ρiρj)` не вариационна | SOURCE `WaterSphCore.cpp:300–339,323`; CPU D3: дефект мощности 2.0008 Вт против 0.0000 Вт у consistent; ΔE/E0 +23.8% (1 мс) / +4.98% (0.0625 мс) против +4.77% / −0.38%; UE-история 35.417/7.994 Вт |
| RC-03 | Жёсткость EOS не по масштабу водоёмов | SOURCE `WaterSphCore.h:81–82`; c0=3.74 м/с против ~1480; Tait-ошибка 5.87%/28.88%/58.85%/74.89% на 0.1/1/5/10 м (D1); для физического c0 нужно ~1542 подшага на кадр |
| RC-04 | CFL по HMax и устаревшим экстремумам | SOURCE `WaterSphCore.cpp:211–233,698–731`; UE-история отношения 2.93/6.207/2.065; D1 6–15 подшагов и всё равно vmax>100; D12 dt<0 интегрирует назад |
| RC-05 | Merge/Split/Coarsen ломают h/ρ/EOS-энергию | SOURCE `WaterSphCore.cpp:386–484`, `WaterSphCoarsen.cpp`; D7: слитое ρ=502.2, P=−1983.9 Па, Uc +0.009008 Дж; split Uc +0.002527 Дж, дети ρ=857.6/334.9; блок 64→32 mean ρ=729.9 (−27%), Uc +12.6% |
| RC-06 | Только AABB-clamp границы | SOURCE `WaterSphCore.cpp:108–160`; D4: импульс стенке −68.3 не в леджере, тонкая стенка 3 см при r=2 телепортирует в x=1, наклон/движущееся препятствие не выразимы, колонна при повороте g дрейфует −51.9 см |
| RC-07 | Нет связи SPH↔тело/Chaos | SOURCE `WaterSphCore.h` (нет rigid API); D5: Archimedes NOT_REACHABLE; P_bottom 1962.34 Па против 2158.2 (ratio 0.909) но тела/границы нет |
| RC-08 | Тепло/фаза вне SPH; дрейф `MakeWaterProfile` от CSV | SOURCE `MaterialProfile.h:173–194` vs `materials.csv:3400`; D8: 16016 Дж/кг (плавление), 90080 Дж/кг (испарение), cp_solid 127 Дж/(кг·К) |
| RC-09 | CPU-only AoS/TMap-grid, O(N²) fallback | D9 6/6 корректно; extreme coords fallback; UE-история 512 зёрен 31.6 мс/тик (5 подшагов), 148.1 мс (4 тика/27 подшагов); D11 Python 6.4→93.4 мс |
| RC-10 | Нет валидации NaN/dt/массы/радиуса | D12: NaN заражает 8/8; m=0 → P=−2000; r=0 теряет self; dt<0 KE 1.2509 Дж; g=inf → v=inf |
| RC-11 | Нет реконструкции поверхности SPH | D10: изоповерхность Poly6 +17.28% объёма, cubic +21.56%, чувствительность 7.6–23.3% |
| RC-12 | Разрыв с production/AM | grep: `FCore::Step` не вызывается в production; `RunePhysicsWorldSubsystem.cpp:387` только `StepIce`; WMS-провайдера воды нет |
| RC-13 | Вязкость — эвристический lump | SOURCE `WaterSphCore.cpp:345–366`; не лапласиан, без поверхностного натяжения |
| RC-14 | Одна константа g и потенциал через max(z,0) | SOURCE `WaterSphCore.cpp:296–299,373–380`; D6: неоднородное поле невыразимо, поворот g → vmax 69 см/с |
| RC-15 | Sleep не проверяет гидростатику | SOURCE `WaterSphCore.cpp:615–696`; known-red REST — не порог, а RC-01/03/04 |

## 2. Что уже решено (не переделывать)

Исторические гейты (точные run-id в `docs/STATUS.md`/`docs/NEXT.md` и
`docs/AM-SPH-INTEGRATION-PREFLIGHT-1/REPORT.md`, проверены как `SOURCE_VERIFIED` по
документам, свежих UE-прогонов не было):
- WATER-1/2/2-STAB/2-LEDGER/3a: lazy SPH core, двойной ledger, решётчатая масса
  m=ρ0dx³, латентный цикл ±1050048 Дж, VFX presentation-only (ноль массы).
- SPH-PRESSURE-SI-1: размерность давления (`100^5`), LOG-52 приняты в границах;
  production stepping выключен.
- SPH-NEIGHBOR-2: поиск соседей принят (и наш D9 подтверждает корректность пар).
- GEN-1: heightfield/water-дескрипторы terrain.
- Наш пакет подтверждает валидность CPU-зеркала (D0: Poly6 integral 1.0, градиент vs
  FD 2.0e-11, пара vs SI 1.5e-16, сумма импульсов 0) — на него можно опираться в
  следующих сессиях.

## 3. Что использовать непосредственно (открытые исходники)

- **CompactNSearch** (MIT, `4d07da2ed7c3f7fe084c9b7f22273d045d7ead51`): структура
  neighborhood search (counting sort/CSR) — прямая адаптация для замены `FNeighborGrid`.
- **cuNSearch** (MIT, `9575b429e4f51ff2b706f09ef062681247799089`): алгоритм GPU-сортировки/CSR
  для HLSL/D3D12 (CUDA не зависимость).
- **SPlisHSPlasH** (MIT, `043c373094728d599f4b3999a043fe6520bae662`): эталонные алгоритмы
  DFSPH/PBF/PCISPH/IISPH/WCSPH/PF и boundary models (`BoundaryModel_Akinci2012/Bender2019/
  Koschier2017`) — брать математику/структуру с MIT-уведомлением.
- **fluid-engine-dev** (MIT, `94c300ff5ad8a2f588e5e27e8e9746a424b29863`): FLIP/APIC,
  PCISPH, anisotropic points-to-implicit — эталоны и долгосрочные кандидаты.
- **splashsurf** (MIT, `47b64cc841ed4793b64c22e00051c07b53d78c63`): алгоритм реконструкции
  поверхности (`sph_interpolation.rs`, `marching_cubes.rs:100`, `dense_subdomains.rs:69–72`).
- **CubbyFlow** (MIT, `aac2e6ac21e6affaa46856eb434c95e6bca4a04a`): CUDA-PCISPH как источник
  алгоритма итераций.
- **DualSPHysics** (LGPL-2.1, `92c27e03c0fdcd082c306915934cf25194886f67`): только
  алгоритмы (cell division, boundary), код не копировать без LGPL-анализа.
- **CSV `docs/data/materials.csv:3400` (Water)** — единственный authority свойств:
  density 1000, t_melt 273, t_boil 373, kth 0.6, cp_solid 2217, cp_liquid 4217,
  cp_gas 2067, latent_fusion 350016, latent_vaporization 2350080.
- `docs/data/materials.csv:1659` (Ice): density 917, cp_solid 2230, cp_liquid 4230,
  cp_gas 2072, latent_fusion 351552, latent_vaporization 2357760 — учесть при фазовых
  переходах (сейчас `MakeWaterProfile` их не использует).

## 4. Что адаптировать

- DFSPH/PBF (SPlisHSPlasH MIT) → C++/HLSL: pressure solver, alpha/preconditioner,
  boundary particles; XSPH/искусственная вязкость.
- Counting-sort CSR neighbor list → C++/HLSL (в `src/hlsl/WaterSph.hlsl` прототип
  `CSBuildCellKeys/CSBuildNeighbors`; двухпроходный CSR — production-вариант).
- Consistent divergence-form pressure force → замена `StepForces:323`.
- Boundary models Akinci2012/Bender2019/Koschier2017 → boundary particles/SDF для
  AABB/мешей/движущихся тел.
- splashsurf-подобная реконструкция (anisotropic kernel + MC) → визуальный слой.
- CSV/EnvNorm resolver → `MakeWaterProfile`/`LatentFusionJPerKg` без литералов.

## 5. Что написать самим

- AM-контракт воды: ledger/identity/energy/impulse, адаптация представлений (ARS),
  бюджет (SAR), WMS-провайдер воды, мосты SPF↔AM↔SPH (сейчас отсутствуют).
- Тепло/фазовые процессы в SPF/AM (проводимость, плавление/замерзание/испарение/
  конденсация, скрытая теплота) и enthalpy-ledger.
- Двустороннюю связь с Chaos/SMS телами (boundary SDF/частицы + импульс в ledger).
- Тесты D0–D12 в UE automation (после слота), RHI-визуальную приёмку, замеры RTX 3060.
- Интеграцию GPU/RDG в UE (compute-граф, double buffering, readback), если свой
  solver пойдёт в production.

## 6. Сохранять ли SPH

Да, но не в текущем виде и не как единственное представление: **SPH уместен как
локальное активное представление** (активная область/взаимодействие), при условии
перехода на incompressible-решатель с boundary particles. Для покоя/дальних/больших
водоёмов SPH не нужен: REST-объём (hydrostatic) + heightfield/coarse. Текущий WCSPH
(B=2000, Tait) — диагностический/эталонный, production stepping остаётся выключен.

## 7. Какой решатель перспективен

- **Основной:** DFSPH (Bender & Koschier 2015) — нет акустического CFL/Tait-сжимаемости,
  контролируемая плотность, хорошие boundary models, естественная GPU-итеративность.
- **Резерв:** PBF (Macklin & Mueller 2013) — проще, но требует стабилизации/итераций
  (наш лабораторный прототип PBF неустойчив — `LAB_UNSTABLE`, это не приговор алгоритму).
- **Долгосрочно:** FLIP/APIC или MLS-MPM для больших объёмов/фаз/смесей; гибрид с
  DFSPH-патчем и heightfield.
- **Не основной:** починка текущего WCSPH (вариант A) — остаётся RC-03/производительность.

## 8. Как адаптировать разрешение

Не через наивный merge/split (RC-05: скачки ρ и Uc). Представления по вектору
активности/градиентов/фазы/бюджета (ARS), с консервативным обменом:
- REST (hydrostatic volume) ↔ локальный DFSPH-патч: спавн/возврат решётчатых зёрен
  m=ρ0dx³ с переносом T и ledger;
- coarse-тир: heightfield/дескрипторы (GEN-2) для дальних вод; FLIP/APIC-ячейки или
  coarse SPH с per-level support/rest density — только после проверки сохранения
  массы/импульса/энергии/состава (D7-расширение);
- измерять необратимую потерю информации при укрупнении (плотность, Uc, T) и
  оплачивать Δ в ledger; не допускать двойного учёта массы.

## 9. Как реконструировать поверхность

Сначала устранить RC-01 (иначе поверхность физически стягивается), затем:
- локальный патч: карта плотности на сетке (cubic spline/anisotropic kernel по
  splashsurf) + marching cubes/marching tetrahedra; iso 0.5–0.6·ρ_rest калибровать
  на аналитическом объёме (D10 показал +17.3% у Poly6 и чувствительность 7.6–23.3%);
- временная EMA нормалей/глубины; вода↔лёд/пар/пена — отдельные presentation-каналы;
- альтернатива для интерактива — screen-space fluid rendering (приближённые нормали/
  толщина); GPU-стоимость — `GPU_NOT_MEASURED`.

## 10. Как согласовать подсистемы

По `ADAPTIVE_WATER_CONTRACT.md`: AM/ledger — единственный владелец массы/импульса/
энергии/состава; SPH — кинематика активного представления; ARS выбирает представление
(read-only snapshot → решение), SAR (`SimLoadGovernor`) даёт бюджет/частоту, но не
режет физику; SPF — процессы/фазы; SMS/Chaos — тела и контакты через boundary/coupling;
WMS — персистентность (провайдер воды — новый гейт); WGS — исходные водоёмы. Порядок
обмена в кадре и инварианты — в контракте (§5).

## 11. Что реально для первой TerraLab

- Единый источник свойств (CSV row 3400), контракт AM/ledger.
- REST-объём (hydrostatic) для спокойной/дальней воды; heightfield-дескрипторы GEN-2.
- Локальный активный DFSPH-патч с boundary particles на ограниченный бюджет
  (ориентир 64k–262k частиц после GPU-замеров; на CPU — 512–4096 для лаборатории),
  двусторонняя связь с телами на уровне boundary/импульса.
- Поверхность локального патча — splashsurf-алгоритм или screen-space; визуал не
  подменяет физику.
- Честно: полноценная несжимаемая вода на 1 км мире/глубоких озёрах/произвольных
  магических полях — НЕ первая TerraLab; это представления + бюджеты + GPU.

## 12. Что нужно полноценной игре

GPU-решатель (DFSPH/FLIP/APIC/MPM-гибрид) в D3D12/HLSL с SoA/CSR/sort/prefix,
GPU-resident состоянием и контролируемым readback; multi-resolution coupling с
консервативным обменом; фазы/тепло/химия через SPF/AM; произвольные поля ускорений
(руны/гравитация/невесомость); двусторонняя связь с Chaos/SMS/персонажами/разрушением;
поверхность/пена/брызги/пар/лёд; WMS/ARS/SAR в полном объёме; замеры RTX 3060 Laptop
(6 GB VRAM общая с игрой); RHI-приёмка по канону.

## 13. Какие исходники готовы (в пакете)

| Файл | Что | Статус |
|---|---|---|
| `scripts/sph_lab.py` | CPU-зеркало ядра + consistent/PBF/PCISPH-прототипы, neighbors, marching tetrahedra | CPU_EXPERIMENT_VERIFIED (D0) |
| `tests/run_experiments.py` | D0–D12, воспроизводимо | CPU_EXPERIMENT_VERIFIED |
| `raw/results_raw.json`, `raw/run_log.txt` | сырые числа/лог | evidence |
| `src/cpp/WaterSphResearch.h` | C++ research: kernels, counting-sort neighbors, Akinci boundary, consistent pressure, XSPH, DFSPH-lite, local CFL | NATIVE_SOURCE_UNVERIFIED |
| `src/hlsl/WaterSph.hlsl` | HLSL compute прототипы (cells, neighbors, density, pressure, integrate, XSPH) | NATIVE_SOURCE_UNVERIFIED + GPU_NOT_MEASURED |
| `SPEC.md/json`, `CHANGELOG.md` | замороженная методика и правки | — |
| `CURRENT_WATER_AUDIT.md`, `ROOT_CAUSE_MATRIX.json` | Gate A | SOURCE+CPU |
| `SOURCE_MAP.md`, `LICENSE_MATRIX.md` | Gate B | SOURCE_VERIFIED |
| `SOLVER_COMPARISON.md` | Gate C | CPU+SOURCE |
| `GPU_ARCHITECTURE.md`, `SURFACE_RECONSTRUCTION.md` | Gate F | GPU_NOT_MEASURED |
| `ADAPTIVE_WATER_CONTRACT.md` | Gate E | DESIGN |
| `INTEGRATION_HANDOFF.md`, `IMPLEMENTATION_MAP.md` | Gate H/G | DESIGN |
| `OPEN_BLOCKERS.json`, `ACCEPTANCE_MATRIX.json`, `manifest.json` | учёт/передача | — |

## 14. Что не проверено

- `UE_NOT_RUN`: свежие `GameEditor`/automation/RHI-прогоны (запрещены условиями).
- `GPU_NOT_MEASURED`: ни одного HLSL/D3D12/RHI запуска; память/время GPU — оценка.
- `NATIVE_SOURCE_UNVERIFIED`: C++/HLSL не компилировались.
- Внутренности `UShallowWaterSubsystem`, NVIDIA Flex/PhysX, Niagara Fluids — `UNKNOWN`.
- PBF/PCISPH лабораторные прототипы не валидированы против открытых эталонов
  (PBF-прототип `LAB_UNSTABLE`).
- `REVIEW_PENDING`: независимая проверка пакета не проводилась; приёмка владельца — нет.

## 15. Следующий конкретный шаг Codex

1. Прочитать `INTEGRATION_HANDOFF.md`, `ADAPTIVE_WATER_CONTRACT.md`,
   `ROOT_CAUSE_MATRIX.json`, `raw/results_raw.json`; воспроизвести
   `python tests/run_experiments.py` (из каталога пакета) и сверить D0/ключевые числа.
2. **Решение владельца:** утвердить основной путь (DFSPH + boundary particles + REST +
   heightfield) и резерв (PBF/FLIP/APIC); утвердить единый источник свойств воды
   (CSV row 3400 через `EnvNorm`/`ImportFromRow`) и исправить `MakeWaterProfile` +
   `LatentFusionJPerKg` отдельным узким гейтом на `master` (без production SPH).
3. В изолированной ветке: C++ CPU-прототип DFSPH с boundary particles (по `src/cpp/
   WaterSphResearch.h` как отправной точке), D0–D12 на нём; без UE-слота не заявлять PASS.
4. Затем запросить эксклюзивный UE 5.8 слот: UE-automation D0–D12, RHI-визуал по
   `SURFACE_RECONSTRUCTION.md`, perf на RTX 3060 Laptop; после этого — GPU/HLSL и
   интеграция в AM/WMS/ARS/SAR по контракту.
