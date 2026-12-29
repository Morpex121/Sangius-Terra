# SPH-HYDRODYNAMIC-CORRECTION-RD-2 — итоговый отчёт (RU)

Классификация: **OFFLINE CPU-ONLY R&D**; production/Config/Content/Codex/соседние
worktree не менялись; production SPH stepping остаётся **OFF**; merge/push нет.
Отдельный чистый worktree:
`C:/Users/Hasee/Desktop/projekt/Game-SPH-HYDRODYNAMIC-CORRECTION-RD-2`,
ветка `terralab/sph-hydrodynamic-correction-rd-2`, база RD-1 final
`1d30178d4d621edb0cf54ff137e4eed317d905ba`. Старые evidence RD-1 не изменялись.
Независимое ревью финального SHA: **REVIEW_PENDING**. UE/GPU/RHI/Monolith: **NOT_RUN**.

## 1. Воспроизведение RD-1 baseline (A)

Изолированная копия RD-1 tools в `evidence/rd1-repro/` (read-only источник; вне
старого worktree):
- RD-1 self-tests **18/18**, mutations **9/9** (exit 0).
- RD-1 B2 FAIL: vmax **11.4513288987 cm/s**, ошибка донного давления **87.5513%**.
- RD-1 B4 FAIL: front **0.0290869254 m** vs oracle **0.1188545329 m**, ошибка **75.5273%**.
- B3 finest SWE L1 **0.237149%**. Числа совпали с RD-1 evidence точно.

## 2. Диагностика кандидата (Gate C; `DIAGNOSTIC-MATRIX.csv`)

Кандидат (offline `aw2.sph2`, **PROPOSED_ADAPTER**, не production FCore):
cubic B-spline h=dx (support 2h), B=45000 Pa (критерий `c_s>=10√(g·0.32m)`),
no-tension P≥0, стандартная симметричная вариационная сила, Monaghan α=0.05,
symplectic Euler, локальный CFL 0.4h/c (h=dx), ghost-граница с гидростатической
экстраполяцией давления, полные периодические образы, KD-tree unique pair list,
гидростатическая начальная укладка.

- Kernel: cubic integral 1.000000, gradient FD rel 1.16e-10; discrete lattice bias
  Poly6 **+0.9775%** vs cubic **-0.00275%**; zeroth moment 0.9999725.
- First-moment gradient matrix error **3.47%** > критерия 1e-2 → строка **PARTIAL**
  (нужна MLS/Shepard коррекция; зафиксировано, не скрыто).
- Симметрия пары при разных массах: net force **0** (standard и R0); mixed-h
  **отвергнут** `MIXED_RESOLUTION_UNSUPPORTED` (SPF C2 policy).
- Free surface: baseline 26 отрицательных P (min -1979 Pa); unclamped cubic 27
  (min -43.6 kPa); candidate no-tension **0** (Pmin=0).
- EOS B sweep: B=2000 плотность внизу +12.3%, nonlinear p/linear +6.8%; B=45000
  +0.73%, +0.37%; B=200000 +0.17%, +0.08%; vmax за 0.1 s 1.78/0.65/0.27 cm/s.
- Viscosity α sweep (двухчастичный сдвиг): KE ratio 1.0003/0.737/0.476/0.406 для
  α=0/0.01/0.05/0.1; energy ledger residual ~1.5e-8 Дж.
- Integrator/CFL: Euler/Verlet finite, **CFL acoustic max ratio 1.000**,
  convective ~5e-4, accel ~0.25; audit PASS.
- Initial relaxation: uniform zero-pressure column после 0.05s vmax 5.29 cm/s;
  hydrostatic spacing 0.216 cm/s (инициализация обязательна; не подгонка фронта).
- Neighbor completeness: KD-tree vs brute **pair lists равны** (ff/fg),
  density maxdiff **0**; wall impulse ledger closure **1.4e-16 N·s**.

## 3. Эксперименты (Gate D; `evidence/exp2.json`, `CONVERGENCE.csv`)

