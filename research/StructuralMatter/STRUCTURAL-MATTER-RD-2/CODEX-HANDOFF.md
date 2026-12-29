# CODEX-HANDOFF.md — STRUCTURAL-MATTER-RD-2

База RD-1: `f9d4885e6f6010cd467822e34b68e040c920bd8d` (content SHA RD-1 `58eee1ce...`).
Ветка `terralab/structural-matter-rd-2`, worktree
`C:/Users/Hasee/Desktop/projekt/Game-Structural-Matter-RD-2`. Все изменения только в
`Game/docs/STRUCTURAL-MATTER-RD-2/`. Production/конфиги/ассеты/канон не менялись.
UE/UBT/Editor/Monolith/GPU/RHI **NOT_RUN**. RD-1 не изменялся; его приёмка не состоялась.

## 1. Что сделано (все файлы в `Game/docs/STRUCTURAL-MATTER-RD-2/`)

- `SPEC.md` V1→V5 (история решений до официальных прогонов; причины в SPEC-CHANGELOG:
  V2 формула G_f, V3 traction/surface correction/lattice boundary, V4 FEM damage material/
  mesh/slit/affine BC, V5 SRI through-thickness mesh).
- `src/structural_rd/`: копия/расширение RD-1 + новые `pd2.py` (calibrated fracture law,
  traction/affine BC, volume correction, ghost-static, state-based linear static, virial/
  local stress), `damage_fem.py` (crack-band damage, zero-width slit, traction/affine),
  `fem_quad.py` (C3D10 full/SRI+stabilization, patch, rigid modes), `hybrid.py` (1D
  FEM↔PD shared interface + fine oracle), `phase.py` (enthalpy/latent synthetic), `rd2_experiments.py`.
- `tests/test_rd2.py` — mutation tests M6–M12 (все CAUGHT): G_f calibration, double mass
  interface, missed reaction, damage healing, lost latent heat, momentum violation, wrong
  surface correction.
- `tools/reproduce_rd1.py` — read-only проверка SHA/хешей RD-1 и свежее воспроизведение
  C1–C6 + mutation M1–M5 (36 с). `tools/run_all.py` — Gate A–G (~4 мин).
- `results/`: raw JSON/CSV/plots/log/run_meta; `rd1_reproduction.json`,
  `mutations_rd2.json`.
- `RD1-REPRODUCTION.md`, `CONVERGENCE.md`, `ENERGY-LEDGER.md`, `METHOD-COMPARISON.md`,
  `CONTRACT-DELTA.md`, `OPEN-BLOCKERS.json`, `REPORT.md`, `manifest.json`.

## 2. Воспроизведение (из каталога пакета)

```
python tools/reproduce_rd1.py   # ~36 s, пишет results/rd1_reproduction.json, exit 0
python tools/run_all.py         # ~232 s (4 мин), пишет results/*, exit 0
python tests/test_rd2.py        # 7/7 CAUGHT, пишет results/mutations_rd2.json, exit 0
```

## 3. Главные результаты и статусы

- Gate A: PASS (RD-1 SHA/хеши проверены с EOL-оговоркой; 12/12 чисел воспроизведены;
  M1–M5 повторены).
