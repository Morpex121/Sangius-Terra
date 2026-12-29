# SOURCE-MAP.md — происхождение и изменения

Пакет: `Game/docs/SMS-RD1-RD2-REMEDIATION-1/` в ветке
`terralab/sms-rd1-rd2-remediation-1`, base `cd4ef79000e6faf0c218873d0d374866a318cf06`
(RD-2 manifest), base content RD-2 `87a038b01454a0c0fd018088235ed67cfcc5816f`, RD-1
content `58eee1ced2e8e60ff0644593f9c0469d9caffc50` / manifest
`f9d4885e6f6010cd467822e34b68e040c920bd8d`. SPEC freeze commit:
`282c13455ddc12c3b4bc1999a26ce6583a88c900` (до экспериментов).

## Origin

- `src/structural_rd/*` — копия RD-2 `src/structural_rd` (content `87a038b0`), которая сама
  содержит RD-1 модули. Изменения только в:
  - `pd2.py`: `E_break_bond`; `run_traction2` — SPEC A_nominal=(Ly_nominal-y_tip)*t (не
    top-to-tip), topology через-crack stop (BFS связности left/right), strain_stop=0.035,
    `E_frac_cut`/`E_frac_secondary`, absolute drift/`E0_scale`; `run_tension2` — W_ext=0
    нормировка на E0, absolute residual, threshold_reached, nominal ligament.
  - `damage_fem.py`: `exact_epsc` (r=(-1+sqrt(12R-3))/2), legacy epsc/ratio metadata; три
    return-словаря дополнены epsc_* полями.
  - `adaptive.py`: `compact_history` (aggregate+sparse damage/plastic/broken+deterministic
    ID pattern), `compact=True` в `coarsen`, поддержка compact в `refine`/`invariants`/
    `n_members`/`ids`/`broken_ids`/`is_broken`; `observed_error_*` (post-hoc, не a priori
    bound; старые err_* сохранены как алиасы).
  - новые модули: `rem_b.py` (Gate B), `rem_c.py` (Gate C), `rem_d.py` (Gate D/E
    adaptation), `rem_hybrid.py` (Gate E hybrid executable checks), `rem_oracles.py`
    (independent lattice enumeration, state-based virial, FEM thermoelastic C4e),
    `rem_phase.py` (temporal 0D phase cycle solver).
  - без изменений: `__init__.py`, `catalog.py`, `contact.py`, `experiments.py`, `fem.py`,
    `fem_quad.py`, `hybrid.py`, `peridynamics.py`, `phase.py`, `rd2_experiments.py`
    (старые RD-1/RD-2 копии сохранены как origin; их уязвимости отмечены в closure).
- `tools/provenance.py` — новый Gate A hash audit (committed blobs, raw/LF, adversarial).
- `tools/reproduce_baseline.py` — новый: RD1/RD2 baseline в isolated temp worktree,
  deterministic vs timing diffs раздельно.
- `tools/run_all.py` — новый оркестратор Gate B–F, schema/NaN/status validation, summary из
  данных; пишет UTF-8 JSON/CSV/логи.
- `tools/run_mutations.py` — новый real-code mutation harness (isolated копии src).
- `tools/contracts_check.py` — новый read-only contract checker.
- `tools/gen_manifest.py` — новый canonical manifest generator.
- `tools/verify_manifest.py` — проверка manifest.json против worktree/LF/raw и ancestry.
- `tests/` — проверки встроены в rem_* модули/`run_mutations.py`; старые RD-1/RD-2 tests
  не изменялись (лежат в своих пакетах).
- `results/` — новые raw JSON/CSV/logs/plots (все текстовые новые UTF-8); `A_provenance.json`
  содержит committed blob raw/LF hashes; `A_baseline_reproduction.json` — baseline с
  раздельными deterministic/timing diffs; `B_physical.json`, `C_*.json`, `D_*.json`,
  `E_mutations.json`, `F_contracts.json`, `summary.json/csv`, `environment.json`.
- Документы: `SPEC.md` (frozen V1, отдельный commit), `REPORT.md`, `CODEX-HANDOFF.md`,
  `OPEN-BLOCKERS.json`, `FINDINGS-CLOSURE.json`, `RD3-IMPACT.md`, `SOURCE-MAP.md`,
  `manifest.json` (отдельный manifest commit поверх content; sha256 policy — committed blob
  raw для binary, canonical LF для text).
- Исходные RD-1/RD-2 пакеты, RD-3, central/Codex, production/config/assets/canon не
  изменялись; внешние worktrees WMS/ARS/WGS читались только read-only.

## Как воспроизвести (из каталога пакета)

```
python tools/provenance.py
python tools/reproduce_baseline.py      # ~5-6 min, isolated temp worktree
python tools/run_all.py                 # ~3 min CPU
python tools/run_mutations.py           # ~25 s, isolated copies
python tools/contracts_check.py
```

Окружение: Python 3.14.7, NumPy 2.5.2, SciPy 1.18.1, Matplotlib 3.11.2, psutil 7.2.2;
Windows 10, CPU-only; UE/UBT/Editor/Monolith/GPU/RHI/lease NOT_RUN.