### H — hydrostatic column (N=8/12/16, dx=2cm, t=1.5s, time-avg 0.2s)
| N | interior rel L1 | slope err | vmax end | max per-layer | boundary rel L1 | status |
|---|---:|---:|---:|---:|---:|---|
| 8 (holdout) | 8.09% | 1.76% | 0.058 cm/s | 19.0% | 8.16% | **FAIL** (>5%) |
| 12 (primary) | **4.81%** | **1.93%** | 0.237 cm/s | 19.7% | 5.84% | **PASS_SCOPED** |
| 16 (holdout) | **3.44%** | **1.88%** | 0.431 cm/s | 19.8% | 4.66% | **PASS_SCOPED** |

Mass drift 0, wall safety 0, density vs hydrostatic Tait profile max rel err ~3e-4.
N=8 holdout имеет всего 4 interior-слоя и не проходит 5% → Gate H **PARTIAL**;
per-layer max ~20% у мелководных слоёв остаётся видимым (EOS stiffness усиливает
~0.05% шум плотности). Старый uniform 3×3×3 fixture: candidate vmax **57.9 cm/s**,
102004 wall-safety (хуже baseline 11.45) — нулевое давление при старте даёт
free-fall/impact; нужна гидростатическая релаксация. Baseline FAIL сохранён.

### D — dam break dry bed (H0=0.12m, W=0.20m, tank=1.2m, t=0.15s)
| dx | N | L1 рел. | L2 | max err | material front err | dry-edge front err | mass drift | wall safety | status |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 4 cm | 15 | 81.1% | 92.0% | 0.136 m | 9.62% | 72.3% | 0 | 0 | PARTIAL |
| 2 cm | 60 | 22.3% | 21.2% | 0.024 m | 7.38% | 53.9% | 0 | 0 | PARTIAL |
| 1 cm | 240 | 16.6% | 16.5% | 0.021 m | **5.64%** | 47.8% | 0 | 82 | PARTIAL |

- L1 монотонно убывает (81.1→22.3→16.6%); material-front error монотонно падает
  9.6→7.4→5.6% (все ≤10%); CFL max ratio ≤1, mass closure 0, no leak.
- **Frozen L1≤10% НЕ достигнут на finest dx=1cm (16.6%)**; holdout geometry
  (H0=0.16,W=0.16,tank=1.5,t=.14,dx=2cm): L1 23.7% (>15% FAIL критерий), front
  material err 5.65% (PASS), mass 0. dx=0.5cm не запускался (≈85–90 c/run).
- dt sweep dx=2cm dt=1/240,1/480,1/960: L1 0.2227 все три (saturation ≤0.5%),
  local CFL делает решение dt-независимым на этом окне; substeps 10/5/3.
