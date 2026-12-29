# REPORT.md — STRUCTURAL-MATTER-RD-1 (итоговый отчёт)

**Статус: RD_COMPLETE_SCOPED. UE/GPU/RHI: NOT_RUN. Production integration: NOT DONE.**
База: `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d`; ветка
`terralab/structural-matter-rd-1`; worktree `C:/Users/Hasee/Desktop/projekt/Game-Structural-Matter-RD-1`.
Все изменения — только `Game/docs/STRUCTURAL-MATTER-RD-1/`; production-код, конфиги, ассеты не
менялись. CPU-прототипы на Python/NumPy/SciPy (Windows 10, i5-10200H 4c/8t, 31.8 GiB RAM,
Python 3.14.7, NumPy 2.5.2, SciPy 1.18.1, Matplotlib 3.11.2, psutil 7.2.2). Seed 20261219.

Это **self-review**, не независимая приёмка; после финального SHA требуется независимое
read-only ревью, иначе `REVIEW_PENDING`. Ни один результат не является заявлением о готовности
полноценной разрушаемости, боёвки или production-интеграции.

## 1. Что реально реализовано (код в `src/structural_rd/`)

| Модуль | Реализация |
|---|---|
| `fem.py` | 3D линейные тетраэдры (Kuhn 6-тет разбиение), разреженная статика, traction loads; J2 пластичность с изотропным упрочнением и радиальным возвратом (+численный tangent); 2D ферменная рама с диагностикой механизма (rank/cond); термоупругость; Timoshenko beam FE; 1D неявная теплопроводность (в `experiments.py`) |
| `peridynamics.py` | 2D bond-based PMB на треугольной решётке, калибровка micromodulus из моментных сумм (ν_eff=1/3 измерено), необратимое разрушение связей, пластичные связи, анизотропная жёсткость, полости/надрезы, энерголеджер (K, U, E_plast, E_frac, E_damp, W_ext), velocity-Verlet с энергосогласованным обновлением состояния |
| `contact.py` | 2D rigid-disk контакт: restitution, кулоново трение, swept TOI, падение/отскок/повторный контакт, событийное подшаг-разбиение без проникновения, леджер импульса/углового импульса/энергии, высокоскоростной swept vs naive |
| `adaptive.py` | 1D цепь элементов + 2D микро-состояние: coarse↔fine, active↔rest, остаточные моменты и история (damage/plastic/broken/IDs), error bounds, auto-refine при превышении остаточной прочности, статика хрупкой цепи |
| `catalog.py` | read-only чтение `Game/docs/data/materials.csv` с явным SI-маппингом (DATA-COUNT-FREE: число строк/категорий не захардкожено в коде/тестах) |
| `experiments.py` | C1–C6, D, G воспроизводимые сценарии с oracle/допусками |
| `tools/run_all.py` | полный прогон, JSON/CSV/графики/лог |
| `tests/test_oracles.py` | проверка каталога + 5 mutation tests (M1–M5) |

Реализованная спецификация: `SPEC.md` V1 → V2 → V3 (история изменений и причины в
SPEC-CHANGELOG; V1/V2-результаты сохранены и обсуждены ниже).

## 2. Сводка статусов (из `results/summary.csv`)

