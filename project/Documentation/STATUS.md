# STATUS - Sangius Terra, 2026-12-07 (lean index; orchestrator reads NEXT+STATUS each turn)
ARS-SIMLOAD · 30.12.2026 · PARTIAL · 6ed6a8da. См. ARS-SIMLOAD/index.html и CHECKPOINT.json. Набор run-20261230-225912 прошёл 138/138, WholeWorld 5/5, профиль 12 запусков. У 50/61 направлений есть операция в общей сцене. Флаги индексов и бюджета выключены по умолчанию. H-C и F06 не допущены.
Full history (all run-ids, evidence) before 2026-12-07: Game/docs/archive/STATUS-2026-12-07.md
Central Convergence · 29.12.2026 · PARTIAL. Ветка codex/terralab-central-convergence-1. Общий кадр хранит состояние игрока, почву и счётчик Gebo. Разрез распределяет заряд по объёму. Play-World-Drive.cmd открывает отдельный экспериментальный профиль. Проверять по Game.Central.WholeWorld, журналам UE и манифесту cloud-lab. Предыдущие сборки относятся к старым ревизиям.
Central R3A. WORLD-V2.md (Play-World.cmd, 94/94 run-20261226-223026). CENTRAL-FINAL-RD-INTEGRATION-1/REPORT.md, base ac4d09c6, 13/16 incl. 3 unchanged REST failures, CSR test-only OFF. R3A-SYSTEMS-2 94/94, cold 4/4, live 2/2. R3A-WIN64-1 Cook OK, packaged 4/4, WMS cold 2/2, CSV exit 777003, Alpha13 smoke 4/4. R2 packaged D3D12 automated Keys, Journal, Water, Support pass in scope. CSV exit failed (TERRALAB-NY-WIN64-2/REPORT.md). Evidence: run-id in gate files. Modes switched by agent (LOG-39/sec15.9). Runes conditionally open (LOG-40).

