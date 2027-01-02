# CONTRACTS — IMP2-02B (agent B: physics)

## Ownership (unchanged from 01B)
- B: Materials/MaterialConductivityContract.h, Materials/MaterialHeatDebitContract.h,
  Materials/MaterialProfile.{h,cpp}, Physics/MaterialReactions.{h,cpp}.
- A: durability journal / receipt (not touched). FAtomicLedger here stays derived, bounded, in-memory.
- C: admission / debt / retry (not touched).
- Save schema, ChemTuning, ZoneSaveGame, master/cloud-lab: untouched.

## K4. R-05 migration discontinuity — analysis only (MaterialConductivityContract.h)
- `FMigrationAnalysis { LegacySigma, CanonSigma, DeltaAbs, DeltaRel, bPathDependentLegacy,
  bBaselineRequired }`.
- `AnalyzeMigration(StoredEC, OxidationLevel)` — pure description, no mutation, no policy.
- `TryMigrateLegacyToCanon(StoredEC, OxidationLevel, KnownBaselineEC, bBaselineKnown, OutEC)` —
  **explicit, opt-in**; returns false and leaves OutEC untouched when the baseline is unknown or any
  input is non-finite (NO hidden jump / no guessed baseline); idempotent; does NOT touch save schema,
  defaults or the active model.
- `CanonRoundTripStable(BaselineEC, OxidationLevel)` — canon sigma is path independent and stable.
- Units: sigma in conductivity units (legacy EC unit); DeltaRel dimensionless.
- D-2 stays OPEN; default model stays Legacy.

## K5. R-07 refused reaction heat (MaterialHeatDebitContract.h)
- Refusal is NOT heat release: `CommitPairAtomic` on refusal returns `AppliedA=AppliedB=0` and the
  unchanged base energies; state is never written by the caller.
- Descriptive telemetry only: `RefusedPairEvents`, `RefusedSecondSideEvents`,
  `RefusedRequestAJ` (J), `RefusedRequestBJ` (J). No debt queue, no carry, no release.
- Refusal != lost: a refused key leaves no ledger entry, so a retry with the same key commits once.
- `CommitPairAtomic` now calls `ApplyRecorded` per side (not bare `Apply`): legacy clamp telemetry
  (`LegacyClampEvents`, `LegacyLostJ`) is accounted per side exactly as the pre-01B path;
  in canon `CanExchange` has already passed so the defensive branch cannot double-count.
- Legacy default unchanged (clamp semantics, 2 clamp events for a 100 J / -1000 J pair).

## K6. R-09 magical conductivity — separate contract (global namespace MagicalConductivityContract)
- Formula (legacy default): `Base * (1 - 0.5 * FMath::Clamp(Ox, 0, 1))` verbatim
  (MaterialProfile.cpp:391 before this window). Units: game-scale dimensionless conductivity.
- `EModel { LegacyHalvedAtFullOx, CanonFailClosed }`, macro `TERRALAB_MAGICAL_CANDIDATE` default 0.
- `EffectiveSigma(BaseMagical, OxidationLevel, Model)`; `OracleMagicalSigma` independent oracle.
- Canon fails closed on non-finite, clamps negative base to 0; legacy keeps NaN propagation.
- Properties preserved: coefficient 0.5, monotonic decrease over Ox in [0,1], range [0.5*Base, Base]
  for Base >= 0.
- Independence: ordinary (electrical) conductivity keeps coefficient 0.1 and its own model switch;
  the two contracts are not coupled. At Ox=0.5, base 1: magical 0.75, electrical legacy 0.5,
  electrical canon 0.95.
- `FMaterialProfile::GetMagicalConductivity()` routes through this contract; default arithmetic
  bit-identical (0/36 grid diffs).

## K7. Untagged callers / request-ID coordination
- `FTxnKey{ScopeId, Sequence, Generation}` is the proposed shared request identifier for A/C;
  no A/C file edited, no second journal created.
- Real callers still use the untagged overload (atomic commit, no duplicate/revision guard):
  RuneFieldSI.h:17, MaterialContactReactions.cpp:327, RunePhysicsWorldSubsystem.cpp:615.
  Wiring keys is a cross-owner change (OPEN, stage 04/next).
