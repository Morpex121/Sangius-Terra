# CODEX-HANDOFF.md — STRUCTURAL-MATTER-RD-3

База RD-2: `cd4ef79000e6faf0c218873d0d374866a318cf06` (content SHA RD-2
`87a038b01454a0c0fd018088235ed67cfcc5816f`). Ветка `terralab/structural-matter-rd-3`,
worktree `C:/Users/Hasee/Desktop/projekt/Game-Structural-Matter-RD-3`. Все изменения только
в `Game/docs/STRUCTURAL-MATTER-RD-3/`. RD-1/RD-2 не изменялись (оба REVIEW_PENDING).
Production/конфиги/ассеты/канон не менялись. UE/UBT/Editor/Monolith/GPU/RHI NOT_RUN;
lease Codex не занимался.

## 1. Артефакты

- `SPEC.md` V1→V2 (причины/исходные результаты сохранены).
- `RD2-REPRODUCTION.md`, `METHOD-COMPARISON.md`, `CONVERGENCE.md`, `ENERGY-LEDGER.md`,
  `CONTRACT-DELTA.md`, `OPEN-BLOCKERS.json`, `REPORT.md`, `manifest.json`.
- `src/structural_rd/`: `phasefield.py` (PF-FEM-AT2), `sbpd_pf.py` (SB-PD-AT2),
  `lefm_ref.py` (independent compliance/LEFM reference), `collapse.py` (dynamic truss/
  gravity/contact/support loss), `sms_core.py` + `SmsCore.hpp` (portable reference core/
  interface), `rd3_experiments.py`, копии RD-2 модулей.
- `tests/test_rd3.py` — M13–M18 + portable core vectors.
- `tools/reproduce_rd2.py`, `tools/run_all.py`, `tools/gen_manifest.py`.
- `results/` — JSON/CSV/логи/графики (`results/plots/`).

## 2. Воспроизведение (из каталога пакета)

```
python tools\reproduce_rd2.py   # ~5 s, exit 0, results/rd2_reproduction.json
python tests\test_rd3.py        # 6/6 CAUGHT + core vectors PASS, exit 0
python tools\run_all.py         # ~100 s, exit 0, results/*
```

## 3. Статусы

- **A**: PASS (SHA/хеши RD-2; M6–M12 повторены; B PD/FEM/F числа совпали точно;
  FAIL B RD-2 сохранён; аудит ledger/площади/BC/единиц выполнен).
- **B**: **FAIL** overall.
  - LEFM reference (независимый): G/ε²=9.484e9 Дж/м², ε_c=0.005624,
    σ_nom_c=**109.45 МПа**, E_eff/E=0.6487 (h=.01).
  - PF-FEM-AT2 (Gc_used=182 кДж/м², ℓ=0.04): primary h=.03/.02/.015:
    G_f=**300.6/278.2/243.8 кДж/м²** (spread 20.7% FAIL, mean dev 8.6% ok),
    peak=**57.0/57.3/52.8 МПа** vs LEFM 109.45 (dev 48–52% FAIL), deps 2e-4→1e-4
    dev 9.0% (ok), `converged_all=False` (snap-шаги, FAIL). Calibration G_f=300.57
    achieved, simultaneous peak calibration NOT achieved → B1 FAIL. Holdouts: mixed
    G_f 270.6 (-9.8%), peak 54.7; cavity peak 63.3 (no d>0.5); no-hole peak 98.2,
    no localized d>0.5; bending BLOCKED.
  - SB-PD-AT2 (Gc=300, ℓ=0.04): dx=.04/.03/.025 G_f=**690.2/933.8/865.4** (spread 29.4%),
    peak=153.9/137.9/128.7, converged True/False/False, drift ≤0.5%, diffuse damage;
    dx=.02 not run (PARTIAL); criterion FAIL.
- **C**: **BLOCKED** — 2D damage-capable FEM↔PD hybrid/crack crossing не реализован;
  1D RD-2 не подставляется.
- **D**: D1 adaptation PASS (50 cycles invariants ≤2.2e-16, microstate errors = bounds
  pos 0.0342 м / vel 1.227 м/с / temp 61.5 К, storage est 4416 B, no healing, 0.627 мс/цикл);
  D2 adaptation during 2D crack growth **BLOCKED**; D3 support-loss collapse **PARTIAL**
  (negative control stable max_drop 2.5e-5/0 contacts/0 breaks; collapse after right
  support removal: max_drop 1.4361 м both dt, 4 bars broke, 677/373 contacts, first contact
  0.5573 s; drift -0.87%/-0.28%; final K differs 58% coarse/fine → energy contact convergence
  not achieved; no scripted collapse).
- **E**: **PASS scoped** — portable Python reference + C++ interface/pseudocode; SI vectors
  (hybrid static energy 0.125 мДж exact, mass 0.3 кг, u_int 5e-6, wave T 0.984 vs oracle
  0.998, drift 5e-6; phase Q=760 кДж error 0; contact p 7.0, dKE -7.68 J); deterministic
  hashes 3/3; CPU hybrid wave p50 5.85 мс/p95 5.94 мс, peak traced 28 084 B; GPU memory
  only ESTIMATE_NOT_MEASURED; AM/SPH/PROPERTY_SOURCE_SPLIT/WMS/ARS/SAR blocked/scoped.
- **F**: PASS — M13–M18 все CAUGHT + core vectors PASS.
- **G**: environment PASS; UE/GPU/RHI NOT_RUN; REVIEW_PENDING.

## 4. Первый UE-эксперимент (НЕ запускать без lease/разрешения)

1. Прочитать AGENTS.md, CANON §15, NEXT/STATUS, RD-1/RD-2/RD-3 пакеты; проверить worktree/
   lease; не трогать чужие worktrees/канон/конфиги/ассеты; не занимать lease Codex.
2. Сцена: тестовая рама/мост TerraLab с опорами; negative control — удаление неключевой
   опоры (альтернативный путь); сценарий обрушения — потеря крайней опоры под гравитацией;
   oracle из `results/D3_support_loss_collapse.json` + `results/gate_C3.json` RD-1:
   реакции/момент, устойчивость, отсутствие скриптового обрушения, энергия (PE гравитации,
   K, U, E_frac, контактная диссипация, drift), контакты с полом.
3. Единицы SI→UE cm; tolerance с учётом float/Chaos; визуал (ARS) — не авторитет;
   production SPH stepping OFF; не менять канон/конфиги/ассеты.
4. При расхождении — STOP/evidence, не ослаблять тест; после — независимое read-only
   ревью точного SHA.

## 5. Решения владельца

1. Принять FAIL Gate B; выбрать направление: (а) phase-field с меньшим ℓ и мелкой сеткой
   (h<ℓ/2) для одновременной калибровки peak/G_f; (б) state-based PD с локализующим
   damage законом/меньшим ℓ и калибровкой; (в) третий кандидат — cohesive FEM.
2. Выделить бюджет/исполнителя на 2D гибрид с трещиной через интерфейс (Gate C) и
   2D adaptive crack growth (D2).
3. Утвердить/отклонить CONTRACT-DELTA (без изменения чужих контрактов).
4. Выделить lease/RNA на UE-эксперимент §4 и независимое ревью финального SHA.

## 6. Не заявлять

Production readiness, PASS Gate B, независимую приёмку RD-1/RD-2/RD-3, 2D hybrid crack
crossing, adaptive 2D crack growth, AM/SPH bridge, WMS/ARS/SAR integration, GPU-замеры.
