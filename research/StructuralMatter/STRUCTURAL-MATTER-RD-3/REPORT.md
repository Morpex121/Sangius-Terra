# REPORT.md — STRUCTURAL-MATTER-RD-3

**Статус: RD3_COMPLETE_SCOPED. UE/GPU/RHI NOT_RUN. Production integration NOT DONE.**
База RD-2: `cd4ef79000e6faf0c218873d0d374866a318cf06` (content RD-2 `87a038b0...`),
ветка `terralab/structural-matter-rd-3`, worktree
`C:/Users/Hasee/Desktop/projekt/Game-Structural-Matter-RD-3`. Изменения только в
`Game/docs/STRUCTURAL-MATTER-RD-3/`. RD-1/RD-2 не менялись, остаются REVIEW_PENDING.
CPU offline Python/NumPy/SciPy; seed 20261219; SI, 2D thickness=1 m.

## 1. Главный результат

Объективность разрушения **не достигнута** и в RD-3: Gate B **FAIL**. Два рабочих
кандидата с явной физической внутренней длиной реализованы и измерены:
**PF-FEM-AT2** (phase-field FEM) и **SB-PD-AT2** (state-based PD + AT2 на графе частиц).
PF-FEM дал G_f≈300 кДж/м² на training и spread 20.7% (цель ≤10% FAIL), mean dev 8.6%,
deps dev 9.0%, но **peak load на 48–52% ниже независимого LEFM эталона** (57 vs 109.45 МПа)
и часть snap-шагов не сходится (drift до −5.6%). SB-PD замкнул ledger (drift ≤0.5%), но
при ℓ=0.04/dx≥0.025 повреждение диффузное: G_f 690–934 кДж/м², spread 29.4%, часть шагов
не сходится. Одновременная калибровка peak+G_f не выполнена. RD-2 FAIL B сохранён.
2D гибрид с трещиной через интерфейс (C) — BLOCKED (1D не подставлялся). D: адаптация
50 циклов/lineage/no-healing PASS, адаптация при росте 2D трещины BLOCKED; потеря опоры/
гравитационное обрушение с контактом — отрицательный контроль устойчив, обрушение
воспроизводится по траектории (max_drop 1.4361 м на обоих dt), но энергия контакта/финал K
зависят от dt (58%) → PARTIAL. E: portable Python reference + C++ interface/pseudocode,
SI-векторы детерминированы, CPU p50/p95; AM/SPH/PROPERTY_SOURCE_SPLIT/WMS/ARS/SAR — BLOCKED/
scoped. F: M13–M18 все CAUGHT.

## 2. Статусы

| Гейт | Статус | Ключевые факты |
|---|---|---|
| A · RD-2 reproduction/audit | **PASS** | SHA/хеши RD-2 проверены (75 артефактов); M6–M12 CAUGHT; PD R dx=.04 G_f=660.5522, FEM h=.03=496.1553, F Q=760000 — совпали точно; FAIL B RD-2 сохранён; аудит площади: A_plane — одна плоскость (Gc=2γ_s), фактическая площадь отдельно; ledger/BC/единицы зафиксированы |
| B · объективность | **FAIL** | LEFM independent nominal peak **109.45 МПа** (G/ε²=9.484e9, ε_c=.005624, E_eff/E=.6487). PF-FEM-AT2 (Gc_used=182 кДж/м², ℓ=.04): G_f **300.6/278.2/243.8** (spread 20.7% FAIL, mean dev 8.6% ok, deps 9.0% ok, peak **57.0/57.3/52.8** vs 109.45 — 48–52% FAIL, converged False, drift −3.8…+1.4%); holdout mixed G_f 270.6 (−9.8%), peak 54.7; cavity peak 63.3 (no d>0.5); no-hole peak 98.2 (no localized d>0.5); bending BLOCKED. SB-PD-AT2: G_f **690.2/933.8/865.4** (spread 29.4%), peak 153.9/137.9/128.7, converged True/False/False, drift ≤0.5%, diffuse; dx=.02/holdout not run (PARTIAL); criterion FAIL. Overall B FAIL |
| C · 2D hybrid | **BLOCKED** | 2D damage-capable FEM↔PD interface/crack crossing both directions not implemented; 1D RD-2 result not substituted |
| D · adaptation/collapse | **PASS/ PARTIAL/ BLOCKED** | D1 ADAPT-G: 50 cycles max Δmass 0, ΔCOM 2.2e-16, Δp 9.9e-16, ΔL 8.9e-16, ΔH 2.5e-16, damage monotone, no healing; microstate errors pos 0.0342 м/vel 1.227 м/с/temp 61.5 К = bounds (not exact); storage est 4416 B; 0.627 мс/цикл → **PASS**. D2 2D adaptive crack growth **BLOCKED**. D3: negative control (remove middle support) stable max_drop 2.5e-5/0 contacts/0 breaks; collapse (remove right support) max_drop **1.4361 м** both dt, first contact 0.5573 с, 4 bars broken, contacts 677/373, drift −0.87%/−0.28%, final K diff 58% → **PARTIAL**; gravity PE and reactions tracked |
| E · portable core | **PASS scoped** | `sms_core.py` + `SmsCore.hpp`; SI vectors: hybrid static energy 0.125 мДж exact, mass .3 кг, u_int 5e-6; wave T 0.9841 vs oracle 0.9979, R .016, drift 5.2e-6, Δp 2.9e-17; phase Q=760 кДж error 0, plateau; contact p=7.0, ΔKE −7.68 Дж; hashes deterministic 3/3; CPU hybrid wave p50 5.85/5.95 мс, traced 28 084 B; GPU ESTIMATE_NOT_MEASURED; AM/SPH/PROPERTY_SOURCE_SPLIT/WMS/ARS/SAR blocked/scoped |
| F · mutations | **PASS** | M13 wrong crack area, M14 hidden tuning, M15 interface energy loss/double, M16 healing, M17 momentum violation, M18 false stable control — все CAUGHT; core vectors PASS |
| G · environment | **PASS** | CPU offline; GPU/UE/RHI NOT_RUN; REVIEW_PENDING |