- **Gate B: FAIL** цели объективности (≤10% spread и |mean−300|/300≤10%):
  PD R-series 660.6/539.5/485.8 кДж/м² (spread 31.1%, mean +87%); FEM damage
  h=.05/.03/.02 → 461.0/496.2/524.2 (spread 12.8%, mean +65%). Dt-серия ~1%, размер ~1%,
  uncorrected PD 842–1230, H fixed δ=.10 573/698/1373, rot30 363, mixed 407; FEM `\`=496,
  mixed 423. Bending PARTIAL (FEM cantilever без повреждений, PD bend не реализован).
  FAIL сохранён; диагностика V3/V4 (σ0=200/670) сохранена.
- Gate C: C0/C1/C2 PASS; full C3D10 thin 15.5→7.4→3.6%, thick 13.4→7.1→4.5% (монотонно),
  но ν=.4999 full = 24.4% (volumetric locking); C3D10-SRI thin 3.6/2.2/4.0%, thick
  0.9/2.7/3.3% (finest ≤5%, не монотонно → критерий FAIL), ν=.4999 = 1.0% PASS; patch 1e-16,
  zero modes 6/6 после stabilization c_stab=0.05μ (без неё 7). Итог Gate C: **PARTIAL**
  (два средства сравнимы, ни одно не идеально; FAIL по строгой монотонности SRI записан).
- Gate D: kirsch static измерен (baseline/corr/ghost/state; corr E_eff/E=1.002); динамика
  с полостью: baseline первые 5 разрывов на границах (1407), **volume correction — первые 5
  в 0.007–0.017 м от полости (≤1.5dx), 872 разрыва → PASS**; контроль без отверстия 0
  разрывов; initial-velocity режим нестабилен (не засчитан); ghost dynamic BLOCKED (static
  ghost отчитан). Итог Gate D: **PASS scoped + BLOCKED ghost-dynamic**.
- Gate E: двусторонний 1D FEM↔PD интерфейс PASS (статика/масса/энергия точны, волна
  T=0.984 vs oracle 0.998, drift 5e-6, momentum ~1e-17); crack-crossing BLOCKED; ADAPT
  50 циклов/auto-refine/no-healing PASS. Итог: **PARTIAL** (crack crossing blocked).
- Gate F: PASS (SI enthalpy/latent: Q=760 кДж, error 0, 50 циклов error 0, plateau ok);
  AM/SPH integration BLOCKED. Итог: **PASS scoped + BLOCKED bridge**.
- Gate G: CPU benchmarks PASS (PD 725→?; см. results/g_benchmarks.csv), GPU/UE/RHI NOT_RUN;
  GPU estimate помечен ESTIMATE_NOT_MEASURED (≈5.0e6 bonds при 1024 B/bond и 80% 6GB).

## 4. Первый реальный UE-эксперимент (не запускать без lease/разрешения)

1. Прочитать `Game/docs/NEXT.md`, `STATUS.md`, `CANON.md` §15, RD-1 preflight, этот пакет;
   проверить worktree/lease; не трогать чужие worktrees/канон/конфиги/ассеты.
2. Сцена: существующая тестовая конструкция/рама TerraLab (или test fixture) с 3
   независимыми опорами, конечной прочностью элементов; oracle из `results/gate_C3.json`
   (RD-1 C3a–C3d): ΣRy=P, ΣM=0, удаление средней опоры → перераспределение, negative
   control, каскад ≥2 с механизмом.
3. Зафиксировать единицы SI→UE cm (`PhysicalUnits`), начальную ревизию, tolerance с учётом
   float/Chaos; измерить реакции/перемещения/энергию/время; визуал (ARS) не авторитет.
4. Не включать production SPH stepping, не менять канон/конфиги/ассеты без решения владельца.
   При расхождении с offline oracle — STOP, evidence, не ослаблять тест.
5. После прогона — независимое read-only ревью точного SHA; иначе REVIEW_PENDING.

## 5. Решения владельца

1. Принять FAIL Gate B как результат и выбрать направление: state-based/horizon-free PD
   или 2D cohesive/phase-field FEM с явной длиной внутреннего масштаба.
2. Решить по CONTRACT-DELTA: WMS structural provider (вне TT5 Copper), ARS/SAR bridges,
   AM/SPH phase bridge, PROPERTY_SOURCE_SPLIT.
3. Выделить lease/разрешение на UE-эксперимент §4 и независимое ревью финального SHA.
4. Решить, нужен ли 2D hybrid FEM-damage↔PD для crack-crossing (Gate E blocked) и
   ghost-dynamic (Gate D blocked).

## 6. Не заявлять

- Полноценную разрушаемость/объективность разрушения (Gate B **FAIL**), production
  готовность, интеграцию AM/SPH/WMS/ARS/SAR, точное восстановление микросостояния.
- GPU/UE/RHI измерения; победителя по одному тесту; независимую приёмку (REVIEW_PENDING).
