# AM-SPH-INTEGRATION-PREFLIGHT-1 — handoff to Codex

Status: **`BLOCKED_WITH_REPRODUCER`** (preflight package complete; production integration and
production SPH stepping are NOT approved; steering flag `production_sph_stepping=OFF`).
Owner-facing Russian summary: `REPORT.md`. Machine-readable manifest: `manifest.json`.

## 1. v1 scope / exclusions

- **In scope (this package only):** offline audit (Gate A), minimal reproducible offline scenes
  (Gate B), localized blockers + options/cost map (Gate C), read-only integration dependency map
  (Gate D), handoff docs/tools/evidence under `Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/`.
- **Exclusions (do not claim/activate from this package):** production SPH stepping, physics/EOS/
  integrator/CFL/REST/tolerance changes, mixed-resolution solution, terrain/Chaos contact fix,
  WMS water provider implementation, ARS/SAR runtime bridge, actuator grants, merge/push,
  production code edits, fresh UE/UBT/RHI/Monolith execution (LEASE_BLOCKED).
- **Base / branch / worktree:** `master` @ `9058f15d63cf09731f010c7a13bc63494ad06069` in
  `C:/Users/Hasee/Desktop/projekt/Game`. Gate commits: preflight `f9c47970`, A `2b4cd78d`,
  B `3b643a86`, C `43c53c96`, D `d2889a9b`, log normalization `659228ea`; reviewed candidate
  `61efe2dd`; final docs-only evidence commit SHA is reported in the handoff message (a commit cannot
  embed its own hash). Only our docs directory changed; foreign dirty paths were left untouched.

## 2. Changed files map (docs-only)

- `00-PREFLIGHT.md`, `GATE-A.md`, `GATE-B.md`, `GATE-C.md`, `GATE-D.md`, `REPORT.md`,
  `INTEGRATION_HANDOFF.md`, `DEPENDENCY-MAP.json`, `manifest.json`.
- `tools/`: `offline_sph_model.py` (float32-field mirror, OFFLINE_MODEL_ONLY), `gate_a_audit.py`,
  `gate_b_scenarios.py`, `gate_c_reproducers.py`, `gate_d_pins.py`.
- `evidence/`: `gate-a-audit.json`, `gate-b-scenarios.json`, `gate-b-column-trace.csv`,
  `gate-b-run.log`, `gate-c-reproducers.json`, `gate-d-pins.json`, `gate-d-pins-run.log`,
  `spf-pin-tests.log`, plus independent-review evidence from the final evidence commit.
- No production file changed (`git diff --stat 9058f15d..HEAD -- Game/Source` is empty).

## 3. Minimal API usage (existing symbols only; PREFLIGHT/TEST_ONLY example)

```cpp
// Existing Game API — NOT a production stepping approval.
// One FCore per world is owned by URuneShallowWaterSubsystem; production stepping is OFF.
WaterSph::FCore& Core = URuneShallowWaterSubsystem::Get(World)->SphCore();

// Lake REST body (single owner; lake bounds/temperature come from CSV/catalog + MaterialState):
WaterSph::FVolume V = StTerrain::MakeLakeVolume(Lake); // unchanged production helper
Core.Params.RestDensityKgM3 = V.DensityKgM3;
Core.SetVolume(V);
Core.SetBoundary(V.Bounds);

// Wake only through the existing thresholded path (body speed >= WakeBodySpeedCmS):
// int32 Grains = StTerrain::WakeLakePatchFromBody(*Bridge, PosCm, SpeedCmS, MaxGrains, RadiusCm);

// Phase transaction (existing): DrainSphOnFreeze / UndrainSphOnThaw mirror external
// MaterialState Solid/Liquid; latent is +m*350016 J on freeze, -m*350016 J on thaw.
```

Pure-core test-only usage: `WaterSph::FCore C; C.AddLatticeGrain(Pos, Vel, Dx, ETier::LocalActive);
C.SetBoundary(Box); C.SetVolume(V); C.Step(Dt, Seed);` — `Step/StepForces/StepSleep` are diagnostic
only; `bProbeWorldStep` is a `WITH_DEV_AUTOMATION_TESTS` opt-in default false.

## 4. Offline runbook (safe now, no UE slot)

```powershell
python -B Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/tools/gate_a_audit.py --out Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/evidence/gate-a-audit.json
python -B Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/tools/gate_b_scenarios.py --outdir Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/evidence
python -B Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/tools/gate_c_reproducers.py --out Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/evidence/gate-c-reproducers.json
python -B Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/tools/gate_d_pins.py --out Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/evidence/gate-d-pins.json
```
Observed results at base: A exit 0, 10/10 checks; B exit 0, 9 scenarios/all offline assertions;
C exit 0 (R1–R5 values); D exit 0 (pins/properties). SPF committed archive test ran 24/24 OK
(`evidence/spf-pin-tests.log`); SPF `IntegrationAuditTests` excluded (needs compiled spf-core.exe).
Expected outputs/values are in the committed evidence JSON; compare after rerun.

