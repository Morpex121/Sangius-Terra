# REPORT.md — STRUCTURAL-REFERENCE-RD-1

**Статус: RD_COMPLETE_SCOPED · Gate C FAIL по E3 сохранён · REVIEW_PENDING · UE/GPU/RHI NOT_RUN.**
База: `master` `edf378e7f6949f5e3a51b5ea863ffaf34461367d`; ветка
`terralab/structural-reference-rd-1`; worktree
`C:/Users/Hasee/Desktop/projekt/Game-Structural-Reference-RD-1`. Все изменения только в
`Game/docs/STRUCTURAL-REFERENCE-RD-1/`; production Source/Config/Content/контракты/канон
не менялись. CPU-only: Python 3.14.7, NumPy 2.5.2, SciPy 1.18.1, seed 20261224, SI.
SPEC V1 заморожен до кода (`3adc308a...`); V2 changelog (`ceb71d2e...`) меняет только
интегратор E4 на 4-порядковую симметричную композицию Yoshida (критерии не менялись;
V1 Verlet диагностика сохранена в `results/raw/E4_v1_verlet_diagnostic.json`).

## 0. Итог по гейтам

| Гейт | Статус | Evidence / факт |
|---|---|---|
| A · источники, лицензии, карта проекта | **PASS** | `SOURCE_MAP.md`, `LICENSE_MATRIX.md`: RoR `02b1e08a` GPL-3.0, Cortex `6537c94e` AGPL-3.0 — SOURCE_VERIFIED с путями/строками; BeamNG/Teardown — DOCUMENTED официальные docs, closed internals UNKNOWN; код/ассеты не копировались; интерфейсы проекта read-only |
| B · SPEC до реализации | **PASS** | `SPEC.md`/`SPEC.json` V1 commit `3adc308a` до `src/`; V2 changelog `ceb71d2e` (только метод E4, criteria unchanged) |
| C · эксперименты | **FAIL (scoped)** | E1/E2/E4/E5/E6 correctness PASS, E7 MEASURED; **E3 FAIL сохранён**: LAT — механизм после разрушения связей, FEM — предел/снап; объективность Gc(dx) не доказана |
| D · интеграционное сопоставление | **PASS** | `INTEGRATION_HANDOFF.md`: SMS↔Chaos↔SPF↔WMS/AM/ARS/SAR ownership, lifecycle, rollback, blockers; proposal only |
| E · handoff/тесты/манифест | **PASS_LOCAL_REVIEW_PENDING** | `tests/test_oracles.py` 7/7 PASS; `tests/run_mutations.py` 9/9 CAUGHT; `manifest.json` канонический LF-хеш; независимое ревью не проводилось → `REVIEW_PENDING` |

## 1. Что сравнивалось и как (без повторов ошибок SMS RD-1/RD-2)

Реализованы независимые CPU-прототипы в `src/structural_ref/`: **node-beam** (явная
динамика треугольной сети точечных масс и осевых связей), **lattice** (та же осевая
сеть в квазистатической разреженной постановке), **FEM crack-band** (Q4 plane stress,
2×2 Gauss, локальное повреждение по максимальной главной деформации,
`sigma=(1-D)C:eps`, `D=clip((k-eps0)/(epsc-eps0),0,1)`, `epsc` из точного интеграла
диссипации `Gc/h`), **peridynamics** (bond-based, горизонт `3dx`, калибровка через
независимую сумму энергии по оболочкам), **voxel connectivity** (3D грани 6-соседства),
плюс rigid-fragment/lifecycle (масса/COM/p/L, collision proxy, диск-коллизия, sleep/wake).

Оракулы независимы: Timoshenko-балка; аналитическая plane-stress матрица; перебор
неориентированных связей, пересекающих отрезок (плотность пересечений `n_c`, сдвиги и
ориентации, `e_b=Gc*t/n_c`, `s_c=sqrt(2e_b/(k L0^2))`); энерголеджер с явным
разделением `K, U_el, E_plast, E_frac, E_damp, E_num`; формула потери KE при ударе.
A_nominal **фиксирована 0.15 м²** для всех dx/h; фактическая геометрия трещины
печатается отдельно и **не** подставляется в первичный критерий. Лукавых PASS-литералов
нет: статусы вычисляются из измерений (`tools/run_experiments.py`, `make_acceptance.py`).

