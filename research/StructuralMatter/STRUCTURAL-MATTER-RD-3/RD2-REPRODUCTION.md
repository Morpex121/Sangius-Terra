# RD2-REPRODUCTION.md — проверка и воспроизведение RD-2 (Gate A RD-3)

Дата: 2026-12-20. База RD-3: RD-2 final `cd4ef79000e6faf0c218873d0d374866a318cf06`,
content SHA RD-2 `87a038b01454a0c0fd018088235ed67cfcc5816f`. RD-1/RD-2 не изменялись;
RD-3 worktree создан от `cd4ef790`. RD-1/RD-2 остаются REVIEW_PENDING (не названы
независимо принятыми).

## 1. SHA/манифест/хеши

- Создан `terralab/structural-matter-rd-3` от `cd4ef790...`.
- `manifest.json` RD-2: `final_sha_content=87a038b0...` совпал; 75 артефактов проверены
  по SHA-256 (raw или после LF/CR нормализации — checkout Windows конвертирует EOL);
  несовпавших по содержимому нет.

## 2. Воспроизведение

`python tools/reproduce_rd2.py` (read-only, RD-2 src на sys.path, без записи в RD-2) →
`results/rd2_reproduction.json`:

- RD-2 mutation tests M6–M12: все **CAUGHT** (повторены вызовом функций без main).
- Свежие числа совпали с сохранёнными RD-2 **точно** (rel_diff=0):
  - PD R dx=0.04 G_f = **660.5522 кДж/м²** (RD-2 660.5522);
  - FEM damage h=0.03 G_f = **496.1553 кДж/м²** (RD-2 496.1553);
  - phase F Q_in = **760 000 Дж** (RD-2 760 000).
- RD-2 FAIL B сохранён: PD spread **31.1%**, mean **+87%** к 300; FEM spread **12.8%**,
  mean **+65%**; ни один не PASS.

## 3. Аудит ledger / площади трещины / BC / единиц

- **Площадь трещины:** RD-1/RD-2 использовали `A_nominal = ligament × thickness` =
  0.15 м² (одна **плоскость** раздела трещины; в Griffith `G_c = 2γ_s` уже учитывает две
  физические поверхности через коэффициент 2). RD-3 фиксирует это явно: `A_plane` —
  проекция одной плоскости; `A_actual` (ветвление/шероховатость, две поверхности
  `2·A_actual`) оценивается отдельно; RD-2 фактическую площадь не оценивал (пробел
  устранён в RD-3 частично: `extent_below_tip`/`damage_geometry` в результатах B).
- **Ledger RD-2:** PD traction R: `drift_rel` 7.6e-8, 4.9e-8, 4.1e-8 (отлично);
  FEM damage primary: drift_rel 1.62e-3, 1.13e-3, 9.82e-4 (~0.1–0.16%, численная
  ошибка lumped mass/Verlet, не физическая диссипация). В RD-3 PF-FEM/SBPD ledger
  считается по формуле `W_ext = ΔE_el + E_frac + drift` (см. ENERGY-LEDGER.md).
- **BC RD-2:** PD — симметричная тяга + volume/stiffness correction (V3); displacement
  control оставлен diagnostic; FEM — affine displacement grips (ux,uy с пуассоновским
  компонентом), top/bottom свободны. RD-3 phase-field использует такие же affine grips;
  SBPD — affine grips на граничных частицах; изгиб phase-field не реализован (BLOCKED).
- **Единицы:** SI (m, s, kg, N, Pa, J, K), 2D толщина 1 м; приведены к SI явно.
- **Сохранение FAIL B:** новые критерии RD-3 отдельны; старый FAIL не переименован.
