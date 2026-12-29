# CODEX-INTEGRATION-TASK — Ordered Integration Stages (handoff only)

**Gate:** `SPF-INTEGRATION-READINESS-1` (Pack 5-7 Gate C handoff)  
**Scope:** ordered future integration work. **No production enablement from this handoff.** Stages below are not authorized to run automatically; each requires explicit owner slot/decision. All external repos are read-only until separately authorized. No new physics pack is authorized after Gate C; feature scope is frozen.

For each stage: owner slot, required inputs, acceptance, negative controls, rollback, blockers. Run stages in order; stop on fundamental physics/cross-repo policy blockers; do not weaken tests/asserts; do not fabricate PASS.

## Stage 0 — Local Gate C candidate validation / independent review (current)

- **Owner slot:** independent fresh read-only reviewer (separate from Gate C executor); owner acceptance separate.
- **Inputs:** exact Gate C candidate commit SHA, `Integration/TerraLab/manifest.json`, `Evidence/spf-integration-readiness-1.json`, report `SPF-INTEGRATION-READINESS-1.md`.
- **Acceptance:** reviewer checks public API usable, capability claims honest, ownership boundaries, snapshot/replay semantics, reproducibility/archive, blockers, numerical/energy invariants, scope isolation; independent verdict recorded separately (never self-labeled independent).
- **Negative controls:** read archived copy twice; verify hashes; try unsupported operations refused; ensure no self-referential archive hash; verify preserved flags and read-only repos.
- **Rollback:** evidence-only closure commit if review finds bounded Gate C defect; no feature-scope expansion; if fundamental blocker, mark PARTIAL/BLOCKED with reproducer.
- **Blockers:** independent reviewer availability (`PENDING` until performed).

## Stage 1 — Clean consumer build from extracted archive / installed package

- **Owner slot:** local build environment; no UE/GPU slot needed.
- **Inputs:** extracted archive root (offline), CMake >=3.20, compatible MSVC C++17 toolchain, `Integration/TerraLab/consumer/`.
- **Acceptance:** archive extracted twice byte-identical; offline `spf_core` install Release/Debug; clean consumer directory configures/builds/links via `find_package(SangiusPhysicsCore CONFIG REQUIRED)` in Release and Debug; consumer runs with installed `share/spf/materials.csv`; 28/28 checks PASS; repeated output deterministic; no Python/CLI subprocess used on native path.
- **Negative controls:** remove catalog path -> init refuses; corrupt/truncated/unknown/oversized snapshot refused unchanged; negative terminal power refused unchanged; failed thermal sink rollback; stateless vs stateful separation; check no private includes.
- **Rollback:** discard build dirs/prefix; source tree unchanged; no commit to downstream repo.
- **Blockers:** none for local consumer; cross-toolchain binary compatibility not promised.

## Stage 2 — UE isolated adapter: units + Chaos inertia oracle

- **Owner slot:** explicit UE heavy/editor/PIE/RHI slot in isolated `SPF-UE-Lab`/test project; **never** attach SPF plugin to original Game worktree.
- **Inputs:** `Integration/TerraLab/UNIT-CONTRACT.md`, `API`/public headers, UE 5.8 isolated project, historical R1 evidence `Evidence/spf-ue-runtime-validation-1-runtime.json`.
- **Acceptance:** adapter compiles against public CMake/core headers or staged canonical Core without ABI duplication; explicit SI->UE conversions (cm, force, torque, inertia x10000, energy/power x10000, mass/temp same, angle convention verified); isolated UE oracle reads back full mass/COM/3x3 inertia tensor/principal axes/frame/sleep-wake; SPF vs UE tensor comparison within declared tolerances; public API consumer path exercised; no second motion solver for one body.
- **Negative controls:** wrong units/axes/principal frame rejected; mismatched inertia readback refuses publication (no fit/clamp); no live Game attach; feature flag off by default; verify UE R1 status not silently upgraded.
- **Rollback:** keep adapter/feature flag off; revert isolated adapter changes atomically; no production branch merge; owner slot released.
- **Blockers:** Chaos full inertia setter/readback mismatch open (requires oracle); owner slot; packaged/runtime/GPU telemetry not measured yet; `UE_SPEEDUP=NOT_MEASURED`.

