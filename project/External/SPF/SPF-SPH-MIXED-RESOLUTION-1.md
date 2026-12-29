# SPF-SPH-MIXED-RESOLUTION-1 — bounded reference selection

Status: **RESEARCH_EXECUTED / PASS** (predeclared corpus A–H + baseline A–J reproduced), **CANDIDATE_ACCEPTANCE = NONE_ACCEPTED**, **MIXED_RESOLUTION_SUPPORT = MIXED_RESOLUTION_UNSUPPORTED**, **PRODUCTION_INTEGRATION = NOT_STARTED_OFF**. Production SPH stepping remains **OFF**; no production SPH/Terra/Game/SAR change; no UE run; no blockers cleared; no self-accept.

- Work repository: `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework`
- Research baseline `9d61d195e8a7b412695775e8ee46477ab08d8b63`; actual parent/HEAD at spec predeclaration `68edae4ad49508b4877595a1544a983bade03a01` (SPF-SAR-CONTRACT-1 commit); Game and SAR read-only, untouched.
- Spec predeclared before experiments: `Data/Reference/sph_mixed_resolution_spec.json` (fixtures, masks, expectations, denominators, tolerances; new thresholds marked `proposed`; original A–J corpus/tolerances unchanged).
- Independent solver: `Core/python/spf/sph_mixed_resolution.py`; tests: `Tests/test_sph_mixed_resolution.py`; evidence: `Evidence/sph-mixed-resolution.json`.
- CLI/MCP allowlisted suite additive: `sph_mixed_resolution` (`python CLI/spf.py test sph_mixed_resolution`, MCP `physics_test(suite="sph_mixed_resolution")`); MCP tools remain 21.

## 1. Baseline reproduction (original A–J, no tolerance changes)

Main baseline checks A (FD gradient), D (mixed interface), E (closed free expansion/dt), I (CFL) were re-executed with original fixtures and original tolerances (all PASS); full original A–J corpus and prior evidence remain preserved in `Evidence/sph-pressure-energy-reference.json`.

Fixed conventions verified: 3D Poly6 `W(r,H)=315/(64*pi*H^9)*(H^2-r^2)^3`, `grad_i W=-945/(32*pi*H^9)*(H^2-r^2)^2*(x_i-x_j)`; `H_i=2r_i`, `m_i=rho0*dx^3`, `r_i=dx`; Tait `P=B((rho/rho0)^gamma-1)`, `B=2000 Pa`, `gamma=7`, `rho0=1000 kg/m^3`; barotropic `u(rho)` with `du/drho=P/rho^2`; SI units and double precision; symplectic velocity Verlet; force sign checked by repulsion/FD energy gradient.

Measured baseline highlights:
- Candidate FD energy gradient finest ~`1.42e-8` vs legacy common-H mismatch ~`0.2676`.
- Closed free-expansion finest energy error ~`1.157e-6 J` (candidate) vs ~`1.332e-3 J` (legacy).
- dt ratio ~`16` at dt factor `4` is **NOT order 16**: using actual dt ratios `p=log(|e1|/|e2|)/log(dt1/dt2)` gives expansion orders `[2.0007, 2.0002]` (~order 2); prior compressed-acoustic evidence recorded orders ~2.007/2.002. Legacy expansion order is not convergent/near zero/negative in the old table; reported raw.
- CFL ratios (not FPS gains): local-support vs max-H ~`0.57735`, compressed/uniform ~`0.52892`.
- Old `SPF-SPH-REFERENCE-1` Gaussian interface jump ~`4.6% rho0` and current Poly6 mixed fixture jump ~`20.08% rho0` are **not directly comparable**: different kernel, free-surface/thin-patch fixture and resolutions. Both remain preserved with provenance; no mixing of metrics.

## 2. Physical contracts of controls and the two candidates

