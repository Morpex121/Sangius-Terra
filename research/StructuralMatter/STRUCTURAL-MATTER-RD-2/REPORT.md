# REPORT.md — STRUCTURAL-MATTER-RD-2 (итоговый отчёт)

**Статус: RD2_COMPLETE_SCOPED. UE/GPU/RHI: NOT_RUN. Production integration: NOT DONE.**
База: RD-1 final `f9d4885e6f6010cd467822e34b68e040c920bd8d` (content SHA RD-1
`58eee1ced2e8e60ff0644593f9c0469d9caffc50`), ветка `terralab/structural-matter-rd-2`,
worktree `C:/Users/Hasee/Desktop/projekt/Game-Structural-Matter-RD-2`. Все изменения — только
`Game/docs/STRUCTURAL-MATTER-RD-2/`; RD-1, production, конфиги, ассеты, канон не менялись.
CPU-only Python/NumPy/SciPy (Windows 10, i5-10200H 4c/8t, 31.8 GiB, Python 3.14.7,
NumPy 2.5.2, SciPy 1.18.1, Matplotlib 3.11.2, psutil 7.2.2, seed 20261219).

Self-review; независимая приёмка отсутствует (`REVIEW_PENDING`). Ни один результат не
является заявлением о production readiness, полноценной разрушаемости/боёвке или интеграции.

## 1. Ответ на главный вопрос

**Может ли разрушение оставаться физически согласованным при смене разрешения и
представления?** В измеренном scope RD-2 — **НЕТ, пока не может быть доказано**:
Gate B **FAIL** (см. §2): одна энергетическая калибровка PD s_c и crack-band FEM damage не
дают одновременно spread≤10% и среднего G_f в пределах ±10% от G_c=300 кДж/м². При этом
удалось локализовать причины и получить работающие части: quadratic FEM снимает
shear/bending locking, SRI снимает volumetric locking (но не монотонен), volume correction
PD устраняет boundary-dominant разрушение у полости, 1D FEM↔PD интерфейс сохраняет
массу/импульс/энергию и пропускает упругую волну с ΔT=0.014, синтетический фазовый
энтальпийный эталон точен до 0.

## 2. Статусы по гейтам