## 2. Результаты экспериментов

### E1 affine patch — PASS (4/4 модели; voxel N/A)
| Модель | u rel err | stress rel err | rigid-motion | узлы/связи |
|---|---|---|---|---|
| node_beam | 3.65e-16 | 3.38e-16 | 9.0e-14 | 92 / 238 |
| lattice | 3.65e-16 | 3.38e-16 | 9.0e-14 | 92 / 238 |
| fem_crack_band | 7.82e-17 | 0.0 | 1.4e-13 | 20 nodes Q4 |
| peridynamics | 1.40e-16 | 4.56e-16 | 9.1e-14 | 162 / 2271 (18 связей/ячейка) |

Пороги: u ≤1e-10, stress ≤1e-8, rigid ≤1e-12. Осевые решётки/PD имеют `nu=1/3`
(следствие центральных сил), это ограничение для произвольных материалов. State-based
PD affine fail 14.7% — prior-art из независимого аудита SMS RD-1/RD-2, не перезапускался.

### E2 консольная балка (L=0.5, H=0.05, P=1000 Н, E=30 ГПа, ν=1/3) — PASS (4/4)
Оракул Timoshenko `w_tip=0.0001344 м` (EB 0.00013333 + сдвиг 1.07e-6).
| Модель | coarsest err | finest err | finest сетка | порог |
|---|---|---|---|---|
| node_beam / lattice | 19.80% | **1.01%** | 11859 узлов / 34862 связи | ≤5%, finest<coarsest |
| fem_crack_band | 3.39% | **0.43%** | 2560 Q4 / 2737 узлов | ≤5%, монотонно |
| peridynamics | 37.90% | **5.90%** | 3050 / 49959 | ≤15%, finest<coarsest; ряд не монотонен (3.34% в середине) |

### E3 разрушение с фиксированной A_nominal=0.15 м² и проверкой Gc(dx) — **FAIL**
`Gc=300 кДж/м²`, `E=30 ГПа`, `sigma0=30 МПа`, SENT 0.6×0.3, надрез x=0.3 от y=0.15
до верха, нагрузка по x. Критерий: сквозная трещина при каждом разрешении, каждое
|G_f/Gc−1|≤0.10, spread≤0.10.

- **Lattice** (dx=.04/.025/.02): с независимым `n_c(90°)=57.66/92.25/115.31 1/м`
  (`e_b=5203/3252/2602 Дж`, `s_c=0.01582/0.02001/0.02238`, анизотропия 1.14):
  частичные `E_frac=30.75/34.52/36.56 кДж`, `G_f_nom=205.0/230.1/243.7 кДж/м²`,
  `G_f/Gc=0.683/0.767/0.812`, spread **17.1%**, mean dev **−24.6%**. Сквозная трещина
  **не достигнута**: после первых разрывов центральная осевая решётка образует
  zero-tangent механизм (`delta_next` взрывается; `solver_limit_reached=True`), что
  честно остановлено. Фактическая геометрия разорванных связей сохранена отдельно.
- **FEM crack-band** (h=.05/.03/.02; 72/200/480 Q4; 94/236/535 узлов): `epsc` точен
  (одноэлементная проверка 7.9e-15), но при `l_ch=10 м` и `sigma0=30 МПа` реализованный
  V1-закон `(1-D)Eε` даёт предел/снап при `δ≈0.00595/0.00582/0.00606 м`
  (`Dmax=0.72/0.73/0.79`, `max_law_residual≤2e-4`, ledger residual ≤4.6e-5).
  Частичные `E_diss=24.59/17.43/15.03 кДж`, `G_f_nom=163.9/116.2/100.2 кДж/м²`,
  `G_f/Gc=0.546/0.387/0.334`, spread **50.3%**. Сквозная трещина не достигнута
  (`solver_limit_reached=True`) — критерий FAIL сохранён, без подгонки площади/закона.

