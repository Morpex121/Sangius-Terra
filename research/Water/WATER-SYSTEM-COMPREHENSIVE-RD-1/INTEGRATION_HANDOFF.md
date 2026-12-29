# Gate H — INTEGRATION_HANDOFF (RU)

Статус: `PRODUCTION_NOT_INTEGRATED`, `REVIEW_PENDING`, `UE_NOT_RUN`, `GPU_NOT_MEASURED`.
Все варианты — предложения; выбор за владельцем. Никаких merge/push и production-правок.

## 1. Варианты (Gate H)

Оценка: объём изменений / риски / физика / ограничения / разработка / память / GPU /
совместимость TerraLab R3 + SPF/SMS/ARS/SAR/WMS/WGS / постепенность / лицензии.

### A. Исправить текущий SPH (WCSPH, B=2000)
- Объём: RC-02 (consistent law), RC-01 (boundary particles + tensile-free), RC-04 (локальный
  CFL), RC-06 (границы), RC-05 (merge/split), RC-08 (константы), RC-10 (валидация).
- Физика: даже после правок остаётся weakly-compressible с c0=3.74 м/с → RC-03 (глубина),
  свободная поверхность требует boundary particles; CPU-only; hard cap 4096.
- Разработка: средняя (много локальных правок + пере-базис 79+ тестов).
- Риски: высокий — каждая правка меняет числа тестов; производительность CPU не тянет игру.
- Вердикт: **не основной**; допустим как диагностический/эталонный слой и для маленьких
  локальных луж после RC-01/02/04.

### B. Замена отдельных компонентов
- Заменить: `FNeighborGrid` → counting-sort CSR (CompactNSearch/cuNSearch, MIT);
  давление → consistent law; границы → Akinci/Bender/Koschier (SPlisHSPlasH, MIT);
  интегрирование/CFL → локальный; реконструкция → splashsurf-алгоритм (MIT);
  свойства → единый CSV/EnvNorm.
- Физика: снимает RC-01/02/04/06/09/11, но EOS-жёсткость (RC-03) и отсутствие
  incompressible-решателя остаются; merge/split (RC-05) требует multi-resolution coupling.
- Риски: средние; поэтапная проверка по одному компоненту с CPU-эталонами D0–D12.
- Вердикт: **обязательная часть любого пути** (не самостоятельный финальный ответ).

### C. Альтернативный решатель (DFSPH или PBF, SPlisHSPlasH-эталон)
- Заменить pressure solver на incompressible velocity-based (DFSPH предпочтительнее:
  density error контролируется, нет акустического CFL; PBF проще, но требует стабилизации).
- Плюсы: устраняет RC-03 (нет Tait/B=2000), лучше свободная поверхность/несжимаемость,
  естественно сочетается с boundary particles и GPU-итерациями.
- Минусы: дороже по итерациям; нужен preconditioner/параметры; пере-базис тестов;
  интегрировать в AM-контракт (ledger/энергия) всё равно нужно; merge/split (RC-05)
  и фазы (RC-08) остаются отдельными задачами.
- Лицензия: алгоритмы MIT (SPlisHSPlasH/fluid-engine-dev), реализация своя/C++/HLSL.
- Вердикт: **основной кандидат для активного представления** (в связке с B).

### D. Адаптация открытого движка (SPlisHSPlasH / DualSPHysics / splashsurf)
- SPlisHSPlasH MIT: можно брать алгоритмы/структуры (DFSPH/PBF/IISPH/PCISPH, boundary
  models, NeighborhoodSearch) с уведомлением; интеграция в UE/AM — своя.
- DualSPHysics LGPL-2.1 + CUDA: лицензионные и платформенные ограничения, CUDA-путь
  не является D3D12; только алгоритмы clean-room.
- splashsurf MIT: алгоритм реконструкции (Rust → C++/HLSL порт).
- Вердикт: **резерв/источник компонентов**; полная адаптация движка (D) избыточна для
  первой TerraLab, но полезна долгосрочно (особенно FLIP/APIC/MPM из fluid-engine-dev).

### E. Гибрид представлений AM (REST-объём + локальный SPH + coarse/heightfield)
- Активный локальный патч: DFSPH/PBF (C) с boundary/body coupling.
- REST: hydrostatic-объём (без частиц) с точной массой/энергией/фазой в ledger.
- Coarse: heightfield (descriptors, GEN-2) для дальних водоёмов; FLIP/APIC или coarse SPH
  с консервативным обменом для средних объёмов (долгосрочно).
- Обязательные контракты: ADAPTIVE_WATER_CONTRACT (одна истина, ledger, ARS/SAR/WMS).
- Вердикт: **основной долгосрочный путь**; для первой TerraLab — упрощённая версия:
  REST + локальный DFSPH/PBF-патч (без coarse SPH, с heightfield-дескрипторами GEN-2).

## 2. Рекомендация