| Гейт | Тест | Статус | Ключевой факт |
|---|---|---|---|
| C1 | C1a_uniaxial | PASS | растяжение/сжатие: rel u 3.2e-15, stress 6.7e-15; масштаб E/2→2u, σ/2→u/2 точно |
| C1 | C1b_cantilever_tets_V1 | **FAIL** | линейные тетры: ошибка против EB 0.965/0.885/0.718 (4/8/16×2×2), монотонно, observed order 0.21 — bending locking; V1-допуск 0.15 не достигнут |
| C1 | C1b_cantilever_beam_V2 | PASS | Timoshenko FE 4/8/16/32 элементов: rel err против Timoshenko 0.0 (машинная точность), реакции 1e-11 |
| C1 | C1c_mesh_convergence | PASS | монотонное убывание ошибки тетров; порядок 0.21 зафиксирован |
| C2 | C2a_J2_unload | PASS | peak σ 286.695652 МПа (rel 1.8e-14), residual ε 0.001834783 (rel 4.7e-15); разгрузка до σ≈2e-7 Па |
| C2 | C2b_brittle_vs_ductile | PASS | brittle: первый разрыв при ε=0.00468, E_plast=0, 88 связей, drift rel 5.7e-6; ductile unload: 0 разрывов, residual ε=0.004853, E_plast=37 975 Дж, drift rel −2.5e-7; ductile failure: 64 связи, E_plast=571 494 Дж, E_frac=29 542 Дж, total 601 037 Дж > brittle 45 872 Дж; drift 3.7e-7 |
| C2 | C2c_fracture_energy_discretization | PASS | G_f: dx=0.04→547.1 кДж/м², dx=0.025→458.7, dx=0.02→390.2; δ=5dx@0.02→337.8; разброс 33.7%, необратимость да, drift ≤5.7e-6 |
| C3 | C3a_three_supports | PASS | R=(43.381, 113.237, 43.381) кН; ΣRy=200 кН; момент 0; симметрия 1.7e-16; независимая сборка diff 0 |
| C3 | C3b_remove_middle_support | PASS | R=(100, 100) кН; устойчиво (cond 113); max|u| ×2.80 против 3 опор |
| C3 | C3c_negative_control | PASS | удаление diagB1 в C3b: stable, Δmax|u|=2.56% ≤25%; sweep всех 20 одиночных удалений целой рамы: все stable, Δ 7.6–82.5%; детерминированная ферма при удалении стойки — механизм (rank 2/3) |
| C3 | C3d_cascade | PASS | при P_total=2250 кН: diagA0 201.3 МПа → diagB0 397.7 МПа → механизм (rank 16/17, cond 1.87e16); все удаления сверх 200 МПа |
| C4 | C4a_free_expansion | PASS | u rel 2.5e-15, σ/(EαΔT) 3.9e-15 |
| C4 | C4b_constrained_bar | PASS | σ_xx=−EαΔT rel 3.7e-16, поперечные/сдвиг ≤1e-15 |
| C4 | C4c_fully_constrained | PASS | σ_ii=−EαΔT/(1−2ν) rel 1.3e-16 |
| C4 | C4d_linear_gradient_fixed | PASS (V3) | объёмно-среднее σ_xx=−80.5 МПа, oracle −Eα·mean dT rel 3.7e-16; локальный разброс 16.1% (mesh-dependent); V1-оракул был неверен (см. §4) |
| C4 | C4e_thermal_shock | PASS | L2 против erfc 1.95e-4, T_back 293.150; σ_surface=−240.30 МПа; Fo=0.0165 |
| C4 | C4_phase_and_water | BLOCKED | нет модели фазовых переходов/воды в трещинах — не заявляется |
| C5 | C5a_headon_restitution | PASS | p rel 0; vrel ratio −0.8; ΔKE=−7.68 Дж rel 0; e=1 ΔKE 3.6e-15; e=0 vrel 4.4e-16; t_TOI=0.225 с |
| C5 | C5b_angular_friction | PASS | vx→1.333, ω→−13.333, контактная скорость 0; L balance −9.6e-16; energy 0; dissp 0.667 Дж |
| C5 | C5c_fall_bounce_recontact | PASS | 9 контактов; высоты 0.36/0.1296/0.0467… (e²h точно); проникновение 0; energy closure 2.5e-15 |
| C5 | C5d_highspeed_TOI | PASS | v=1000 м/с, dt=1/60: swept ловит t=0.00099 с и отражает; naive x=16.67 м туннелирует сквозь стену 2 см (отрицательный контроль) |
| C5 | C5e_impulse_energy_identity | PASS | max rel err 8.7e-15 (50 случайных), zero-speed 0 |
| C6 | C6a_anisotropic_wood | PASS | E_par=111.0 ГПа, E_perp=36.26 ГПа, ratio 3.06 (iso ratio 1.0); каталожные Acacia/Oak приведены как ориентир |
| C6 | C6b_rock_cavity | **BLOCKED** | первые разрывы у нагруженных границ x≈0.012/0.488 (dist до контура полости 0.175–0.220 м), не у полости; PMB поверхностный слой/краевые условия доминируют; 231 разрыв, drift 4.7e-6; без подгонки |
| D | D1_coarsen_refine_invariants | PASS | dof 64→18 (0.281); масса/COM/p/L/энтальпия/damage/plastic/IDs/topology инвариантны (≤1e-12, энтальпия ≤1e-10); ошибки микро-состояния 0.0319 м /1.325 м/с /52.7 К равны заявленным bounds и >0 (не точное восстановление) |
| D | D2_no_strength_restore | PASS | strength 40000→40000 до/после; damage/plastic сохранены; при дальнейшем damage 0.6→0.8 strength падает; coarsen через трещину отказ; трещина E0007 сохраняется |
| D | D3_load_coarsen_refine_fracture | PASS | fine: F=650 Н, E0037, pos=1.875 м, dof 64; adaptive: то же, 1 auto-refine, dof 22 (0.344); p50 1.63→1.11 мс (×1.46); auto-refine p50 1.117 мс |
| D | D4_repeated_transitions | PASS | 50 циклов: max Δm=0, ΔCOM=2.2e-18, Δp_rel=3.5e-16, ΔL_rel=1.6e-16, ΔH=0, damage monotone; active/rest состояние сохранено; 0.647 мс/цикл |
| G | G_fem_scaling | PASS | n=2..6: dof 81→1029, p50 6.8→165.6 мс, peak 0.4→10.9 МБ |
| G | G_pd_scaling | PASS | N=105→725, bonds 1379→10803, per-step p50 0.311→1.98 мс, local state update 68→406 мкс |
| G | G_contact_scaling | PASS | 10→320 событий, ~39.4 мкс/событие (линейно) |
| G | G_adaptive_scaling | PASS | N=64→512, dof ratio 0.344, speedup p50 1.42→1.72 |
| G | G_gpu_ue_rhi | NOT_RUN | GPU/UE/RHI не запускались |