## Stage 3 — SPF + AM ownership and physical state boundary

- **Owner slot:** SPF + AM/Game owner (separate authorization), no UE slot initially.
- **Inputs:** `Integration/TerraLab/STATE-OWNERSHIP.md`, `integration-boundaries.json`, `Evidence/spf-integration-readiness-1.json`, AM-SPH candidate handoff (read-only).
- **Acceptance:** single authority per body/mass/energy; SPF owns supported physical state/catalog; AM/Chaos owns live bodies/contacts; no second mass/energy source; `prepare/commit/abort` mapping for supported SPF models; explicit refusal for mixed resolution/unsupported transfer; catalog pin/authority resolution documented and owner-ratified if changed.
- **Negative controls:** attempt mixed-resolution interacting pair -> `MIXED_RESOLUTION_UNSUPPORTED` unchanged; attempt cut magnetic/electrical state transfer -> refused; verify production SPH remains OFF; verify ARS/LOD presentation does not mutate physical state.
- **Rollback:** feature flags default off; atomic SPF rollback; no physical state loss; revert adapter changes; no foreign repo write without grant.
- **Blockers:** AM-SPH candidate pending owner/UE rebaseline; material catalog authority NOT RESOLVED; production SPH OFF; mixed resolution unsupported; physical cutting law NOT_MODELED.

## Stage 4 — WMS snapshot/save/restart/rollback (durable persistence)

- **Owner slot:** WMS owner + Game/AM lifecycle owner; durable activation only after WMS blockers closed.
- **Inputs:** `SNAPSHOT-SCHEMA.md`, `STATE-OWNERSHIP.md`, WMS handoff (`Game-WMS-01C-R2/docs/WMS/WMS-INTEGRATION-READY-1/INTEGRATION_HANDOFF.md`), SPF `spf.state.v1` snapshot payloads.
- **Acceptance:** WMS durable envelope v1.1 wraps SPF physical snapshot payload; session/lease ordering `session.wms -> lock.wms`; capture/validate/stage/commit/receipt; eviction/cold restore preserves physical state + thermal cumulative heat + hysteresis history where supported; snapshot <=65536 bound; corrupt/oversized/unknown/migration refused no legacy fallback; durable idempotency owned by WMS because SPF journal is not restored across restart; single active physical authority per zone under cooperative participants.
- **Negative controls:** corrupt/missing snapshot refused (no fallback generation/zero state); stale revision/conflict; failed sink/commit rollback; simulated crash/restart with SPF journal empty -> replay protection relies on WMS receipt/idempotency; verify no silent energy loss/compensation; verify `OLD durable revision never auto-rolled back over newer`; cold restore different process.
- **Rollback:** keep WMS opt-in CVar/default OFF; no destructive reset of foreign work; no auto-rollback over newer durable revision; typed refusal/quarantine; revert adapter changes atomically.
- **Blockers:** WMS handoff blocked B1/C1/D1/D2/E1/F/PROV-1; independent review WMS_INTEGRATION_READY_BLOCKED_REVIEW; WMS contract ratified=false; real UE/UBT/runtime/crash tests NOT_RUN; water/SPH/REST/ice providers out of WMS v1 scope.

## Stage 5 — WGS materialization -> SPF material authority

