# CHARACTER-PHYSICS-RD-1 — integration handoff

Status: **offline R&D complete; production integration NOT_APPROVED / NOT_IMPLEMENTED**.
Owner-facing Russian report: `REPORT.md`. Machine-readable: `SPEC.json`,
`ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`, `manifest.json`.

## 1. Scope / exclusions

- In scope: primary-source evidence (Gate A), frozen spec (Gate B), offline CPU experiments
  (Gate C), read-only architecture mapping (Gate D), handoff package (Gate E).
- Out of scope / not claimed: production `Source`/`Config`/`Content`/`Build.cs`/`.uproject`
  changes, UE/UBT/Editor/RHI/Monolith/GPU execution, merge/push, production acceptance,
  stamina/parry gating design, reconstruction of closed-game internals.
- Base: `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d`; branch
  `terralab/character-physics-rd-1`; worktree `C:/Users/Hasee/Desktop/projekt/Game-CharacterPhysics-RD-1`.
- Only `Game/docs/CHARACTER-PHYSICS-RD-1/` changed on this branch. No production file touched.

## 2. Files

- Docs: `00-PREFLIGHT.md`, `GATE-A.md`, `GATE-B.md`, `GATE-C.md`, `GATE-D.md`, `REPORT.md`,
  `SOURCE_MAP.md`, `LICENSE_MATRIX.md`, `INTEGRATION_HANDOFF.md`, `SPEC.json`,
  `SPEC_CHANGELOG.md`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`, `manifest.json`.
- Code/scripts: `tools/cp_model.py`, `tools/run_experiments.py`, `tools/gen_manifest.py`,
  `tools/verify_manifest.py`, `scripts/run_all.py`.
- Tests: `tests/test_invariants.py` (17 tests).
- Raw evidence: `raw/results.json`, `raw/unittest.log`, `raw/environment.json`,
  `raw/run_all.log` (ephemeral log excluded from manifest).

## 3. Reproduction (offline CPU, no UE lease)

From `Game/docs/CHARACTER-PHYSICS-RD-1/`:

```powershell
# Frozen evidence (overwrites raw/results.json; manifest must be regenerated afterwards)
python -B scripts/run_all.py --freeze
# Safe reproduction without touching frozen raw results:
python -B scripts/run_all.py
# Verify frozen manifest hashes (sha256 + git blob sha1 + size):
python -B tools/verify_manifest.py
```

`scripts/run_all.py` logs every command/exit code to `raw/run_all.log`; exit 0 only when all
scenarios, unit tests, and manifest verification pass. `raw/results.json` contains environment,
spec sha256, every metric/criterion, timings, state hashes and seeds. Exit codes: experiments
0, unittest 0, manifest verify 0 at candidate freeze.

## 4. Key offline results

- All 11 scenarios / 77 frozen criteria PASS; 17/17 unit tests OK; 10/10 negative mutations
  detected. See `GATE-C.md` and `raw/results.json` for values.
- Cost (offline CPython, not UE): individual per-step p50 `0.0048 / 0.0699 / 0.2199 ms` for
  `1 / 10 / 50` characters (8-link chain, 300 steps, 7 repeats = 2100 samples/N); scaling exponent
  `0.978`; peak traced memory `4.2 / 17.2 / 97.8 KB`. GPU/UE budget NOT_RUN.
- Recommendation: hybrid `H` (authoritative reduced-order physics + PD/impedance actuators +
  contacts/ledger; Control Rig/IK Rig/AnimBP visual pose only). See `GATE-D.md`.

## 5. Minimal integration order (only after owner decision + UE lease)

1. Owner reviews `GATE-D.md` adapters and chooses body-count/LOD (`WorldRules::ActiveBodyBudget=350`);
   resolve `OPEN_BLOCKERS.json` items.
2. Add default-OFF advisory telemetry first: read-only physics features for
   `UCreatureBehaviorComponent` and cost counters to `USimLoadGovernorSubsystem`.
3. Prototype visual-only Control Rig/IK Rig/AnimBP pose consumer fed by a snapshot adapter; no
   gameplay authority.
4. Prototype anim→physics handoff on existing `APlayerCharacter`/`URuneParkour` with velocity
   copy (S6); validate under a real UE automation/RHI test slot (NOT_RUN now).
5. Only if UE validation passes, consider replacing `USwordComponent` sweep-only damage with
   contact-event + impulse ledger adapter; keep fallback. Never weaken existing gates/contracts.
6. Rollback: remove/disable adapter flag; baseline movement/parkour/sword path remains; no data
   migration/schema change required.

## 6. Boundaries that must not be violated

- No new global system: character physics state stays owned by character/pawn; budget telemetry
  reuses `USimLoadGovernorSubsystem`; contacts owned by Chaos in production.
- SI inside, cm at UE boundary via `PhysicalUnits.h`; do not silently conflate UE `-980 cm/s²`
  or `GravityScale=1.6` with `StandardGravity=9.81`.
- Dash/double jump: preserve two dashes and double jump; no stamina gating added; every magic
  impulse/energy is an explicit recorded source.
- SMS/SPF/WMS: only proposed events; no existing character provider/API claimed; no durable
  state/tombstone changes; WMS copper-only scope untouched.
- No production acceptance from offline tests.

## 7. Open blockers

See `OPEN_BLOCKERS.json`. Highest priority: UE/GPU runtime validation not run (no lease),
independent read-only review status, character/SMS/SPF/WMS providers absent, full-body LOD vs
350 active body budget, reduced-order model limits (not full humanoid; recovery projection
caveat).