Mutation tests (`tests/test_oracles.py`, `results/mutations.json`): M1 неверная плотность/единицы —
CAUGHT; M2 потеря массы 1% — CAUGHT; M3 пропущенная реакция опоры — CAUGHT; M4 e=1.2 создаёт
энергию — CAUGHT; M5 сброс damage при refine — CAUGHT; catalog_slice PASS.

## 3. Стоимость и точность (CPU, не benchmark движка)

- **FEM**: квазистатика; 1296 тетов/1029 dof — 166 мс p50 при сборке+решении (чистый Python
  цикл сборки; ~11 МБ traced). J2-бар 12 тетов, 8 шагов + разгрузка — 1.2–1.5 с.
- **PD**: явный шаг; 725 частиц/10803 связей — 1.98 мс/шаг (один CPU, numpy векторизация,
  глобальный перебор пар без пространственного хэша). Бриттльный тест 165 частиц, 5021 шагов —
  2.6 с; ductile-разгрузка 6657 шагов — 4.5 с; ductile-до-разрушения 8034 шага — 6.9 с.
  Это **не** масштаб для UE/Chaos и не GPU-замер.
- **CONTACT**: ~39 мкс/событие; высокая скорость требует swept/TOI (naive туннелирует).
- **ADAPT**: coarse 18/64 dof, статический solve ×1.46 быстрее при 7 повторениях; при 512
  элементах ×1.72; выигрыш ограничен накладными расходами Python deepcopy; потолок числа
  объектов не вводился.

## 4. Что опровергнуто/подтверждено в ограниченном scope; ошибки спецификации

- **Подтверждено:** линейный тетраэдральный FEM воспроизводит аналитику одноосного
  растяжения/сжатия, термоупругости и J2-разгрузки до машинной точности; ферменная рама
  даёт баланс реакций/моментов и корректно детектирует механизм; PMB с энергосогласованным
  обновлением состояния закрывает энерголеджер до ≤5.7e-6 относительно W_ext вплоть до
  разрушения; adaptive-цепь сохраняет инварианты и историю при 50 циклах.
- **Опровергнуто/ограничено:** линейные тетры в изгибе имеют locking (V1 FAIL, ошибка 72%
  даже на 16×2×2, порядок сходимости 0.21); PMB bond-based фиксирует ν (2D plane stress 1/3)
  и даёт зависимость G_f от dx/δ (33.7% разброса) + поверхностный слой, из-за чего C6b
  BLOCKED; наивный шаг контакта туннелирует на 1000 м/с; жёсткая релаксация с шаговым
  демпфированием даёт неконсервативный энерголеджер (исправлено переходом на плавную
  реверсацию границы).