- **Owner slot:** WGS + Terrain/Water + SPF/Game material authority owners.
- **Inputs:** WGS handoffs (`Game-WGS/.../WGS-INTEGRATION-READY-1/INTEGRATION_HANDOFF.md`, `WATER-SHAPE-CONTRACT-CANDIDATE.md`), `integration-boundaries.json`, pinned catalog hashes.
- **Acceptance:** offline/adapter flow validates plan -> WMS authority precheck -> SPF material resolution with exact catalog pin/row hash -> ARS/SAR advisory -> staging -> WMS commit; no production generation/apply until owner ratifies; mm->SI/UE conversion explicit; water body physical materialization blocked until shape/occupancy/temperature/material/energy contract ratified; exact-repeat no-op/edited/deleted/tombstone rules preserved.
- **Negative controls:** unknown/ambiguous material/unit refused; existing edited/tombstoned region refuses rematerialization; water disc-to-AABB lossy path refused `BLOCKED_SHAPE_CONTRACT`; WMS unavailable/corrupt/version mismatch fail closed; no partial WMS mutation; no actuator.
- **Rollback:** staging compensation abort; WMS commit refusal leaves WMS snapshot unchanged; post-commit cleanup warning documented (no silent live rollback); revert adapter changes; keep production disabled.
- **Blockers:** WGS water shape BLOCKED_SHAPE_CONTRACT; catalog authority NOT RESOLVED; WMS contract not ratified; runtime/UE NOT_RUN; ARS/SAR contracts pending.

## Stage 6 — SAR/ARS/LOD advisory integration

- **Owner slot:** SAR owner decision + ARS/LOD owners; no actuator grant.
- **Inputs:** `SAR-ADAPTER-PROPOSAL.md`, `cost-budget.json`, `Integration/SAR/spf-sar-normative-decision-register-2.json`, ARS/LOD available handoffs.
- **Acceptance:** advisory budget metadata only (no SAR schema/v2.2/new pin/actuator); 10 owner decisions resolved by owner before any SAR normative publication; ARS/LOD presentation changes do not mutate physical state; LOD cross-system contract either owner-ratified or left UNKNOWN/NOT_VERIFIED; no distance-only culling; no dropping stored energy; expensive workloads budgeted/deferred not approximated.
- **Negative controls:** any actuator request refused; SAR_SCHEMA_MATCH remains false until separately resolved; representation/LOD change leaves physical state hash unchanged; budget overflow refusal/defer typed; target laptop FPS not claimed.
- **Rollback:** advisory only; no mutation; feature flags off; revert adapter changes atomically.
- **Blockers:** 10 SAR decisions unresolved; ARS contract not ratified; LOD contract not found; no runtime integration.

## Stage 7 — Actual UE runtime and packaged acceptance

- **Owner slot:** explicit UE heavy/editor/PIE/D3D12/packaged acceptance slot in isolated test project; owner allocation recorded.
- **Inputs:** Stage 2 adapter + isolated UE project + canonical Core staging + `INTEGRATION-TEST-PLAN.md` + UE R1 prep/spec.
- **Acceptance:** real UE build (editor/game if granted), scoped automation, PIE/RHI/windowed run with visible objects/screenshots if claimed, readbacks for state/mass/energy/inertia, packaged build/acceptance, performance measured separately from Python/native with method/labels; `UE_SPEEDUP` only if actually measured; update only with real evidence, never fabricated.
- **Negative controls:** unit/orientation/inertia mismatch refusal; corrupt state rollback; feature flag off baseline; no production Game attach; existing R1 PARTIAL status preserved unless exact evidence supports upgrade.
- **Rollback:** disable adapter/feature, revert isolated changes, release slot; no merge/push/production enablement from this handoff.
- **Blockers:** owner slot; Chaos inertia oracle; packaged runtime/GPU telemetry not yet measured; UE R1 PARTIAL; UE_CORE_RUNTIME_VERIFIED_SCOPED not awarded.

## Stop condition

After Gate C, stop. Feature scope is frozen. Do not start another physics gate, production integration, or SAR publication automatically. Independent review status remains `PENDING` until a fresh reviewer records a separate verdict against the exact commit SHA.