## Closed (one line = one gate; full text in archive; do not redo)
2026-12-07 DATA-WORLD-1 pass | 13/13 run-20261207-125056 | Data/data-gates.json | catalog 4402->5286 (+884): ordinary flora, organic soils/deposits, Ice category (cryosphere), straw, charcoal; existing 4402 byte-identical; generator-resident part7 + D1=B backport; headless seed created=884 + MI_ST visuals=884; world props off SingingGrass
2026-12-07 WATER-3a pass | 14/14 run-20261207-115335 | Runes/water-gates.json | VFX counters presentation-only, zero ledger mass; splash pool cap 3000 independent of SPH caps
2026-12-07 GEN-1 pass | 4/4 run-20261207-120017 | Terrain/terrain-gates.json | deterministic heightfield + FNV hash + water descriptors + PMC mesh/collision
2026-12-06 WATER-2-HARDCODE pass | 23/23 run-20261206-123541 | Runes/water-gates.json | single WaterRefTemperatureK constant
2026-12-06 WATER-2-GATES-REENDUCED pass | 1/1 + 4/4 run-20261206-123825, run-20261206-123928 | Runes/water-gates.json | env parity + stepping legacy
2026-12-04 WATER-2-LEDGER pass | 33/33 run-20261204-160717 | Runes/water-gates.json | double ledger, latent cycle +/-1050048 J, thaw lattice
2026-12-04 WATER-2-STAB pass | 29/29 run-20261204-142934 | Runes/water-gates.json | NoLeak global conservation
2026-12-04 WATER-2-FIX blocked Q1 | 28/29 run-20261204-065430 | Runes/water-gates.json | sleep full-path defect (superseded by STAB)
2026-12-03 WATER-2 pass | 9/9 new + 19/19 reg run-20261203-190320, run-20261203-190445 | Runes/water-gates.json | SPH coupling facade
2026-12-03 WATER-1 pass | 10/10 run-20261203-182607 | Runes/water-gates.json | lazy SPH core
2026-12-03 TREE-STYLE-GEO pass | 58/63 run-20261203-064532 | Levels/level-gates.json | compound <=16 parts, crown 6 clusters
2026-12-03 TREE-REBUILD in_progress | 65/72 run-20261203-165230 | Levels/level-gates.json | impact-gate verified; crown rho diag
2026-12-02 TREE-PIE-2 blocked foreign | 55/60 run-20261202-164242 | Levels/level-gates.json | closing speed not chips
2026-12-02 TREE-PIE-1 blocked foreign | 54/57 | Levels/level-gates.json | rescale-before-AttachBody green
2026-12-02 FIELD-RES-1 pass | 69/69 run-20261202-121430 | Levels/level-gates.json | coverage classifier, k=clamp, kerf 0
2026-12-02 SLICE-GRAZE-2 pass code / RHI blocked | 54/54 run-20261202-150555 | Levels/level-gates.json | V_kerf exact remainder
2026-12-02 SLICE-GRAZE-1 blocked | 52/54 run-20261202-141549 | Levels/level-gates.json | cap-centroid fix + graze fallback
2026-12-02 COMPOUND-2 blocked foreign | 8/10 run-20261202-133050 | Levels/level-gates.json | FillFraction 0.03 crown
2026-12-02 COMPOUND-1 blocked owner | 68/69 run-20261202-131424 | Levels/level-gates.json | compound <=5 parts
2026-12-01 FIELD-MATRIX blocked defects | 10/11 run-20261201-130847 | Levels/level-gates.json | Thermal enthalpy defect
2026-12-01 THERMO-2 pass | 62/62 run-20261201-135016 | Levels/level-gates.json | CSV t_melt/t_boil filled
2026-12-01 THERMO-1 blocked | 60/62 run-20261201-132630 | Levels/level-gates.json | EM conductor ANTI-LOOP
2026-12-01 SLICE-5 pass | 38/38 run-20261201-123814 | Levels/level-gates.json | nested-convex field integrator
2026-12-01 SLICE-4 blocked | 19/20 run-20261201-113716 | Levels/level-gates.json | SliceRouter wiring; tree mass aliasing
2026-12-01 SLICE-3 blocked/pass | run-20261201-093902, run-20261201-102413, run-20261201-105857 | Levels/level-gates.json | chip render path (SLICE-3-F)
2026-11-30 SLICE-2 pass | 3/3 run-20261130-213835 | Levels/level-gates.json | convex simple collision
2026-11-30 SLICE-1 pass | 12/12 run-20261130-204315 | Levels/level-gates.json | pure plane-cut math
2026-11-29..30 LAB series (LAB-1/F/F2/CUT/2/FINAL/VIS/REAL/PERF/LIVE/FIX/REBUILD/NOHANG/STABLE/UNIFY/VISIBLE) - per-gate text in archive
2026-12-06 S5-REGRESSION done | 492 green / 45 red (12 known + 1 env + 32 new), 3 crashes | .orch/S5-REPORT.md | decisions -> HUMAN-QUEUE

## Active / Owner decisions
2026-12-14 REST-THERMAL-1, AM-03A and AM-03-ENERGY-1 accepted within scope. SPH-NEIGHBOR-2 accepted 8f985624. PENDING-PROGRESS-1 accepted 4becca28. FORM-1 accepted 24ac777e. SPH-PRESSURE-SI-1 BLOCKED 75/79 run-20261215-173338, diagnostic repeat 13/13 run-20261215-173818. 93b7b037 SI units and LOG-52 accepted within scope only. AM-03B paused, production SPH off. Known-red REST — Game.Terrain.LakeSleepReturnsMass, Game.Water.SphLedgerThawLatticeStep, Game.Water.SphSleepFullPath. | SPH-PRESSURE-SI-1.md, Runes/water-gates.json
WATER-3a + GEN-1 + DATA-WORLD-1 owner acceptance; GEN-1b in progress; R-CAST map hypothesis (L_TestRoom vs Lvl_IntroRoom).
HUMAN-QUEUE Open: S5-regression (8 items), origin 2262/4402, SI/A-Ea, energy ledger, EM island, SchemaVersion.
Older gates (LOG-44, playtest fixes, PRODUCTION-FIXES, PLAY1, D/F/G/H/I, core 145/148) - archive/STATUS-2026-12-07.md.