Итог E3: **ни один кандидат не показал объективность Gc(dx)**; это согласуется с
предыдущими SMS RD-2/RD-3/remediation FAIL, но причины конкретизированы: для осевой
решётки — механизмы после разрыва связей; для локального FEM V1 — снап/предел.

### E4 удар, достигающий разрушения, с балансом энергии — PASS
Free-free NB полоса (a=0.02, 62 узла, 139 связей, `E=30 ГПа`, `rho=2500`, `v=150 м/с`,
левая четверть — striker), сквозное разрушение есть: 8 разорванных связей, 2 фрагмента,
`E_frac=20.01 кДж`, `E0=165.63 кДж`, `closure_rel=1.98e-4` (порог 1e-3),
`E_num/E0=1.98e-4`, импульс сохранён до 1e-15. Уточнение dt: closure `1.1e-5` (dt/2),
`1.0e-6` (dt/4). Вязкий вариант (`yield=.005`, dt/4/dt/8): `E_plast=108.5/112.4 кДж`,
но `E_num` отрицательна (−5.7%/−3.2%) — это **численный** остаток return-mapping,
уменьшается с dt и отделён от физической пластики. Демпфированный вариант
(`damping=5000`): `E_damp=40.25 кДж`, `E_frac=25.80 кДж`, 12 разрывов, 2 фрагмента,
closure 3.8e-3 (dt/4: 1.5e-4). V1 Verlet на том же dt давал closure 1.67e-3 > 1e-3
из-за `omega_bond*dt=0.3`; поэтому V2 использует Yoshida-4 (критерии не менялись).

### E5 разделение фрагментов, collision rebuild, sleep/wake, static↔dynamic — PASS
- Разбиение динамически разрушенной NB-полосы: 2 фрагмента (45 и 17 частиц, массы
  38.971 и 14.722 кг), ошибки сохранения **mass 0, p 0, L 0** (COM 1.25e-16),
  число фрагментов = oracle, collision proxy AABB/radius совпали с независимым циклом.
- Диск-коллизия (m1=2, m2=1, e=0.8, v=+5/−3): p сохранён (0), потеря KE
  7.68 Дж, относительная ошибка к аналитике 8.1e-16; после resolve зазор ≥0.
- Lifecycle: `static → support_lost → dynamic → sleep` (dwell 5, 0 обновлений за шаг
  во сне), импульс ниже порога проигнорирован, wake-импульс разбудил; события
  `add,support_lost,sleep,ignored_below_wake,wake,impulse`.

### E6 локальная связность против полного обхода — PASS (perf PASS_SCOPED)
- Корректность: 3 random-графа (50 узлов, 30 удалений каждый) и 2 voxel-7³
  (120 случайных удалений) — 0 расхождений канонического разбиения с полным обходом.