| Model | Density estimator | EOS / discrete energy U | Force / derivative | Pair symmetry, support, h dependence |
|---|---|---|---|---|
| **R0 historical common-H (control)** | `rho_i=m_i W(0,H_i)+sum_{j!=i} m_j W(r_ij,H_j)` | Tait; `U=sum_i m_i u(rho_i)`, `u'(rho)=P/rho^2` | `F_i=-sum_j m_i m_j ((P_i+P_j)/(rho_i rho_j)) grad_i W(r_ij,max(H_i,H_j))` | antisymmetric/central, NOT exact `-grad U`; nonconservative work measured; `H_i=2r_i` fixed, pair cutoff max(H) |
| **R1 fixed-H variational (control)** | same as R0 | same U | `F_i=-sum_j m_i m_j [(P_i/rho_i^2) grad_i W(r_ij,H_j)+(P_j/rho_j^2) grad_i W(r_ij,H_i)]` | exact variational derivative for fixed per-particle H; spatially heterogeneous fixed-H is NOT density-dependent h |
| **C1 symmetric pair-support conservative (candidate 1)** | `rho_i=m_i W(0,H_i)+sum_{j!=i} m_j W(r_ij,H_ij)`, `H_ij=max(H_i,H_j)` | same Tait/U | exact `F_i=-dU/dx_i = -sum_j m_i m_j [(P_i/rho_i^2)+(P_j/rho_j^2)] grad_i W(r_ij,H_ij)` | antisymmetric/central, exact discrete energy gradient; fixed per-particle H, symmetric pair support only; density normalization is not a conservation proof by itself |
| **C2 uniform-patch policy fixed-H (candidate 2)** | R1 inside a uniform-resolution interacting patch; **refuses** `MIXED_RESOLUTION_UNSUPPORTED` before density/force/state publication if any interacting pair has `|H_i-H_j|>1e-12 max(H_i,H_j)` and `r<max(H_i,H_j)` | same U on uniform patches; transition energy jump accounted, no invented compensation | same as R1 inside uniform patch; no mixed-support force/state produced | fixed H per patch; noninteracting different-resolution patches allowed only when cross-support pairs have `r>=max(H)`; dynamic split/merge only between uniform states with exact M/P/L |

All models: no extra stabilizers (no artificial viscosity/delta-SPH/XSPH/shifting/density diffusion/pressure smoothing), no rho/v/P clamps, no silent fallback; negative pressure is diagnostic. Periodics use minimum-image boxes; reduced gravity fixture uses smooth conservative penalty walls with declared limitations (not hard-wall/DBC/REST or UE water contact).

### Source citations / external methods / dependencies

- Historical actual finalization formula/kernel/EOS provenance: pinned `Reference/Game/Source/Game/Runes/WaterSphCore.{h,cpp}` (`de595b56...`), `Reference/Game/docs/SPH-PRESSURE-SI-1.md`, `Reference/Game/docs/SPH-PRESSURE-FORM-1.md`, and prior SPF docs `SPF-SPH-PRESSURE-ENERGY-REFERENCE-1.md` / `Evidence/sph-pressure-energy-reference.json`.
- External WCSPH/smoothing/variable-resolution context is study-only from existing registry entries: PySPH (BSD-3-Clause observed head `1cd3dea9...`), DualSPHysics (LGPL-2.1 observed head `92c27e03...`), SPlisHSPlasH (MIT observed head `043c3730...`); no external code, headers, data or dependencies copied/linked; project license unchanged; no paid SDK. C1 derivation is self-contained from `U=sum m_i u(rho_i)`; no external solver dependency added. No copyleft isolation argument is used.

## 3. Predeclared 3D corpus and measured comparative results

The corpus includes genuinely 3D bulk and mixed-interface experiments (3D vectors, 250-particle mixed interface, 3D hydrostatic/evolution fixtures), so 3D applicability is assessed, not inferred from 1D.