| Гейт | Статус | Ключевые числа |
|---|---|---|
| A · preflight/SPEC/audit | **PASS** | SHA/хеши RD-1 проверены (EOL-оговорка); 12/12 воспроизведённых чисел; M1–M5 повторены; SPEC V1→V5 |
| B · объективность разрушения | **FAIL** (bending PARTIAL) | PD R: 660.6/539.5/485.8 (spread 31.1%, mean +87%); FEM h: 461.0/496.2/524.2 (spread 12.8%, mean +65%); dt ~1%, size ~1%, H fixed δ=.10 572.6/698.4/1372.9; uncorrected PD 1230.4/842.5; rot30 363.1, mixed 407.0; FEM diag `\` 496.2, mixed 422.8; drift PD ~1e-7, FEM ~1e-3 |
| C · FEM locking | **PARTIAL/FAIL strict** | C0/C1/C2 PASS; full C3D10 thin 15.5→7.4→3.6%, thick 13.4→7.1→4.5%, ν=.4999 24.4% (locking); SRI thin 3.6/2.2/4.0%, thick 0.9/2.7/3.3% (finest ≤5%, не монотонно → FAIL), ν=.4999 1.0%; patch 1e-16; zero modes 6/6 |
| D · surface effects/порода | **PASS scoped**, ghost-dynamic **BLOCKED** | no-hole sxx/Eeps: baseline 0.946, corr 1.002, ghost 1.139, state 0.985; динамика: baseline первые разрывы на границах (1407), **corr — первые 5 в 0.007–0.017 м от полости (≤1.5dx), 872 → PASS**; контроль без отверстия 0; initial-velocity режим численно нестабилен (не засчитан) |
| E · гибрид/адаптация | **PARTIAL** (crack crossing BLOCKED) | статика: энергия rel 1e-16, масса rel 1e-16, u_int=δ/2; волна: T=0.984 vs ориентир 0.998, R=0.016, drift 5.2e-6, Δp=2.9e-17; ADAPT 50 циклов ≤1e-12, auto-refine = fine oracle |
| F · фазовая граница | **PASS scoped**, AM/SPH **BLOCKED** | Q=760 000 Дж, enthalpy error 0, plateau Tm ok, f=0.3 точно, 50 циклов error 0 Дж, M10 теряет 400 000 Дж и ловится |
| G · измерения/мутации | **PASS** (GPU/UE NOT_RUN) | PD 1 мс физ. → 3.84 с wall (~3824 шагов, N~686); FEM damage h=.03 0.19 с; hybrid wave 5.9 мс (226 шагов); M6–M12 все CAUGHT; GPU estimate только ESTIMATE_NOT_MEASURED |
| Review | **REVIEW_PENDING** | независимое read-only ревью точного SHA не проводилось |

## 3. Gate A: RD-1 воспроизведение и аудит

`RD1-REPRODUCTION.md`: SHA/манифест RD-1 проверены (raw-хеши текста в RD-2 checkout
отличаются только EOL CRLF; 15 файлов совпали после LF-нормализации, fem.py — по
git-объекту/CR-нормализации; git-дерево `f9d4885e` идентично). Свежий прогон RD-1 C1–C6
воспроизвёл C1b tetra V1, C2a, C2c (547.1/458.7/390.2/337.8), C3d, C4d, C5a, C6b BLOCKED;
M1–M5 PASS/CAUGHT.

Аудит: **RD-1 C2c PASS означал только факт измерения зависимости** G_f от dx/δ, а не
объективность (spread 33.7%). RD-1 PD использовал гребёнку на границе (каждая вторая строка
треугольной решётки) и фиксировал/тянул только её — RD-2 использует граничный слой 0.6dx;
RD-1 C4d V1 oracle был несовершенен (V3 исправлен); RD-1 ductile-демпфирование заменено
реверсацией границы (V3); энерголеджер RD-1 после исправлений сходился ~1e-6…1e-8.

## 4. Gate B: что именно измерено

- **PD (traction + volume correction)**: R primary (δ=3dx, dx .04/.025/.02):
  G_f=660.6/539.5/485.8 кДж/м², spread 31.1%, mean 561.9 (+87%). T dt: 542.8/539.5/537.6
  (~1%); S size 0.4×0.2: 545.1 (~1%); H fixed δ=0.10: 572.6/698.4/1372.9 (при dx=.02
  δ/dx=5 — 2567 разрывов, зона дробления); uncorrected: 1230.4/842.5 (surface layer
  завышает); rot30 363.1, mixed 407.0; контроль displacement-control 498.6 (drift 1.57e-5).
  Калибровка s_c: 0.010487/0.013266/0.014831 (dx .04/.025/.02) из
  `s_c²=2πG_cA_cell/(V²ΣcL²)`; lattice-sum verification 2–4e-16; theoretical angular
  anisotropy 292.6–302.7 (1.034). Первые разрывы R/H/T/O/S — у вершины надреза.
- **FEM damage crack-band (affine control, σ0=550 МПа, G_c=300 кДж/м²)**:
  h=.05/.03/.02 → G_f=461.0/496.2/524.2 (spread 12.8%, mean 493.8, +65%), failed 8/10/14,
  peak stress 214/202/190 МПа, drift_rel 1.6e-3/1.1e-3/9.8e-4; diag `\`=496.2 (совпал),
  mixed notch=422.8. Эксплораторные σ0=200 МПа (диффузное повреждение, process zone 0.225 мм
  ≪ h, Ediss 200–330 кДж) и σ0=670 МПа (ε_c<ε_0 при h=.05) сохранены как FAIL-диагностика
  в SPEC V4/REPORT.
- **Что из этого следует**: шаг времени и размер образца в PD не главные; главный источник
  необъективности — нелокальная зона/горизонт (δ/dx), ветвление/шероховатость трещины,
  поверхностная коррекция и h-зависимость crack-band. Engineering goal ≤10% **не достигнут**;
  FAIL сохранён. Предложение следующего шага — state-based/horizon-free или cohesive/
  phase-field с явной внутренней длиной, калибруемой на peak load и G_f одновременно.
- Bending task PARTIAL/BLOCKED: FEM cantilever bend 4000 шагов без повреждений; PD
  3-point bend не реализован (нужен roller/contact BC).

## 5. Gate C–F кратко (подробности — CONVERGENCE/ENERGY-LEDGER/CONTRACT-DELTA)

- **C**: C3D10 полная квадратура точно проходит patch/rigid modes и монотонно сходится на
  thin/thick (3.6%/4.5% на finest), но лочится volumetric при ν=0.4999 (24.4%). C3D10-SRI
  (mean-dilatation + c_stab=0.05μ) снимает volumetric locking (1.0%) и даёт ≤5% на finest
  thin/thick, но не монотонен (3.6→2.2→4.0; 0.9→2.7→3.3) → строгий FAIL по монотонности
  записан; unstabilized SRI имел 7-ю нулевую моду; 1×1-through-thickness SRI давал 38–49%
  слишком мягко (SPEC V5). Timoshenko beam используется только как member-level oracle.
- **D**: volume correction улучшает однородную деформацию (0.946→1.002) и локализует
  разрушение у полости (первые 5 разрывов в 0.007–0.017 м ≤1.5dx, 872 разрыва; baseline —
  у границ 1407). Ghost static: affine patch точен (1.0), но free-surface uniaxial 1.139 и
  Kirsch-отношения хуже; ghost dynamic BLOCKED. State-based linear (без разрушения) даёт
  E_eff/E=0.985. Альтернативная загрузка initial-velocity численно разошлась (broken=0,
  огромный drift) — не засчитана.
- **E**: 1D FEM↔PD shared interface: масса 0.3 кг точно (интерфейс 7.5 г учтён один раз),
  энергия совпадает с аналитикой, unload/reload нулевой остаток; волна T=0.984 vs fine-PD
  0.998 (ΔT=0.014), R=0.016, drift 5.2e-6, Δp=2.9e-17. Трещина через интерфейс BLOCKED
  (нужен 2D damage-FEM hybrid). ADAPT-G 50 циклов + auto-refine + no-healing PASS.
- **F**: синтетический S_PHASE (не MaterialId): Q=760 кДж, error 0, плато Tm=1000 K,
  f=0.3 точно, 50 циклов error 0, масса/импульс сохранены; M10 (L_f=0) ловится. AM/SPH
  bridge BLOCKED (нет утверждённого контракта/воды; PROPERTY_SOURCE_SPLIT открыт).
- **G**: M6–M12 все CAUGHT (G_f калибровка, двойная масса интерфейса, пропущенная реакция,
  damage healing, потеря latent heat, нарушение импульса, ошибочная surface correction).
  CPU benchmarks в `results/g_benchmarks.csv`; GPU/UE/RHI NOT_RUN; GPU оценка только по
  памяти/арифметике (`ESTIMATE_NOT_MEASURED`, ≈5.03e6 связей при 1024 Б/связь и 80% 6 ГБ).

## 6. Решения владельца и следующий конкретный эксперимент

1. Принять FAIL Gate B как honest result; выбрать ветку: (a) state-based/horizon-free PD с
   законом повреждения и коррекцией горизонта, либо (b) 2D cohesive/phase-field FEM с явной
   внутренней длиной, либо (c) оба параллельно с общим oracle peak load + G_f.
2. Утвердить/отклонить `CONTRACT-DELTA.md` (WMS structural provider вне TT5 Copper, ARS/SAR
   read-only, AM/SPH phase bridge, PROPERTY_SOURCE_SPLIT, stable IDs/lineage/active-rest).
3. Выделить lease/разрешение на первый UE-эксперимент с потерей опоры по `CODEX-HANDOFF.md`
   §4 (сейчас NOT_RUN) и назначить независимое read-only ревью финального SHA.
4. Отдельные решения по blocked: ghost-dynamic (D), 2D hybrid crack crossing (E), bending
   task (B), C3D10-SRI monotonic/volumetric formulation (C).

**Следующий эксперимент**: 2D ordinary state-based PD (или cohesive phase-field FEM) на той
же S_STRUCT задаче (0.6×0.3, надрез, G_c=300 кДж/м²), с калибровкой внутреннего масштаба
по двум величинам (peak load и G_f) на **калибровочной** конфигурации и проверкой на
holdout (δ, dx, размер, ориентация, образец без отверстия/с полостью) с тем же допуском
≤10%; параллельно — 2D hybrid damage-FEM↔PD для crack-crossing и ghost-dynamic.

## 7. Воспроизведение и evidence

Из `Game/docs/STRUCTURAL-MATTER-RD-2/`:
- `python tools/reproduce_rd1.py` → exit 0, `results/rd1_reproduction.json` (~36 с).
- `python tools/run_all.py` → exit 0, `results/*`, `results/run_meta.json` (~232 с; в логе
  был warning matplotlib о пустой legend, исправлено; итоговые графики в `results/plots/`).
- `python tests/test_rd2.py` → exit 0, `results/mutations_rd2.json` (7/7 CAUGHT).
- Ключевые файлы: `SPEC.md`, `RD1-REPRODUCTION.md`, `CONVERGENCE.md`, `ENERGY-LEDGER.md`,
  `METHOD-COMPARISON.md`, `CONTRACT-DELTA.md`, `CODEX-HANDOFF.md`, `OPEN-BLOCKERS.json`,
  `manifest.json`, `src/structural_rd/*`, `tools/*`, `tests/*`, `results/*`.
- Ограничения: self-review, offline CPU only, UE/native/GPU/RHI NOT_RUN, независимая приёмка
  REVIEW_PENDING; часть гейтов FAIL/BLOCKED/PARTIAL сохранена и не переименована.
