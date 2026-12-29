# Resource Budget Guide

SAR treats resource axes separately: `cpu_game`, `cpu_workers`, `render`, `gpu`, `ram`, `vram`, `io`.
Never add CPU/GPU ms into one scalar and never treat all cores/VRAM as interchangeable.

- `BudgetEnvelope` defines per-resource soft targets, hard caps, reserves, target frame period, user quality min/max range, device profile and protected obligations.
- `ResourceSnapshot` missing/invalid metrics are **UNKNOWN**, never zero. Invalid = NaN/Inf/negative/absurd units; reordered timestamps and duplicate sequences are rejected; stale age holds and disables upgrades.
- Profiles:
  - `terralab_33ms`: historical TerraLab 33.3 ms p95 target, historical caps kept read-only; RTX 3060 Laptop class.
  - `standalone_60fps`: extra standalone 16.67 ms profile, NOT a new game acceptance.
  - `standalone_33ms`: same envelope numbers as TerraLab, labelled standalone.
- Reserve is mandatory. User quality floors/ceilings are hard constraints.
- VRAM: budget can shrink below nominal 6 GB (DXGI-like). `PENDING` release ACKs free 0 MB; only non-duplicate `APPLIED` ACKs credit once.
- VFX pool full is a separate visual/count constraint; never escalates physical SPH caps.
- Physical caps (grains, bodies, support) are owned by SPF/Unreal; SAR only observes pressure indicators and never mutates them.

Trace figures are synthetic-model results, not game FPS. See `Trace` assumptions in `Data/Traces/INDEX.json`.