- Gate D **PARTIAL** (не PASS: L1 критерий и holdout L1 не выполнены).
  Отдельно dry-edge `2c0t` — характеристика нулевой массы; для конечной SPH-массы
  корректный оракул — материальная траектория частицы на `x0=-dx/2` (SPEC-CHANGES #6).

### W — wave and reflection
Closed tank 0.6m, t=0.6s dx=2cm: mass drift 0, но L1 vs SWE **1.006**, wall depth
SPH 0.0067m vs SWE 0.0597m, отражение НЕ зафиксировано (порог 0.01m), 6004
wall-safety clamp событий. **PARTIAL/FAIL**; ghost-граница не держит удар волны о
стенку; нужен нормальный boundary-particle/contact слой. Записано в OPEN-BLOCKERS
`WALL-IMPACT-BOUNDARY`.

### O / C / L
- Obstacle: mass drift 0, inside obstacle 0, penetration max 0.74 µm, right mass
  past 44cm: 0 vs 0.048 kg без препятствия (delay 100%) → **PASS_SCOPED**.
- Thin wall (swept): 0 туннелей на 0.5..10 m/s, reflected, mass/particle count
  сохранены; naive clamp 3 туннеля → **PASS_SCOPED**.
- Contact: C1 particle+wall impulse closure 0; C2 moving plate momentum closure 0,
  work 0.048 = ΔKE 0.0288 + diss 0.0192 (residual 0); C4 torque/angular closure 0;
  C3 static Archimedes rel err 0 → **PASS_SCOPED** (scoped contact/static).
  Полная SPH-плавучесть плавающего тела **NOT_RUN** (OPEN-BLOCKERS).
- Long run (t=1.0s dx=2cm): mass drift 0, count 60, no leak, finite, НО
  18744 wall-safety clamp событий → **PARTIAL** (масса/утечки PASS, boundary
  limitation flagged).

## 4. FP64/FP32, адаптация, бенчмарки, мутации (E/F)

- FP32 vs FP64: hydrostatic pressure max rel diff **9.53e-5** ≤0.5%; dam-break
  dx=4 L1 diff **3.96e-8**, front diff **1.4e-6** → **PASS_SCOPED**. Модель/дискретизация/
  арифметика разделены: ошибка арифметики мала; основная ошибка — дискретизация L1.
- Adapt (moving SPH wave t=0.10s → SWE → SPH): mass/H/Px errors ~1e-16;
  x-COM err 0.00099m ≤0.01; recorded lost y/z momentum **-0.07104 kg·m/s** =
  actual loss; после reverse SPH reconstructed y/z momentum **0** (запись потери
  не является физическим восстановлением); REST moving refused, quiescent
  reload mass/H delta 0; conversion cost 0.56/0.19 ms → **PASS_SCOPED**.
- Benchmarks (`BENCHMARKS.csv`): candidate Python prototype МЕДЛЕННЕЕ RD-1 baseline:
  p50 N=64/216/512: **15.29/42.46/116.16 ms** vs baseline **1.92/18.91/98.40 ms**
  (KD-tree unique/overhead в Python); p95 18.0/47.8/127.9 vs 2.48/28.98/138.4 ms;
  RAM peak 0.21/0.81/2.08 MB vs 0.38/4.18/23.39 MB; p95/RAM/bytes/neighbors в CSV.
  Это честный замер CPU prototype, не C++ FCore и не GPU/FPS прогноз.
- Tests/mutations: **18/18 self-tests, 9/9 real mutations detected**, 3 повтора
  (`evidence/tests2.json`, `evidence/g-mutations.json`): неверный знак давления,
  пропуск пары, h/dx, BC, потеря массы, нарушенный CFL, скрытый clamp, потеря
  импульса на переходе + no-op sanity.

## 5. Что доказано / что нет / решения владельца

Доказано офлайн (в scope): baseline воспроизведён; исправлены и проверены
-no-tension, cubic kernel bias, EOS stiffness criterion, Monaghan viscosity dimension,
-local CFL audit, ghost hydrostatic column (N=12/16), material-front dam-break
(5.6% на dx=1cm), contact impulse/work/torque, FP32 parity, adaptation invariants,
neighbor completeness, mutations.
Не доказано/открыто: dam-break L1≤10% и holdout L1≤15% (нужен dx=0.5cm или
free-surface/MLS correction); wave reflection/wall impact (нужен boundary-particle
wall model); N=8 hydrostatic holdout; first-moment gradient 3.47%; old unrelaxed
bath (нужна hydrostatic init в wake path); full floating buoyancy; UE/UBT/RHI/GPU;
WGS water shape BLOCKED; WMS native NOT_RUN; SMS ice BLOCKED; PROPERTY_SOURCE_SPLIT
открыт; production model change требует решения владельца (B=45000, cubic kernel,
standard force, Monaghan, local CFL, ghost boundary, hydrostatic init) и UE-слота.
Production FCore/stepping не менялись.

Последовательность интеграции/rollback: (1) изолированный бассейн с hydrostatic
init/ghost boundary (H PASS) default OFF; (2) boundary-particle wall + contact
(W/L/O/C критерии); (3) dam-break convergence dx0.5/MLS + UE rebaseline; (4) phase
ledger/CSV authority; (5) WGS/WMS после контрактов. Rollback — default OFF flags,
атомарный revert; никогда не откатывать WMS durable state поверх новой ревизии.
Все детали в `CODEX-HANDOFF.md`, `OPEN-BLOCKERS.json`, `SPEC.md`, `SPEC-CHANGES.md`,
`DIAGNOSTIC-MATRIX.csv`, `CONVERGENCE.csv`, `BENCHMARKS.csv`, `REPRODUCE.md`,
`manifest.json`.