- Voxel 3D типичное удаление interior: local p50 0.15–0.30 мс против full BFS
  1.9/20.0/72.2/175.3 мс для 8³/16³/24³/32³ → ускорение медианы 12.8×/67×/350×/**579×**.
- Худшие случаи честно: plane cut 8³ (64 удаления, 1 split) local p50 0.20 мс,
  **local max 2.25 мс** (BFS при расколе), full p50 2.69 мс; цепь N=256..4096:
  средний разрыв local 0.23..4.14 мс (work ≈ N), full пересчёт 0.98..23.4 мс;
  случайный разреженный граф 1500 узлов/3000 рёбер: local p50 0.071 мс vs full
  13.25 мс (187×). Асимптотики «всегда быстрее» нет: split стоит O(component).

### E7 стоимость при росте узлов/связей — MEASURED
- NB шаг: N=62/130/203/516 (связи 139/318/518/1404) → p50 0.366/0.617/0.567/0.931 мс,
  log-log наклон 0.41 (векторизованный Python; не UE-замер).
- Статический solve на 0.00625 м: lattice 805 узлов/2235 связей 8.1 мс; FEM 640 Q4/
  729 узлов 229.8 мс; PD 805/12019 45.0 мс. GPU/UE/RHI не измерялись.

## 3. Выводы и ограничения

1. **Узел-балка** дешёв в локальном обновлении и естественно даёт фрагменты/сон/пробуждение,
   но осевая решётка фиксирует ν=1/3 и теряет положительную жёсткость (механизмы) после
   разрывов связей; для произвольных материалов нужны изгибные/угловые или multi-body
   связи, либо переход на континуум.
2. **Lattice квазистатика** подтверждает ту же проблему механизмов; в dynamic-варианте
   фрагменты и энерголеджер работают, но объективность Gc не показана.
3. **FEM crack-band** точен на упругих тестах и сеточном изгибе, но замороженный V1-закон
   с `l_ch=10 м` даёт предел/снап до сквозной трещины; нужен энергетически-регуляризованный
   cohesive/phase-field с явной внутренней длиной и arc-length/monolithic solver.
4. **Peridynamics** bond-based точен на affine patch с полным окружением и приемлем на
   балке, но фиксирует ν=1/3, имеет граничные/горизонтные эффекты и высокую стоимость
   связей; prior SMS RD FAIL по объективности сохранён.
5. **Voxel connectivity** — не механическая модель: отличный ускоритель типичной
   локальной связности/фрагментации (до 579×), но худший случай O(component), память
   O(voxels), без напряжений/энергии; годится как вспомогательный топологический слой.
6. **Интеграция** (`INTEGRATION_HANDOFF.md`): SMS — единственный владелец структурного
   состояния; Chaos — контакты/жизненный цикл rigid-фрагментов; SPF — законы/допустимость;
   WMS — durable ревизии (провайдера structural пока нет); AM water — вода/лёд отдельно;
   ARS/SAR/SimLoadGovernor — read-only визуал/телеметрия/бюджет. Никаких новых глобальных
   систем не вводилось; production не менялся.
7. **Не подходит для произвольных материалов**: осевые решётки/PD (ν=1/3, анизотропия),
   локальный скалярный damage без регуляризации (сетка/снап), voxel как механическая
   модель; нужен SPF-выбор конститутивного закона + каталог + явная область применимости.

## 4. Воспроизведение / evidence

Из `Game/docs/STRUCTURAL-REFERENCE-RD-1/`:
- `python scripts/run_all.py` (или `scripts\run_all.cmd` / `python scripts/run_all`) —
  эксперименты E1–E7, tests, mutations, acceptance, manifest, verify; ~26 с CPU.
- `python tools/run_experiments.py` → `results/raw/E1..E7*.json`, `results/all_results.json`,
  `results/summary.csv`, `results/run_meta.json`, `results/run_log.txt`.
- `python tests/test_oracles.py` → 7/7 PASS (`results/raw/tests.json`).
- `python tests/run_mutations.py` → 9/9 CAUGHT (`results/raw/mutations.json`).
- `python tools/gen_manifest.py --content-sha <sha>` → `manifest.json`;
  `python tools/verify_manifest.py` → PASS (canonical LF bytes; ≥ текущих артефактов).
- Deliverables: `SOURCE_MAP.md`, `LICENSE_MATRIX.md`, `SPEC.md`, `SPEC.json`,
  `INTEGRATION_HANDOFF.md`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`,
  `manifest.json`, `src/structural_ref/*`, `tools/*`, `tests/*`, `results/*`.

**Ограничения:** всё — offline CPU self-review; UE/UBT/Editor/Monolith/GPU/RHI NOT_RUN;
production integration NOT DONE; WMS/SPF/AM water не линковались; независимое read-only
ревью финального SHA не проводилось (`REVIEW_PENDING`); статусы FAIL/BLOCKED/PARTIAL
сохранены и не переименованы. Ни один offline-результат не является production acceptance.
