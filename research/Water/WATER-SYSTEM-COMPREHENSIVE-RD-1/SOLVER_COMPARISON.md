# Gate C — SOLVER_COMPARISON (RU)

Статусы: `SOURCE_VERIFIED` (открытые исходники), `CPU_EXPERIMENT_VERIFIED` (только
current/consistent в D1/D3 и частично D2), `LAB_PROTOTYPE_UNVERIFIED` (pcisph),
`LAB_UNSTABLE` (pbf-прототип), `GPU_NOT_MEASURED`, `UE_NOT_RUN`.
Критерии заморожены в `SPEC.md` до экспериментов. Победитель не предрешён.

## 1. Сравнение класса решателей

| Критерий | WCSPH текущий (B=2000) | WCSPH consistent law | PCISPH | IISPH | DFSPH | PBF | FLIP/APIC | MLS-MPM |
|---|---|---|---|---|---|---|---|---|
| Физическая корректность | давление явное, ошибка мощности 2.0008 Вт (D3) | энергобаланс 0.0000 Вт (D3) | давление итеративно подгоняется под ρ | неявное давление по плотности | div-free + constant-density, без EOS | позиционная проекция плотности | сетка+частицы, low diss | MLS-перенос на сетку |
| Масса/импульс | сохраняются точно (D3 drift 1.9e-15) | точно | при симметричных силах | да | да (в SPlisHSPlasH) | да (XSPH опционально) | масса на частице/сетке, APIC сохраняет angular momentum | да |
| Энергия | +23.8% за 60 шагов dt=1мс; растёт при сходимости в D1 (RC-01) | +4.77% (1мс), −0.38% (0.25мс) | не проверено (лаборатория) | не проверено | не проверено | прототип развалился — не вывод об алгоритме | численная диссипация на сетке | диссипация, зависит от grid |
| Ошибка плотности | Tait: 5.9%@0.1м, 28.9%@1м, 74.9%@10м | та же EOS-ошибка | контролируется итерациями | контролируется | ≥ div-free/constant-density (итерации) | контролируется итерациями | проекция на сетке | на сетке |
| Устойчивость давления | tensile instability на свободной поверхности (RC-01) | не лечит RC-01 (D1: vmax 113) | итерации требуют осторожной δ | решатель SPD системы | требует хорошего preconditioner | требует стабилизации (XSPH/η) | условие CFL сетки | CFL + grid transfer |
| Timestep | CFL 6–15 подшагов при dt=1/60 (D1), физический c0 → 1542 | те же CFL | дороже на итерации | дороже | дороже, но без акустического CFL | по позициям, обычно 1 шаг с итерациями | CFL сетки (вязкость/адвекция) | CFL сетки |
| Свободная поверхность | сильный дефицит поддержки | тот же | тот же kernel-дефицит | лучше при boundary | boundary model (Bender) | density constraint + surface | естественно (сетка) | естественно |
| Границы | AABB clamp only | то же | зависит от boundary model | boundary model | Bender2019 density boundary | collision constraints | grid boundary | grid boundary |
| Стоимость/память | O(N·k) CPU; 512 зёрен 31.6 мс/тик 5 подшагов (UE history) | как current | × итерации на кадр | × итерации | × 2·итерации, дороже | × итерации + neighbor list | сетка 256³ VRAM — дорого на 6 GB | сетка+частицы |
| Параллелизация HLSL/D3D12 | прямая (density/force/density) | прямая | итерации в shader (нужны barriers/pass-циклы) | средняя (матрица/итерации) | средняя | средняя | средняя (P2G/G2P grid transfers) | средняя |
| Адаптивность | merge/split ломают поддержку (RC-05) | то же | то же | то же | то же | то же | сетка фиксирована, частицы адаптивны | grid-адаптация |
| Фазовые переходы | нет (RC-08) | нет | нет | нет | нет | нет | можно на частицах | естественно (multi-material) |
| Произвольные магические поля | только константная g (RC-14) | то же | то же | то же | то же | то же | внешние поля в сетку/частицы | внешние поля в сетку |

## 2. Что доказано CPU-экспериментами

- D0: зеркало валидно (Poly6 integral 1.0; градиент vs FD 2.0e-11; пара vs SI 1.5e-16;
  сумма импульсов пары 0; решётка 3³: центр 1009.775 кг/м³, поверхность 520.2).
- D3 (замкнутый патч 4³, сжатие 0.90, радиальное поле скоростей):
  - current: дефект мощности 2.0008 Вт; ΔE/E0 = +23.83% (dt 1 мс), −2.38% (0.25 мс),
    +4.98% (0.0625 мс); импульс drift ~2e-15;
  - consistent: дефект мощности 0.0000 Вт; ΔE/E0 = +4.77% (1 мс), −0.38% (0.25 мс).
  Вывод: даже без интегратора симметричная форма `(Pi+Pj)/(ρiρj)` нарушает баланс энергии;
  форма `Pi/ρi²+Pj/ρj²` его восстанавливает (подтверждает preflight/SPH-PRESSURE-SI-1).
- D1: ни один из 4 вариантов (current, P≥0, consistent, B=20000) не достиг установившейся
  vmax<1 см/с: 63–128 см/с; P_min до −1935 Па в current. Проблема не только в отрицательном
  давлении (P≥0 всё равно vmax 127.7): дефицит поддержки/граничный слой + Poly6-шум.
