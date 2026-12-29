# REPORT.md — SMS-RD1-RD2-REMEDIATION-1

**Статус: REMEDIATION_CANDIDATE_LOCAL · REVIEW_PENDING · UE/GPU/RHI NOT_RUN.**
Base: RD-2 manifest `cd4ef79000e6faf0c218873d0d374866a318cf06` (content
`87a038b01454a0c0fd018088235ed67cfcc5816f`), RD-1 content
`58eee1ced2e8e60ff0644593f9c0469d9caffc50`, manifest
`f9d4885e6f6010cd467822e34b68e040c920bd8d`. Ветка `terralab/sms-rd1-rd2-remediation-1`.
SPEC freeze commit: `282c13455ddc12c3b4bc1999a26ce6583a88c900` (до экспериментов; V1
не менялся). Final content SHA и manifest commit SHA указаны в manifest.json (поле
`final_sha_content`) и во внешнем финальном handoff; manifest не содержит собственный SHA.
CPU-only Python 3.14.7/NumPy 2.5.2/SciPy 1.18.1/Matplotlib 3.11.2/psutil 7.2.2, seed 20261219.
Исходные RD-1/RD-2/RD-3/central/production/конфиги/ассеты/канон не изменялись; RD-3 не
редактировался и не принимался. Independent review не выдавался — `REVIEW_PENDING`.

## 0. Итог по гейтам

| Гейт | Статус | Итог |
|---|---|---|
| A provenance + baseline | **PASS_SCOPED** | canonical raw/LF hashes, adversarial OK; baseline det diffs 0/0; timing diffs отдельно |
| B физика разрушения | **FAIL** | PD primary NOT_REACHED (through-crack не достигнут на strain 0.035); FEM exact eps_c всё ещё FAIL; old FAIL сохранён |
| C границы/термомеханика | **FAIL** | state-based affine FAIL сохранён; velocity ledger NOT_REACHED; load sweep PASS_SCOPED; C4e stress MEASURED; phase temporal PASS |
| D adaptation/hybrid | **PARTIAL** | adaptation PASS (compact/serialization/all invariants), E1 static+reflection PASS, E4 PASS; ghost dynamic BLOCKED |
| E test discipline | **PARTIAL** | 9/9 real-code mutations CAUGHT, computed verdicts; E2 crack crossing BLOCKED |
| F contracts/docs | **PARTIAL** | contracts PASS_SCOPED, corrections/UTF-8 new logs; F3 AM/SPH BLOCKED |
| G RD3/closure | **INFO/REVIEW_PENDING** | RD3 impact only, не редактирован/не принят; closure 28 entries; independent review pending |

## 1. Gate A — provenance (HIGH-01 / R01)

`tools/provenance.py` по committed git blobs: RD-1 raw manifest matches **22/69**, canonical LF
**15/62 text**, original worktree **69/69**; RD-2 raw **27/75**, LF **19/67 text**, original
worktree **75/75** (binary PNG + UTF-16LE run_log raw-only; `fem.py` mixed EOL отдельно,
semantic fallback больше не PASS). Adversarial checks: clean LF PASS, clean CRLF normalized
PASS, one-byte corruption MISMATCH, missing MISSING, wrong SHA WRONG_SHA, binary corruption
MISMATCH. `tools/reproduce_baseline.py` в isolated temp worktree: RD1/RD2 `run_all`/
`test_oracles`/`test_rd2` exit 0; deterministic diffs **0/0**, timing diffs **127/83**
(отдельно); mutations match; `A_baseline_reproduction.status=PASS`. Новый manifest хранит
`bytes_raw/sha256_raw` + `bytes_lf/sha256_lf` для текста и `binary`/`raw only`; manifest
commit отдельный от content commit.

## 2. Gate B — физика разрушения (HIGH-02/03/07, R02/R03/R07)

**PD (R02):** A_nominal теперь SPEC `(Ly_nominal - y_tip)*t = 0.15 м²` для всех primary dx;
фактическая геометрия печатается отдельно. Пересчёт аудитора из RD-2 `E_frac_J`:
**559.83 / 472.79 / 467.84 кДж/м²**, spread **18.39%**, mean dev **+66.7%** (старые
660.6/539.5/485.8, 31.1%, +87% получались из top-to-tip площади, разной для dx).
Новый `run_traction2`: topology через-трещины (left/right connectivity BFS), strain_stop
0.035, `E_frac_cut` (final separating cut) отдельно от `E_frac_secondary`/`E_frac_total`;
drift absolute + E0-normalized. Primary R при strain-лимите: through-crack **не достигнут**
во всех R/H/T/S/O (`stop_reason=strain_limit`, primary status **NOT_REACHED**);
G_f_total (secondary budget, не «одна трещина») **500.4 / 450.0 / 443.0 кДж/м²**, spread
12.4%, mean +54.8%; cut=0 для R. H/T/S/O и uncorrected сохранены в `results/B_physical.json`.
Gate B objective **FAIL** (FEM FAIL; PD NOT_REACHED) — не переименован в PASS.