- **Основной (первая TerraLab): E (упрощённый) + C + B**:
  1) заморозить контракт `ADAPTIVE_WATER_CONTRACT.md` и единый источник свойств (CSV row 3400);
  2) выбрать DFSPH (резерв PBF) как решатель локального активного патча; реализовать
     CPU-прототип с boundary particles (Akinci/Bender) в изолированной ветке;
  3) пере-базис D0–D12 в Python-эталоне (EOS/DFSPH) → затем C++ (без UE-компиляции на
     этапе дизайна) → UE-слот → automation/RHI/perf;
  4) REST-объём: hydrostatic-решение + ledger (масса/импульс/энтальпия/фаза), без
     SPH-«усыпления»; wake/sleep через ARS-заявки; WMS-провайдер воды — отдельный гейт;
  5) поверхность: splashsurf-алгоритм на активный регион; heightfield для дальних вод;
  6) GPU: HLSL compute (SoA/CSR, sort/prefix, density+DFSPH iterations, surface) после
     CPU-приёмки; замер RTX 3060 Laptop.
- **Резерв**: C с PBF (SPlisHSPlasH-эталон) + B (компоненты) без coarse SPH; либо
  FLIP/APIC (fluid-engine-dev) для больших объёмов, если DFSPH не уложится в бюджет.
- **Не выбирать**: A как финальный путь; D (полная адаптация движка) для первой TerraLab.

## 3. Порядок интеграции для Codex (реальные файлы/символы)

1. **Заморозить/прочитать**: `CURRENT_WATER_AUDIT.md`, `ROOT_CAUSE_MATRIX.json`,
   `SPEC.md`, `ADAPTIVE_WATER_CONTRACT.md`, `raw/results_raw.json`.
2. **Свойства воды**: `Game/Source/Game/Materials/MaterialProfile.h::MakeWaterProfile`
   (173–194) → убрать литералы, взять всё из `EnvNorm::ReferenceFor(Water)` / CSV row 3400
   (`docs/data/materials.csv`: density 1000, t_melt 273, t_boil 373, cp_solid 2217,
   cp_liquid 4217, cp_gas 2067, latent_fusion 350016, latent_vaporization 2350080);
   `WaterSphCore.h::LatentFusionJPerKg` синхронизировать с тем же источником.
3. **Ядро** (отдельная ветка + UE-слот): заменить/добавить solver по C: `WaterSphCore.h/.cpp`
   — либо новый класс `FCoreDfsph` в новом файле, без ломки `FCore` для диагностики;
   `WaterSphNeighbors.h` → CSR counting-sort (`WaterSphResearch.h`-прототип);
   `ResolveCells` → boundary particles (Akinci2012/Bender2019) и body coupling;
   `MergePair/SplitGrain/WaterSphCoarsen.cpp` → консервативный multi-resolution обмен
   (или отключить merge/split для активного SPH и хранить массу в ledger/REST).
4. **Ledger/WMS**: расширить `FLedgerEntry` полями identity/energy/impulse и добавить
   сериализацию (WMS-провайдер воды — новый гейт; preflight Gate D).
5. **ARS/SAR**: read-only snapshot/decision port (ARS), telemetry/budget proposals (SAR)
   через `World/SimLoadGovernor.*`; actuator не выдавать.
6. **Визуал**: `RuneWaterSplashPresenter.*` — presentation-only; поверхность — новый
   компонент по `SURFACE_RECONSTRUCTION.md`; не смешивать с физикой.
7. **Тесты/приёмка**: перенести D0–D12 в UE automation с теми же критериями; RHI-скриншот
   с объектом в кадре + look-at камера + LastRenderTime/transform-delta (канон AGENTS.md);
   perf-замер на RTX 3060 Laptop; никаких PASS без evidence.

## 4. Rollback

- Текущий `FCore` и production-путь не тронуты; новый solver — за флагом/новым классом.
- Если DFSPH-прототип не проходит критерии — откат ветки, сохраняется этот пакет как
  evidence; резерв — PBF/B или диагностический WCSPH.
- Лицензии: MIT-компоненты — с уведомлениями; LGPL (DualSPHysics) — только идеи/clean-room.

## 5. Передача Qwen (компактный пакет для независимой проверки)

1. SHA и baseline: `manifest.json`, `SPEC.json`.
2. Карта исходников и дефектов: `CURRENT_WATER_AUDIT.md`, `ROOT_CAUSE_MATRIX.json`,
   `SOURCE_MAP.md`, `IMPLEMENTATION_MAP.md`.
3. Математические предположения: `SOLVER_COMPARISON.md`, `SPEC.md` §2–3,
   `scripts/sph_lab.py` (формулы, единицы, конверсии).
4. Рискованные участки: RC-01..RC-15; особенно RC-01 (свободная поверхность),
   RC-02 (форма давления/энергия), RC-03 (EOS/глубина), RC-04 (CFL), RC-05 (merge/split).
5. Воспроизводимые эксперименты: `python tests/run_experiments.py` (из каталога пакета);
   ожидаемые числа — `raw/results_raw.json`; сравнить D0 (валидация зеркала) и ключевые
   ячейки D1/D3/D7/D9/D10/D12.
6. Негативные тесты: `D12_negative` + мутации C++ (список в SPEC.md).
7. Лицензии: `LICENSE_MATRIX.md`.
8. Блокеры: `OPEN_BLOCKERS.json`.
9. Участки независимой проверки: (a) пересчитать Poly6/SI-пару независимо; (b) проверить
   знак/мощность в `pressure_work_rate`; (c) проверить merge/split Uc вручную;
   (d) сверить CSV row 3400 с MakeWaterProfile; (e) проверить, что C++/HLSL не
   компилировались и production не изменён (git diff).