- **Ошибки спецификации (сохранены в SPEC-CHANGELOG):** V1 оракул C4d `σxx(x)=−EαT(x)`
  несовместим с равновесием (среднее −80.5 МПа совпало, точечное расхождение 49.3%);
  V1 геометрия PD 2.0×0.5 м не помещалась в бюджет CPU (NOT_RUN, V2 0.4×0.2); V1 «против C3b»
  для negative control заменён на явную неключевую связь diagB1 + sweep; знак прогиба в
  формуле V1 C1b исправлен (вывод FAIL не изменился).
- **Найденные при реализации численные ловушки (полезны для Codex):** (1) в радиальном
  возврате J2 историю нельзя обновлять внутри Newton-итераций — только от последнего
  сошедшегося шага (иначе 5% ложной пластики); (2) в PD силу/энергию нужно считать с
  правильным знаком (растяжение притягивает) и переводить потенциальную энергию в E_frac/
  E_plast в начале шага при текущих позициях, иначе O(dt) дрейф; (3) начальный скоростной
  скачок границы и ускорение массивной границы входят в W_ext; (4) в контакте micro-bounce
  при e>0 и гравитации требует порога inelastic collapse/resting state; (5) гравитация даёт
  угловой импульс относительно начала координат и должна входить в L-леджер.

## 5. Открытые вопросы и решения владельца

1. Утвердить выбор направления: (a) FEM-F как квазистатический/термо-прототип +
   отдельный contact/PD для разрушения, или (b) развитие PD/state-based PD для разрушения
   с ghost/periodic boundary и коррекцией горизонта. Победитель по одному тесту не объявлен.
2. Принять или отклонить кандидат контрактов `STRUCTURAL-MATTER-CONTRACT-CANDIDATE.md`
   (WGS/SPF/AM/WMS/ARS/SAR/SPH); канонические контракты не менялись.
3. Для C6b: разрешить отдельный гейт на ghost-particle/periodic boundary или нелокальную
   коррекцию PMB, либо принять BLOCKED как точный пробел; для C4 phase/water — решить,
   нужна ли модель фазовых переходов/воды в трещинах в structural-слое.
4. Для будущего UE-эксперимента с потерей опоры: выделить слот/lease (UE/UBT/Editor/
   Monolith/GPU не запускались); без разрешения следующий шаг — только offline.
5. Независимое read-only ревью финального SHA (после коммита); сейчас `REVIEW_PENDING`.

## 6. Следующий конкретный эксперимент

Offline (без UE): адаптивный coarse↔fine на 2D решётке (не 1D), с сравнением
энергии/импульса/углового момента и деградации при агрегации; затем — один реальный
UE-эксперимент с потерей опоры по `CODEX-HANDOFF.md` (только после lease/разрешения).
Для C6b — отдельный гейт с ghost-слоем/периодикой и явным критерием локализации у полости;
для C4 — термо-механическая связка с фазовым переходом только как отдельная модель.

## 7. Evidence / воспроизведение

- Спецификация: `SPEC.md` (V1/V2/V3).
- Сравнение методов: `METHOD-COMPARISON.md`; контракт-кандидат:
  `STRUCTURAL-MATTER-CONTRACT-CANDIDATE.md`; handoff: `CODEX-HANDOFF.md`.
- Сырые результаты: `results/all_results.json`, `results/gate_C1..C6.json`,
  `results/<test_id>.json`, `results/mutations.json`, CSV: `results/*.csv`, графики:
  `results/plots/*.png`, лог: `results/run_log.txt`, `results/run_meta.json`.
- Команды (из `Game/docs/STRUCTURAL-MATTER-RD-1/`):
  - `python tools/run_all.py` → exit 0 (44.9 с; полный прогон).
  - `python tests/test_oracles.py` → exit 0 (6/6 PASS/CAUGHT).
- `manifest.json` — base/final SHA, хеши артефактов, среда, seed, команды, exit codes,
  статусы гейтов, scope/ограничения (сгенерирован `tools/gen_manifest.py`; финальный SHA
  берётся из коммита с кодом/результатами, см. handoff).

**Ограничения:** все результаты — self-review в CPU-only offline scope; независимая приёмка
отсутствует (`REVIEW_PENDING`); production-код не менялся; полноценная разрушаемость,
боёвка и интеграция в UE не заявляются; GPU/UE/RHI — NOT_RUN.