**FEM (R03):** выведен точный `eps_c = e0*(-1+sqrt(12R-3))/2`, `R=2*l_ch/h` (`exact_epsc`);
старый intrinsic multiplier `(r²+r+1)/(3r)` воспроизведён: **1.0101 / 1.1625 / 1.4371** для
h=.05/.03/.02; одноэлементный интеграл даёт 1.0 для нового `eps_c` и те же legacy-факторы
для старого; unloading/reloading/irreversibility на actual `DamageFEM._update_damage`
пройдены; old 461.0/496.2/524.2 сохранены в historical raw (RD-2 не тронут). Новый ряд:
h=.05/.03/.02 → **457.9 / 440.1 / 399.2 кДж/м²**, spread **13.59%**, mean dev **+44.1%**,
peak 213.9/189.9/135.0 МПа, drift ~1.6e-3/1.2e-3/1.2e-3; orientation `\` =440.1 (совпал),
mixed=363.6; status **FAIL** (цель ≤10% не достигнута; остаток — измеренный факторный
residual, не объясняется исключительно process zone).

**Independent lattice oracle (R07):** `lattice_crossing_oracle` перечисляет undirected
связи, пересекающие отрезок, в strip/KD-tree при 24 golden-ratio shifts и 0/45/90° (каждая
связь один раз); max per-angle rel_diff vs analytic **6.8e-4**; старый `vals.append(Gval)` в
RD-2 сохранён в historical, новый не использует ту же формулу; sensitivity area/double-count
проверяется мутациями A_nominal/M? (см. Gate E).

## 3. Gate C — границы/термомеханика (HIGH-04/05/06, R04/R05/R06)

- **Velocity ledger:** W_ext=0 нормируется на E0, absolute residual выводится. Повтор:
  `K0=7235.858754969931 J`, `U0=0`, `drift=-0.03775326354343633 J`, `rel_to_E0=5.2175e-6`,
  `steps=30000`, `broken=0`, `max_strain=0.00232069 < s_break=0.02` → status **NOT_REACHED**,
  не instability; legacy denominator artifact сохранён как поле.
- **Load sweep/no-hole:** hole 200/300/350 МПа: first5 у полости **True/True/True**
  (dist 0.0073–0.0167 м), broken 686/872/1387, drift_abs 15.1/22.6/46.2 J; no-hole
  300MPa=**0** breaks, 350MPa=**36** breaks (контрпример воспроизведён); geom 0.4×0.4 dx=.02
  hole 300MPa first5 у полости True (831 breaks); rot30 300MPa **0** breaks (NOT_REACHED
  scope). PASS помечен `PASS_SCOPED`, не универсальный.
- **State-based:** affine patch `u_err=0.1467865`, local sxx/Eeps=0.94761, own virial
  sxx/Eeps=**0.944512**, force balance free nodes 2.3e-10, rigid motion 5.4e-13, total
  internal force 1.4e-15; status **FAIL** сохранён; E_eff .985 больше не единственное число.
- **C4e:** temperature back=293.1500089 K, erfc L2 PASS; независимый FEM thermoelastic solve
  (uy=uz=0 all nodes, ux free except origin, sigma_xx free) даёт first-element syy=-238.06 МПа
  vs oracle -237.66 МПа (rel **0.00170**), surface extrap -240.87 vs -240.30 МПа (rel
  **0.00239**); stress status **MEASURED**, не self-comparison. Historical RD1 C4e raw не тронут.
- **C4d:** только volume-mean; историческая заметка обновлена: 49.3% V1 pointwise error
  (не 0.08). **F2:** temporal 0D cycle solver 50 циклов: H0=H_final=1,440,000 J, max cycle
  error 0, plateau violations 0, Q_signed 0, Q_abs 76,000,000 J, latent 400,000 J/cycle,
  mass 2 kg, momentum 6; map-conservation отдельно error 0; status PASS (0-D synthetic only).

## 4. Gate D — adaptation/hybrid (MED-02/MED-05, R10)

- **Adaptation:** baseline hidden full history воспроизведён: 64 retained members, 20
  FineElement objects in coarse segment, resident full 72,228 B vs compact 64,393 B (peak
  102,880 vs 96,029 B; historical audit reference ~97.7 KB vs ~80.3 KB; new dataclass adds
  small overhead). Compact mode: 0 FineElement in coarse; 3 seeds/heterogeneous damage/plastic
  invariants equal; observed errors (not bounds): pos 0.0342/0.0153/0.0149 м, vel
  1.225/1.268/1.573 м/с, temp 61.5/68.6/44.4 K; crack coarsen-across-broken refused, broken ID
  preserved; 50 cycles max diff mass 0, H 2.5e-16, damage 0, plastic 0, strength 0, k_eff 0,
  COM 2.2e-16, p 9.9e-16, L 8.9e-16; auto-refine compact = fine (load 650 Н, E0037, 1.875 м,
  refines=1); external storage pickle mock readback invariants OK; serialized compact/full
  ratios N=64/256/1024 = 0.536/0.184/0.0505 (exact sparse IDs/history remain O(N) in worst
  case; no lossless arbitrary microstate promise). Verdict includes mass/COM/p/L/H/damage/
  plastic/strength/k_eff/IDs/lineage/topology/no-healing/reload/auto-refine/storage/crack.
- **Hybrid E1:** uniform force rel_err 1.31e-14, stress analytic 1.16e-16, reactions
  -25/+25 N sum 1.11e-14, energy rel 1.41e-14, interface u rel 0, interface mass 0.0075 kg,
  total mass 0.3 kg rel 1.85e-16; reflection after right free boundary: hybrid T .9021→.2222,
  fine 1.0002→.0994; final energy drift hybrid 8.87e-5/fine 3.59e-5, momentum ~3e-16
  (mid-run max drift fine 4.69e-4 reported); E4 executable passes baseline, rejects
  interface double count; E2 crack crossing **BLOCKED**. Ghost dynamic **BLOCKED**.

## 5. Gate E — дисциплина тестов (MED-01/MED-04, R08/R09)

`tools/run_all.py` вычисляет PASS/FAIL/NOT_REACHED/PASS_SCOPED/MEASURED/INFO из данных,
валидирует status/NaN/конечность/schema, summary из данных; нет PASS без criterion. Mutation
harness в isolated copies реального src: **9/9 CAUGHT** (A_nominal 0.15→0.1271; s_c
G_theory 300→1200 кДж; FEM epsc ratio 1→1.010/1.163/1.437; SRI 6→7 zero modes; D2
loading 872/near→1407/false; adaptive compact objects 0→20; hardcoded verdict FAIL→PASS
пойман measured oracle; missing plastic PASS→FAIL; double-count pass→false). Baseline все
pass, changed_path_executed все true; uncovered gates перечислены в E_mutations.json.
M6-M12 old RD2 tests не удалялись.

## 6. Gate F — контракты/документация (MED-06, R11/R12)

Read-only `contracts_check.py` PASS_SCOPED: SAR current MEMORY/MB only, step_ms/time/work
unsupported proposal, observe-only/actuator NONE/SCHEMA_MATCH=false; WMS TT5 Copper
(GAME_COPPER_BODY_ZONE/TT5_Copper), structural/water provider absent; SPF laws, AM local
solver/phase; PROPERTY_SOURCE_SPLIT open; ARS render-only/default OFF/NoCollision, existing
ars.static/mutable.snapshot.v1 separated from proposed ars.structural.snapshot.v1; WGS existing
stable ID `wgs:<namespace>:<region_id>:<layer>:<kind>:<stable_key>` separate from proposed
structural recipe/bond IDs; observed heads 2026-12-20: ARS `f7a0f5334cdf...`, WMS
`d46865db81fd...`, WGS `4da50c0d1ef1...`. Никаких новых ratified contracts не утверждено.
Исправлены N=343 vs dof=686 (PD benchmark N=343, dof=686), near-incompressible reaction
errors 1.389e-7 full / 2.492e-7 SRI (не ≤1e-8), C4d V1 note 49.3%, placeholder PD 725→?
удалён; accuracy units разделены (beam relative error vs G_f energy); новые логи UTF-8;
V1–V5 exploratory raw не фабриковались.

## 7. Gate G — RD3 impact/closure/final

`RD3-IMPACT.md`: observed RD-3 head `51b708d01fa02fc25f1c6ddbb5b1da6b23342b49`; RD-3 не
редактирован/не принят; копии old pd2/damage_fem/adaptive/experiments/rd2_experiments и
hardcoded PASS/SAR wording/UTF-16LE logs помечены AFFECTED; свои PF/SB-PD проверки требуют
повторной проверки at exact RD-3 SHA. `FINDINGS-CLOSURE.json`: 28 entries (HIGH-01..07,
MED-01..06, LOW-01..03, R01..R12) со статусами FIXED_VERIFIED_LOCAL/ACKNOWLEDGED_SCOPE/
BLOCKED/OPEN и raw evidence. Physical Gate B FAIL сохранён; новых green-замен нет.

## 8. NOT_RUN / ограничения

UE/UBT/Editor/Monolith/GPU/RHI/lease **NOT_RUN**; external contracts read-only; RD-3 не
принят; RD-1/RD-2 manifests/raw не изменены (историческая EOL-зависимость остаётся в
исходных пакетах); independent review of this remediation **REVIEW_PENDING**.