## 3. Gate B подробно: что значит FAIL

- **Абсолютная цель 300 кДж/м²** — синтетический параметр, не универсальная константа.
  PF-FEM с Gc_used=182 кДж/м² даёт G_f=300.57 на h=0.03 (0.19% dev) и 298.9 на deps
  1e-4 (0.6%), mixed 270.6 (−9.8%), но при измельчении h=.02/.015 G_f падает до
  278.2/243.8 (spread 20.7%) — сеточная зависимость ещё не в асимптотике (h/ℓ=.75→.375).
- **Peak load vs independent LEFM**: LEFM reference получен линейно-упругим FEM (h=.01,
  zero-width slit, duplicated nodes, affine grips) через compliance derivative
  `G=dU/dy_tip`; σ_nom_c=109.45 МПа. PF-FEM даёт ~57 МПа (~52% ниже) при ℓ=0.04 —
  прочность AT2 при данной ℓ/геометрии ниже LEFM; одновременная калибровка (Gc_used,ℓ)
  не достигнута: уменьшение ℓ поднимает прочность, но требует h<ℓ/2 и меняет G_f.
  SB-PD даёт peak 129–154 МПа (+18…+41% выше LEFM) из-за диффузного/нелокализованного
  повреждения — противоположная ошибка.
- **Устойчивость/сходимость**: PF-FEM staggered не сходится на части snap-шагов
  (converged_all=False; clip irreversibility 36–71; drift до −5.6%), SB-PD на dx=.03/.025
  тоже converged_all=False; честно отражено, не ослаблено.
- **Holdout**: mixed G_f 270.6 (−9.8% — в пределах 10%), peak 54.7; cavity/no-hole —
  без начальной трещины; при eps_max=.006/.004 локализованных d>0.5 нет (для no-hole
  однородное AT2 повреждение, E_frac_new ≠ Gc*A — номинальная площадь не применима);
  bending не реализован (BLOCKED). Фактическая площадь: `extent_below_tip` = 0.15 м
  (трещина прошла весь ligament nominal), x-range повреждённой зоны ~0.24–0.34 м
  (шире одной линии — ветвление/полоса); полная skeleton-оценка A_actual не сделана.
- **Что опровергнуто/подтверждено:** подтверждено, что явная внутренняя длина ℓ в
  PF-FEM даёт энергетически контролируемую трещину и замкнутый ledger при достаточном
  разрешении (cavity/no-hole drift ~0, mixed −5.6% — не идеал), но **не** даёт
  автоматически сетко-независимый G_f/peak при фиксированном ℓ и грубой сетке; SB-PD
  state-based механика точна (совпадение с RD-2 force 5.8e-11) и ledger хорош, но
  graph-AT2 без локализующего масштаба/калибровки даёт диффузное повреждение.

## 4. Gate D подробно