| Case | Scope / key metrics | Thresholds (existing/proposed) | R0 control | R1 control | C1 candidate | C2 candidate |
|---|---|---|---|---|---|---|
| **A** uniform periodic 5³ bulk fine dx .02 / coarse dx .03 | density error vs rho0 max/rms/p95, P/B, cross-res diff/rho0, net force | existing density max≤0.02; proposed P/B≤0.25; cross≤1e-9; net force≤1e-12 | offset 0.9775%, P/B 0.07047, cross 2.3e-16, maxF 1.3e-15 | same 0.9775%, 0.07047, cross 2.3e-16 | same 0.9775%, 0.07047, cross 2.3e-16 | same 0.9775%, 0.07047, cross 2.3e-16 |
| **B** mixed interface ratios 1:2 & 1:4, both orientations, masks exclude free surfaces | interface density max/rms/p95; pressure/B; bulk mask separately; net F/L | proposed interface density max≤0.02, rms≤0.01, p95≤0.015; pressure max≤0.25B, rms≤0.15B, p95≤0.2B; net≤1e-12 | **FAIL** iface dens max .5128 rms .2588; P/B max 17.137 rms 7.163; bulk max .00978 | **FAIL** iface dens max .5128 rms .2588; P/B max 17.137; bulk .00978 | **FAIL** iface dens max .5128 rms .2591; P/B max 17.137 rms 7.164; bulk .00978 (C1 does not fix interface jump) | **REFUSED_ON_MIXED_SUPPORT** all 4 fixtures `MIXED_RESOLUTION_UNSUPPORTED`; uniform scope only |
| **C** translation/rotation/ordering invariance (mixed small / uniform small for C2) | max density/rho0, P/B, force rel, energy rel | proposed ≤1e-9 | 3.14e-15 | 2.94e-14 | 3.41e-15 | 3.95e-14 |
| **D** stationary mixed patch ratio 1:2 both orientations, 10 steps dt 2e-5 (physical 2e-4 s) | interface spurious accel max/rms; net F/L; evolution max speed | proposed spurious accel≤0.1 m/s²; evolution speed≤1e-3 m/s; net≤1e-12 | **FAIL** accel max ~218.2 m/s²; speed .0546 m/s; net F/L ~1e-15 | **FAIL** accel max ~215.4 m/s²; speed .0602 m/s; net F/L ~1e-14 | **FAIL** accel max ~229.3 m/s²; speed .0602 m/s; net F/L ~1e-15 | **REFUSED_ON_MIXED_SUPPORT** all fixtures |
| **E** free expansion + compressed uniform patch dt ladder [4e-4,2e-4,1e-4]; FD uniform/mixed | finest energy error, actual order p, momentum/angular; FD finest rel | existing free≤5e-6 J; proposed compressed≤5e-5 J, order≥1.8, FD≤1e-6, M/L≤1e-12 | **FAIL** free 1.332e-3 J; order ~0.002/negative; FD uniform .2676; FD mixed .7263 | free 1.157e-6 J p~2.000; comp 2.549e-6 J p~2.001; FD U 1.42e-8, M 2.02e-10 | same free/comp; FD U 1.42e-8, M 3.69e-11 (exact gradient) | uniform same; FD mixed **REFUSED**; uniform FD/energy pass |
| **F** controlled split/merge coarse dx .03 <-> 8 fine dx .015; mixed-neighbour merge check | exact M/P/L about origin; U delta; pressure jump; no forced merge | existing M/P/L≤1e-12; proposed accounting≤1e-12; compensation off | split/merge M/P/L 0,0,4.85e-19; delta_U ±0.171755 J; pressure jump ±20.591 Pa; compensation 0; mixed check not forced | same exact accounting | same exact accounting | split/merge OK exact accounting; mixed-neighbour merge **REFUSED** `MIXED_RESOLUTION_UNSUPPORTED`, forced_merge=false |
| **G** reduced hydrostatic penalty-wall 3³, 400 steps damping ledger | ledger rel residual, bottom/top P/rho, residual speed, mass | existing ledger≤0.01, bottomP>topP, bottomρ>topρ, speed≤0.5, mass≤1e-12 | **FAIL** ledger .03841; pressure trend inverted (96.9/-9.37); residual .115 | PASS ledger .00403; bottom P 119.12 > top -17.86; ρ 1007.8 > 998.7; speed .108 | PASS ledger .00403; bottom P 119.12 > top -17.86; speed .108 | PASS ledger .00403 (uniform patch allowed) |
| **H** local CFL mixed pair, compressed/uniform, dense cluster, high velocity/accel, work exhaustion+checkpoint continuation | local/maxH ratio, compressed ratio, dense ratio, mechanism/formula rel, refusal/continuation diff | existing local≤0.8, comp≤0.7; proposed dense≤0.7, formula≤1e-9, continuation≤1e-12 | local .577; comp .529; dense .278; mechanisms exact; continuation diff 0 | same | same | mixed local pair **REFUSED**; uniform comp .529, dense .278, mechanisms exact, continuation diff 0 |

Candidate quality gate (separate from research execution):
- **C1**: `FAIL` — uniform scope passes all uniform checks (energy/FD/split/G/CFL/invariance); fails mixed-scope B density/pressure and D spurious acceleration/evolution. Energy consistency is **not** mixed-resolution acceptance.
- **C2**: `PASS_UNIFORM_SCOPE_ONLY_MIXED_REFUSED` — all applicable uniform-scope checks pass; mixed B/D/FD-mixed/mixed-pair-CFL are explicit `MIXED_RESOLUTION_UNSUPPORTED` refusals. It is an engineering boundary policy, not a mixed-resolution solution.
- **CANDIDATE_ACCEPTANCE: NONE_ACCEPTED** (no candidate passes declared mixed-interface thresholds; no method combining; no self-accept).

## 4. Performance (separate correctness-reference cost, not production speed/FPS)