- D2 (dam-break, 3D-полоса 96 зёрен, dx=2): фронт 11.4/20.0/31.6 см на 0.1/0.2/0.3 с,
  ударяется в стенку к 0.4 с (38 см); dx=1.5 (110 зёрен): 8.5/15.3/24.2 см — сильная
  зависимость от разрешения (~25% на 0.2 с); rho_max_peak 1256 (dx=2) vs 1245.7 (dx=1.5).
  Мартин-Мойс приведён только как контекст; не gate.
- Прототипы: pcisph — фронт 11.2/20.6/33.5, rho_max 1161 (выглядит разумно, но δ-калибровка
  лабораторная, `LAB_PROTOTYPE_UNVERIFIED`); pbf — взорвался (rho_max 3750, KE 0),
  `LAB_UNSTABLE`, не использовать как аргумент об алгоритме PBF.

## 3. Открытые реализации (что брать)

- **SPlisHSPlasH** (MIT, SHA `043c373094728d599f4b3999a043fe6520bae662`): эталонные
  реализации TimeStepDFSPH (`SPlisHSPlasH/Pressure/DFSPH/TimeStepDFSPH.cpp:117 step`),
  TimeStepPBF (`.../PBF/TimeStepPBF.cpp:92 step`, `:198 pressureSolve`),
  TimeStepPCISPH (`.../PCISPH/TimeStepPCISPH.cpp:81 step`, `:142 pressureSolve`),
  TimeStepIISPH (`.../IISPH/TimeStepIISPH.cpp:92 step`, `:312 pressureSolve`),
  TimeStepWCSPH (`.../WCSPH/TimeStepWCSPH.cpp:68 step`, `:150 computePressureAccels`),
  TimeStepPF (`.../PF/TimeStepPF.cpp:124 step`), граничные модели
  `BoundaryModel_Akinci2012/Bender2019/Koschier2017`; neighbor search через
  `NeighborhoodSearch.h:10–12` (CompactNSearch). Прямая адаптация алгоритмов
  (не копирование кода без проверки; MIT разрешает с уведомлением).
- **DualSPHysics** (LGPL-2.1, SHA `92c27e03c0fdcd082c306915934cf25194886f67`): GPU/CUDA
  SPH (`src/source/JCellDivGpu_ker.cu`, `JSphGpu_ker.cu`, boundary/Delta-SPH). CUDA —
  источник алгоритмов (cell-division, neighbor lists, delta-SPH, boundary particles),
  не зависимость; LGPL требует отдельного лицензионного анализа при заимствовании кода.
- **fluid-engine-dev** (MIT, SHA `94c300ff5ad8a2f588e5e27e8e9746a424b29863`):
  `include/jet/pci_sph_solver3.h`, `flip_solver3.h`, `apic_solver3.h`, SPH kernels,
  PIC/FLIP/APIC; хороший источник для CPU-эталонов и FLIP/APIC.
- **CubbyFlow** (MIT, SHA `aac2e6ac21e6affaa46856eb434c95e6bca4a04a`): C++/CUDA варианты
  PCISPH (`Sources/Core/CUDA/CUDAPCISPHSolver2.cu`), SPH system data.
- **CompactNSearch** (MIT, SHA `4d07da2ed7c3f7fe084c9b7f22273d045d7ead51`):
  `include/CompactNSearch.h` (spatial hash + counting sort, `NeighborhoodSearch(Real r, ...)`);
  кандидат на замену `FNeighborGrid`.
- **cuNSearch** (MIT, SHA `9575b429e4f51ff2b706f09ef062681247799089`): GPU-версия того же
  API; алгоритм для HLSL/D3D12 (counting sort по ячейкам, CSR neighbor list).
- **splashsurf** (MIT, SHA `47b64cc841ed4793b64c22e00051c07b53d78c63`):
  `splashsurf_lib/src/sph_interpolation.rs`, `density_map.rs`, `reconstruction.rs`,
  `marching_cubes.rs` (`triangulate_density_map:100`), `dense_subdomains.rs`
  (`SPARSE_LIMIT_DIVISOR=20`:69, `SPARSE_LIMIT_MIN_PARTICLES=100`:72); surface reconstruction
  с anisotropic kernel density; Rust — источник алгоритма/эталон.
- **Mantaflow, NVIDIA PhysX/Flex, Niagara Fluids, OpenVDB/NanoVDB**: внешние/закрытые;
  в этой сессии исходники не проверялись → `UNKNOWN`, не угадывать. Niagara Fluids —
  presentation/плагин движка; Flex внутренности закрыты.

## 4. Вывод Gate C

1. Текущий WCSPH-решатель **непригоден как production-вода** без смены EOS/границ/CFL и
   формы давления: доказаны RC-01..RC-04 (CPU+source), подтверждены историей UE.
2. Consistent-форма давления — минимальная необходимая правка (энергобаланс), но она
   **не лечит** свободную поверхность/границы/жёсткость EOS.
3. Для интерактивной воды с произвольными силами/фазами/адаптивностью перспективен
   **incompressible velocity-based SPH (DFSPH или PBF) с boundary particles** (SPlisHSPlasH
   как эталон), плюс гибрид представлений: REST-объём (hydrostatic) / локальный SPH-патч /
   coarse-представление (heightfield/FLIP или coarse SPH с согласованным обменом).
4. FLIP/APIC и MLS-MPM — резерв/долгосрочная игра для больших объёмов и фазовых
   переходов; для первой TerraLab дороже по интеграции с Chaos/AM и GPU-слотами.
5. Окончательный выбор — Gate H (`INTEGRATION_HANDOFF.md`), после решения владельца.