## 5. Integration smoke test (not yet approved; run only under owner slot)

1. **Offline first:** run the four commands above and hash-compare evidence; confirm no production
   source diff and clean worktree except foreign baseline.
2. **UE slot:** build `GameEditor Development Win64` via `tools/ue/build_ue.ps1` only when no
   foreign UnrealEditor/UBT/cl/MSBuild conflict; run exact automation names (no wildcard):
   `Game.Water.Production.WorldTick`, `.FrameCost`, `.MovingFreeze`; `Game.Water.Energy.PhaseBalance`,
   `.Admission`, `.RestResidual`; `Game.Water.SphNeighbor.*` (8 names in SPH-NEIGHBOR-2.md);
   `Game.Water.PressureForm.*` (12 names in SPH-PRESSURE-FORM-1.md);
   `Game.Water.PressureSI.Scenarios`, `.TickCost`; `Game.Water.Pending.*` (9 names in
   PENDING-PROGRESS-1.md); `Game.Water.RestThermal.*`; `Game.Water.Coupling*`;
   `Game.Terrain.LakeVolumeMass`, `.LakeWakeLocalPatch`, `.LakeBodyLedger`, `.LabRuneLake`;
   known-red baseline `Game.Terrain.LakeSleepReturnsMass`, `Game.Water.SphLedgerThawLatticeStep`,
   `Game.Water.SphSleepFullPath`.
3. Compare to documented evidence: SPH-PRESSURE-SI-1 blocked 75/79 + 13/13 repeat; three REST tests
   known-red; production stepping OFF. Treat any new red as regression; do not weaken asserts.
4. **Runtime smoke candidate (only after owner decision):** lake wake 32 grains → 12 fixed clock
   ticks → Isa freeze (moving patch preserved, not zeroed) → Fehu thaw; check latent ±89604.100256 J
   for 32×0.008 kg patch and whole-lake residual ~4.19e6 J limit; verify mass = Volume.MassKg +
   active; verify `FrozenCells` never double-counted; verify ARS visual invalidation/SAR proposals
   remain read-only and `actuator_grant=NONE_IN_THIS_GATE`.

## 6. Known blockers / decisions / flags

Blockers: SPH-B1 mixed-resolution discretization; SPH-B2 CFL under-resolution (HMax/N once);
SPH-B3 REST non-termination after D2 fix; SPH-B4 R0 common-H force power defect; SPH-B5 merge/split
Uc jump; PROPERTY_SOURCE_SPLIT (MakeWaterProfile vs CSV); WMS water provider absent/quiescence;
ARS AM contract unavailable/uncommitted; SAR AM adapter absent/schema mismatch; LEASE_BLOCKED.
Flags: `production_sph_stepping=OFF`, `SAR_SCHEMA_MATCH=false`, `runtime_integration=false`,
`actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`,
`ARS_AM_RUNTIME_INTEGRATION=false`, `WMS_INTEGRATION_READY_BLOCKED`,
`SPH-PRESSURE-SI-1=BLOCKED`, `AM-03B=BLOCKED`. Owner decisions: see `REPORT.md` §"Какие решения
нужны владельцу" and `GATE-C.md` options table (`OPT-M2`, `OPT-F1`, `OPT-C1/C2`, `OPT-R1..R4`,
`OPT-T1`).

## 7. Integration order / rollback

Order: (0) owner SPH bundle decision (C2 uniform-patch policy + C1 force + local CFL vs
diagnostics-only); (1) property authority diff in Materials; (2) WMS water provider
schema/quiescence; (3) ARS read-only visual port; (4) SAR read-only telemetry/budget mapping;
(5) exclusive UE slot + full UE evidence; (6) fresh independent review of exact final SHA.
Rollback: this package is docs-only under its own directory — revert that directory to return to
base `9058f15d`; never alter foreign branches/worktrees; future features must be default OFF and
atomically revertible; never roll back WMS durable state over newer revision or resurrect tombstone.

## 8. Review verdict

Reviewed candidate `61efe2dd`: independent read-only session verdict
`INDEPENDENT_REVIEW_ACCEPT_WITH_NOTES`; record and resolution of notes are in
`evidence/independent-review.md` and `manifest.json`. This is not owner acceptance; no
self-acceptance. Final docs-only evidence commit is HEAD after candidate `61efe2dd`.