- Адаптация: 50 циклов coarsen/refine сохраняют mass/COM/p/L/H/damage/plastic/IDs (≤1e-12,
  H≤1e-10); damage monotone/no healing; microstate reconstruction ошибки равны bounds
  (pos 0.0342 м, vel 1.227 м/с, temp 61.5 К) и не ноль — точное восстановление не
  обещается; storage estimate 272 B/агрегат, 4416 B всего (struct-size, без Python overhead).
  2D crack growth adaptation BLOCKED (не имитируется).
- Динамическое обрушение: 2D ферменная рама (RD-1 bridge геометрия, массы из ρ·A·L),
  gravity g=9.81, floor y=-2, restitution e=0.2, упруго-хрупкие связи σ_u=200 МПа.
  Negative control: 3 опоры → удалить среднюю roller (остаются left pin + right roller)
  устойчиво: max_drop 2.5e-5 м, 0 контактов, 0 разрывов, drift ~0.
  Collapse: 2 опоры (left pin + right roller) → удалить правую roller (остаётся только
  left pin, механизм вращения) → падение/контакт без скриптов: max_drop 1.4361 м, 4
  разорванных связи, first contact 0.5573 с; dt=1e-4 vs 5e-5: max_drop совпадает,
  но contacts 677/373, final K 1024.6/647.1 (diff 58%), drift −0.87%/−0.28% → PARTIAL
  (нужен event-driven contact/меньший dt); гравитационная PE учтена, реакции опор
  осциллируют (mean ~6752 vs вес 6340 Н, +6.5% на fine dt).

## 5. Переносчивость и контракты

- `sms_core.py` — исполняемый SI reference с API/векторами/детерминизмом/бенчмарком;
  `SmsCore.hpp` — C++ интерфейс/псевдокод (не компилировался, offline C++ компилятор
  не проверялся); ограничения: 2D PF/SBPD ещё не в одном C++ ядре, только Python модули.
- `CONTRACT-DELTA.md` — delta к RD-1/RD-2 candidate: G_f/A_plane/A_actual, Gc_used/ell,
  LEFM reference, converged/drift, adaptation residual bounds, collapse/support/contact,
  WMS TT5 Copper scope, ARS render-only, SAR observe-only, SPH PROPERTY_SOURCE_SPLIT
  BLOCKED; чужие контракты не менялись.

## 6. Решения владельца и следующий эксперимент

1. Принять FAIL Gate B; выбрать: (a) phase-field с меньшим ℓ и h<ℓ/2 для одновременной
   калибровки peak/G_f + monolithic/active-set solver для snap-сходимости; (b) state-based
   PD с локализующим damage законом и меньшим ℓ; (c) третий кандидат cohesive FEM.
2. Отдельный гейт на 2D hybrid FEM↔PD с трещиной через интерфейс (C) и 2D adaptive crack
   growth (D2); event-driven contact для collapse (D3).
3. Утвердить/отклонить CONTRACT-DELTA; выделить lease/RNA на UE-эксперимент и независимое
   ревью финального SHA.
**Следующий конкретный эксперимент**: PF-FEM-AT2 (или cohesive FEM) с ℓ=0.01–0.02 и
h≤ℓ/2 на training 0.6×0.3, монолитным/active-set решателем; калибровать (Gc_used,ℓ) на
peak=LEFM и G_f=300 одновременно; проверить holdout mixed/cavity/bending без подгонки;
цель ≤10% spread/mean/peak.

## 7. Воспроизведение/evidence

Из `Game/docs/STRUCTURAL-MATTER-RD-3/`:
- `python tools/reproduce_rd2.py` → exit 0, `results/rd2_reproduction.json` (~5 с).
- `python tests/test_rd3.py` → exit 0, `results/mutations_rd3.json`, `results/core_test_vectors.json`.
- `python tools/run_all.py` → exit 0, `results/*` (~101 с), `results/plots/*.png`.
Ключевые файлы: `SPEC.md` (V1→V2), `RD2-REPRODUCTION.md`, `METHOD-COMPARISON.md`,
`CONVERGENCE.md`, `ENERGY-LEDGER.md`, `CONTRACT-DELTA.md`, `CODEX-HANDOFF.md`,
`OPEN-BLOCKERS.json`, `manifest.json`, `src/structural_rd/*`, `tools/*`, `tests/*`, `results/*`.
Ограничения: self-review, CPU-only, UE/GPU/RHI NOT_RUN, независимая приёмка REVIEW_PENDING;
FAIL/BLOCKED/PARTIAL сохранены и не переименованы; production readiness не заявляется.
