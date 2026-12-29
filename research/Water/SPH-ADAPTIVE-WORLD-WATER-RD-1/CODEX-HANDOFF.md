# CODEX-HANDOFF — SPH-ADAPTIVE-WORLD-WATER-RD-1

Status: **OFFLINE CPU-ONLY R&D PACKAGE COMPLETE (local evidence)**, independent review
`REVIEW_PENDING`; production SPH stepping `OFF`; production integration not performed;
no merge/push.

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1`
- Branch: `terralab/sph-adaptive-world-water-rd-1`
- Base: `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d`
- Package: `Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/`
- Only files under this package directory were added; production source/content/config
  untouched. Foreign worktrees (including locked `Game-UnifiedMatterCore` and
  `Game-CentralIntegration` with Codex Alpha14 uncommitted work) were read-only
  inventoried in `evidence/audit-current-state.json`.
- Exact package commit candidate SHA is recorded in `manifest.json`
  (`package_commit_candidate`) and `evidence/final-head.txt`; the final docs-only
  evidence commit (manifest + final-head) HEAD SHA is reported in the final handoff
  message because a commit cannot contain its own hash. All output file SHA-256 and
  git blob hashes are in `manifest.json`.

## Entry files

Read first: `REPORT.md` (RU owner summary), `SPEC.md` (frozen contract),
`SPEC-CHANGES.md` (post-freeze amendments, old values preserved),
`SPH-CURRENT-STATE.md` (audit A), `ADAPTIVE-WATER-CONTRACT-CANDIDATE.md` (F/D),
`OPEN-BLOCKERS.json`, `REPRODUCE.md`, `manifest.json`.

## Key statuses (details in evidence/)

- Gate B: B1/B3/B5/B6/B7/B8/B9/B10/B11 `PASS_SCOPED`; **B2 `FAIL`** (resting SPH bath
  vmax 11.45 cm/s, bottom p err 87.6%); **B4 `FAIL`** (SPH dam break front 2.91 vs
  11.89 cm, 75.5% error). These are existing-law SPH limits, not hidden.
- Gate C: C1–C6 `PASS_SCOPED` (C5 synthetic `NOT_SMS_FRACTURE`; swept thin wall
  0 tunnels vs naive 3).
- Gate D: D1–D8 `PASS_SCOPED` (D3 scope-note: quiescent zone roundtrip; dynamic
  active->rest during wave refused by design -> PARTIAL in `OPEN-BLOCKERS.json`).
- Gate E: E1–E6 `PASS_SCOPED`; E7 ice load `BLOCKED` (SMS).
- Gate F: F1–F5 `PASS_SCOPED` (mock persistence/ownership/tx/corrupt/stale);
  F6 WGS water shape `BLOCKED`; F7 WMS native persistence `NOT_RUN`.
- Gate G: tests 18/18, mutations 9/9 detected (3 repeats each); benchmarks in
  `BENCHMARKS.csv`; GPU/RHI and UE automation `NOT_RUN`.

## Decisions needed from owner

1. SPH model/CFL/REST bundle (preflight OPT-M2 + OPT-F1 + local CFL or diagnostics-only)
   and a fresh exclusive UE slot; production stepping stays OFF until then.
2. Single water property authority (fix `MakeWaterProfile` drift; CSV line 3400 pinned).
3. WGS water shape ratification (`awc.water.shape.v1` candidate) and WMS water provider /
   native persistence scope (do not silently expand copper-only v1; WMS fragment IDs
   untouched).
4. Later: ARS read-only AM visual port; SAR observe-only telemetry mapping; SMS ice
   load/contact contract or keep ice structural work BLOCKED.

## Integration order / rollback

Isolated basin -> two-way contact -> phase boundary -> adaptive flow -> WGS/WMS;
entry criteria and atomic rollback per step are in `ADAPTIVE-WATER-CONTRACT-CANDIDATE.md`
section 7. All future features must be default OFF and atomically revertible; never
roll WMS durable state over newer revision/tombstone.

## Rerun

See `REPRODUCE.md` (5 Python commands + copy of PHASE-TRANSFER-MATRIX.csv; no UE).
Expected: Gate B 9 PASS / 2 FAIL; C/D/E/F statuses above; tests 18/18, mutations 9/9.