Brute-force Python mediator, one density+force evaluation median of 3 (raw values in Evidence; wall time varies with host):
- uniform periodic 5³ (125 particles): pair_visits 15500 (C2 policy check +15500=23250), work_units ~20375 (C2 28125), allocations 513 for R0/R1/C1/C2; wall ~40–55 ms.
- sparse 3³ (27 particles): pair_visits 702 (C2 1053), work 864 (C2 1215), allocations 121; wall ~1.7 ms.
- clustered periodic 5³ spacing .013: pair_visits 15500 (C2 23250), work 26000 (C2 33750), allocations 513; wall ~54–59 ms.
- No timing threshold for acceptance; brute force is a correctness reference only; no FPS or production performance claim.

## 5. Decision and safe uniform-patch policy reference

Result: **MIXED_RESOLUTION_SUPPORT = MIXED_RESOLUTION_UNSUPPORTED**; **PRODUCTION_INTEGRATION = NOT_STARTED_OFF**.

Safe uniform-patch policy reference (`SPF-SPH-UNIFORM-PATCH-POLICY-REFERENCE`, research only):
- **Allowed**: one fixed resolution (`H_i=2r_i`, `m=rho0 dx^3`, same kernel/EOS) within every interacting patch; noninteracting uniform patches at different resolutions may coexist only when every cross-resolution pair has distance `>= max(H_i,H_j)`.
- **Explicit refusal**: any overlapping different-resolution support pair refuses with `MIXED_RESOLUTION_UNSUPPORTED` before density/force/state publication; no partial state, no silent fallback, no forced merge.
- **Boundaries/caps**: patch boundary must not overlap different-resolution support; fixed support radius hard cap; no hidden change to physical caps, thresholds, mandatory physics or particle count; matter is not lost or disabled.
- **Dynamic transitions**: split/merge allowed only when source and destination states are each uniform-resolution; mass/linear momentum/angular momentum conserved to ≤1e-12; barotropic energy change and pressure jump measured and reported (split delta_U=-0.171755 J, pressure jump +20.591 Pa mean; merge inverse) with `compensation_J=0`; no invented ledger credit.
- **Limitations**: no in-place mixed interface/transition; resolution change needs gap or global uniform resolution; discrete pressure/energy jump of resolution change is nonzero discretization artifact; reference policy only, no production integration/C++ port/parity/owner acceptance. Uniform fallback does not disable mandatory physics and does not lose matter.

## 6. Statuses and next gate

- `RESEARCH_EXECUTED = PASS` (baseline A–J fixed tolerances + predeclared 3D corpus executed; deterministic replay exact).
- `CANDIDATE_ACCEPTANCE = NONE_ACCEPTED` (C1 FAIL mixed thresholds; C2 uniform scope only/refused mixed).
- `MIXED_RESOLUTION_SUPPORT = MIXED_RESOLUTION_UNSUPPORTED`.
- `PRODUCTION_INTEGRATION = NOT_STARTED_OFF`; production SPH stepping OFF; all SPH/REST/CFL/terrain/Chaos blockers preserved; known-red tests untouched.
- **Single proposed next engineering gate**: `SPF-SPH-UNIFORM-PATCH-POLICY-1` — bounded reference policy specification/tests for uniform local patches, explicit mixed-support refusal, boundaries/caps, dynamic split/merge transition accounting (no production integration).
- Report hashes/commit/version: spec hash in evidence; parent commit `68edae4ad49508b4877595a1544a983bade03a01`; this gate committed separately; `SPF-STATUS.md`/`SPF-NEXT.md` updated.

## 7. Для владельца (кратко)

1. Для игры выбран честный безопасный путь: смешивать разные разрешения SPH в одном взаимодействующем патче нельзя.
2. Кандидат C1 (симметричная поддержка) сохраняет энергию, но не проходит заявленные пороги плотности/давления на границе разрешений (до 51% плотности и 17B давления в 3D-тесте).
3. Кандидат C2 (одинаковое разрешение в патче) явно отказывает при перекрытии поддержек разных resolution и сохраняет M/P/L при split/merge.
4. Внедрение в production не начиналось; production SPH stepping остаётся OFF, все SPH/Terra blockers сохранены.
5. Ограничения: между разными разрешениями нужен зазор/непересечение поддержек либо глобально одно разрешение; скачок давления/энергии при смене разрешения измеряется, но не скрывается.
6. Следующий один инженерный гейт: оформить и проверить reference-политику uniform local patches (без production integration).
7. Независимой проверке Qwen/Codex подлежат: вывод силы C1, граничные маски/метрики и будущий C++ port/parity.
