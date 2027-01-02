#pragma once
// TERRALAB-CONVERGENCE-IMPLEMENTATION-1 / IMP-01B (agent B: physics) — isolated candidate contract.
//
// TOPIC: heat debit is silently clipped at zero energy, so a negative request larger than the
// stored internal energy loses the difference with no record (energy sink without a source entry).
//
// PROVEN REGRESSION (source anchors, Alpha05 HEAD 0c4a83f4f4d2c227c5c6eacb695287c810329f9a):
//   project/Source/Game/Materials/MaterialProfile.cpp:310
//       InternalEnergy_J = FMath::Max(0.f, InternalEnergy_J + HeatJoules);
//   ... and the function returns InternalEnergy_J - EnergyBefore (the *actual* delta).
// 13B standalone evidence (GRAND-CONVERGENCE-13B S21a/S21b): AddHeatEnergy(-200) at U=100
// returns -100 (100 J disappear), AddHeatEnergy(-1000) at U=100 returns -100 (900 J disappear).
// Callers that guard with CanExchangeHeat(+-E) before debiting (ThermalPropagationSubsystem.cpp:599)
// are safe; callers that do not (MaterialStateComponent.cpp:94 ApplyVolumetricHeatEnergy,
// MaterialProfile.cpp:367 ApplyFieldDelta) are not.
//
// OPEN POLICY: whether a debit that would go below zero must be rejected atomically (no silent
// clip) is an OWNER decision. Nothing here activates a gameplay change: GActiveModel stays Legacy.
//
// No UE headers are required, so the contract can be compiled and tested standalone.

#include <cmath>
#include <cstdint>
#include <mutex>

namespace MaterialHeatDebitContract
{
    enum class EModel : uint8_t
    {
        LegacyClampAtZero  = 0, // today: U = max(0, U+Q), the shortfall is lost silently
        CanonRejectAtomic  = 1  // candidate: refuse the whole debit, state unchanged
    };

#ifndef TERRALAB_HEATDEBIT_CANDIDATE
#define TERRALAB_HEATDEBIT_CANDIDATE 0
#endif
    inline constexpr EModel GActiveModel =
        TERRALAB_HEATDEBIT_CANDIDATE ? EModel::CanonRejectAtomic : EModel::LegacyClampAtZero;
    inline constexpr bool bCandidateCompiledIn = (TERRALAB_HEATDEBIT_CANDIDATE != 0);

    inline float MaxZero(float X) { return (0.f > X) ? 0.f : X; }

    struct FDebit
    {
        float NewEnergyJ;    // stored internal energy after the call
        float AppliedDeltaJ; // what actually moved (== return value of AddHeatEnergy)
        bool  bRejected;     // true only in the candidate model when the debit was refused
    };

    // Legacy: exact Alpha05 arithmetic.
    inline FDebit Apply(float EnergyJ, float HeatJ, EModel Model)
    {
        const float Sum = EnergyJ + HeatJ;
        if (Model == EModel::CanonRejectAtomic)
        {
            // Finite operands can still overflow to +-inf: canon is fail-closed on that too.
            if (!(std::isfinite(EnergyJ) && std::isfinite(HeatJ)) || !std::isfinite(Sum))
            {
                return FDebit{EnergyJ, 0.f, true};
            }
            if (HeatJ < 0.f && Sum < 0.f)
            {
                return FDebit{EnergyJ, 0.f, true}; // refuse before mutation
            }
        }
        const float NewEnergy = MaxZero(Sum);
        return FDebit{NewEnergy, NewEnergy - EnergyJ, false};
    }
    inline FDebit Apply(float EnergyJ, float HeatJ) { return Apply(EnergyJ, HeatJ, GActiveModel); }

    // Pre-flight guard (same predicate the callers already use through CanExchangeHeat).
    inline bool CanExchange(float EnergyJ, float HeatJ, EModel Model)
    {
        if (Model == EModel::LegacyClampAtZero)
        {
            return true;
        }
        if (!(std::isfinite(EnergyJ) && std::isfinite(HeatJ)))
        {
            return false;
        }
        const float Sum = EnergyJ + HeatJ;
        if (!std::isfinite(Sum))
        {
            return false; // finite operands may still overflow to +-inf
        }
        return !(HeatJ < 0.f && Sum < 0.f);
    }
    inline bool CanExchange(float EnergyJ, float HeatJ) { return CanExchange(EnergyJ, HeatJ, GActiveModel); }

    // ---- IMP-02B: observability of the debit outcome (no behaviour change) -------------------
    // Call-site audit (Alpha05 HEAD 0c4a83f4):
    //   * UMaterialStateComponent::ExchangeHeatJ (MaterialStateComponent.cpp:107-118) pre-guards with
    //     CanExchangeHeat(double) and keeps the unapplied part in JouleCarryJ -> no loss.
    //   * ThermalPropagationSubsystem.cpp:599, EMNetworkSubsystem.cpp:787 pre-guard with CanExchangeHeat.
    //   * FMaterialProfile::ApplyFieldDelta and MaterialReactions::ApplyContactReaction ignored the
    //     return value, so a refused (candidate) or clipped (legacy) debit was invisible to the caller.
    // The record below makes both outcomes countable without changing either model.
    struct FRefusalRecord
    {
        uint64_t RefusedEvents = 0;     // candidate: a debit was refused before mutation
        double   RefusedRequestJ = 0.0; // candidate: sum of refused negative request magnitudes
        uint64_t LegacyClampEvents = 0; // legacy: the clamp fired (energy destroyed)
        double   LegacyLostJ = 0.0;     // legacy: energy destroyed by the clamp
        uint64_t LegacyNonFiniteEvents = 0; // legacy: NaN input or float overflow (no clamp, state non-finite)
        // IMP2-02B (R-07): refusal is recorded, never released as heat and never carried as a
        // debt here (debt ownership is C's). These are descriptive counters only.
        uint64_t RefusedPairEvents = 0;        // canon: an atomic pair was refused
        uint64_t RefusedSecondSideEvents = 0;  // canon: side B (second) was the failing side
        double   RefusedRequestAJ = 0.0;       // canon: refused request magnitude of side A (J)
        double   RefusedRequestBJ = 0.0;       // canon: refused request magnitude of side B (J)
    };

    inline FRefusalRecord& ProcessRecord()
    {
        static FRefusalRecord Rec;
        return Rec;
    }

    // Exactly-once accounting for a refusal decided at a call-site guard.
    // Mirrors the canonical branch of ApplyRecorded; callers must NOT call it
    // when the guard passed (ApplyRecorded accounts for the debit itself).
    inline void RecordRefusal(float HeatJ, EModel Model, FRefusalRecord& Rec)
    {
        if (Model != EModel::CanonRejectAtomic) return;
        ++Rec.RefusedEvents;
        if (HeatJ < 0.f) Rec.RefusedRequestJ += double(-HeatJ);
    }
    inline void RecordRefusal(float HeatJ)
    {
        RecordRefusal(HeatJ, GActiveModel, ProcessRecord());
    }

    // Pure Apply + accounting. The arithmetic is exactly Apply().
    inline FDebit ApplyRecorded(float EnergyJ, float HeatJ, EModel Model, FRefusalRecord& Rec)
    {
        const FDebit D = Apply(EnergyJ, HeatJ, Model);
        if (Model == EModel::CanonRejectAtomic)
        {
            if (D.bRejected)
            {
                RecordRefusal(HeatJ, Model, Rec);
            }
        }
        else
        {
            const float FloatSum = EnergyJ + HeatJ; // same arithmetic as Apply
            const double Sum = double(EnergyJ) + double(HeatJ);
            if (std::isnan(Sum))
            {
                ++Rec.LegacyNonFiniteEvents;
            }
            else if (Sum < 0.0)
            {
                ++Rec.LegacyClampEvents;
                Rec.LegacyLostJ += -Sum;
            }
            else if (!std::isfinite(FloatSum))
            {
                ++Rec.LegacyNonFiniteEvents; // finite +inf overflow: state becomes +inf, not a clamp
            }
        }
        return D;
    }
    inline FDebit ApplyRecorded(float EnergyJ, float HeatJ)
    {
        return ApplyRecorded(EnergyJ, HeatJ, GActiveModel, ProcessRecord());
    }

    // Mirrors FMaterialProfile::AddHeatEnergy lazy initialisation: when the stored energy is not
    // initialised (<= 0) but a temperature exists, the debit starts from mass*H(T).
    inline float DebitBaseEnergy(float StoredEnergyJ, float LazyEnthalpyJ)
    {
        return (StoredEnergyJ <= 0.f) ? LazyEnthalpyJ : StoredEnergyJ;
    }

    // Independent oracle: the amount of energy that the Legacy clamp destroys.
    // Written separately from Apply on purpose.
    inline double OracleLostJoules(double EnergyJ, double HeatJ)
    {
        const double Sum = EnergyJ + HeatJ;
        return (Sum < 0.0) ? (0.0 - Sum) : 0.0;
    }

    // ---- IMP2-01B: atomic physical commit ledger -------------------------------------------
    // Ownership split (IMP2 contract):
    //   B (this file) = physical commit validation/atomicity of the material debit.
    //   A = durability journal / world receipt (authoritative on disk). This ledger is in-memory,
    //       derived and bounded; it is NOT a journal and NOT durable storage, never a second
    //       authority for durability.
    //   C = admission / debt / retry.
    // Units: energies in J (float); ScopeId/Sequence/Generation/Revision are dimensionless.
    // Semantics: pending != durable; a refused transaction is NOT recorded as committed and may
    // be retried; a duplicate of a COMMITTED transaction is idempotent (no second mutation);
    // a stale revision is refused with no mutation and no heat release.
    struct FTxnKey
    {
        uint64_t ScopeId = 0;    // stable scoped identity of the body / world stream
        uint64_t Sequence = 0;   // monotonic per-scope transaction number
        uint32_t Generation = 0; // restore/owner generation; 0 = default
    };

    enum class ECommitStatus : uint8_t
    {
        Committed = 0,
        Refused = 1,
        Duplicate = 2,
        StaleRevision = 3,
        // IMP2-04B (P0-1): reserved, effect NOT yet confirmed applied. A replay of a Pending key
        // must RE-DRIVE the effect, never be swallowed as Duplicate.
        Pending = 4,
        // IMP2-04B (P1-2): same key, different payload. Never folded into Duplicate.
        Conflict = 5
    };

    struct FCommitResult
    {
        ECommitStatus Status = ECommitStatus::Refused;
        float NewEnergyJ = 0.f;
        float AppliedDeltaJ = 0.f; // always 0 for Refused/Duplicate/Stale (refusal is not heat release)
        uint64_t Revision = 0;     // scope revision after the call (unchanged unless Committed)
    };

    struct FAtomicLedger
    {
        static constexpr int32_t MaxScopes = 64;
        static constexpr int32_t MaxEntries = 256;

        struct FScope
        {
            uint64_t ScopeId = 0;
            uint64_t Revision = 0;
            uint64_t Committed = 0;
        };
        enum class EEntryState : uint8_t { Reserved = 0, Applied = 1, Aborted = 2 };
        struct FEntry
        {
            FTxnKey Key{};
            uint64_t Revision = 0;
            float NewEnergyA = 0.f;
            float NewEnergyB = 0.f;
            float AppliedA = 0.f;
            float AppliedB = 0.f;
            bool bPair = false;
            // IMP2-04B: receipt state. Applied only after the caller confirmed the write.
            EEntryState State = EEntryState::Applied;
            // IMP2-04B: requested payload, used to detect same-key/different-payload (Conflict).
            float ReqHeatA = 0.f;
            float ReqHeatB = 0.f;
        };
        FScope Scopes[MaxScopes]{};
        int32_t ScopeCount = 0;
        FEntry Entries[MaxEntries]{};
        int32_t EntryCount = 0;
        uint64_t StaleRevisionEvents = 0;
        uint64_t DuplicateEvents = 0;
        uint64_t LedgerFullEvents = 0;      // entry table exhausted (fail-closed)
        uint64_t ScopeTableFullEvents = 0;   // scope table exhausted (fail-closed, no aliasing)
        uint64_t ConflictEvents = 0;         // IMP2-04B: same key, different payload
        uint64_t PendingEvents = 0;          // IMP2-04B: reservations awaiting FinalizeApplied

        FScope* FindScope(uint64_t ScopeId)
        {
            for (int32_t I = 0; I < ScopeCount; ++I)
            {
                if (Scopes[I].ScopeId == ScopeId) return &Scopes[I];
            }
            return nullptr;
        }
        uint64_t CurrentRevision(uint64_t ScopeId)
        {
            const FScope* S = FindScope(ScopeId);
            return S ? S->Revision : 0;
        }
        // IMP2-04B (P2-1): fail-closed on overflow. Never alias an existing scope.
        FScope* EnsureScope(uint64_t ScopeId)
        {
            if (FScope* S = FindScope(ScopeId)) return S;
            if (ScopeCount < MaxScopes)
            {
                Scopes[ScopeCount].ScopeId = ScopeId;
                Scopes[ScopeCount].Revision = 0;
                Scopes[ScopeCount].Committed = 0;
                return &Scopes[ScopeCount++];
            }
            ++ScopeTableFullEvents;
            return nullptr;
        }
        static bool SameKey(const FTxnKey& A, const FTxnKey& B)
        {
            return A.ScopeId == B.ScopeId && A.Sequence == B.Sequence && A.Generation == B.Generation;
        }
        const FEntry* Find(const FTxnKey& K) const
        {
            for (int32_t I = 0; I < EntryCount; ++I)
            {
                if (SameKey(Entries[I].Key, K)) return &Entries[I];
            }
            return nullptr;
        }
        FEntry* FindMutable(const FTxnKey& K)
        {
            for (int32_t I = EntryCount - 1; I >= 0; --I)
                if (SameKey(Entries[I].Key, K)) return &Entries[I];
            return nullptr;
        }
        // IMP2-04B (P2-1): revision/Committed advance ONLY when the entry was actually stored.
        bool Commit(const FTxnKey& K, float NewEnergyA, float NewEnergyB, float AppliedA, float AppliedB, bool bPair, uint64_t& OutRevision,
            float ReqHeatA = 0.f, float ReqHeatB = 0.f)
        {
            if (EntryCount >= MaxEntries)
            {
                ++LedgerFullEvents;
                return false;
            }
            FScope* S = EnsureScope(K.ScopeId);
            if (!S) return false; // scope table full: fail-closed, no revision bump
            ++S->Revision;
            ++S->Committed;
            OutRevision = S->Revision;
            FEntry& E = Entries[EntryCount++];
            E.Key = K;
            E.Revision = S->Revision;
            E.NewEnergyA = NewEnergyA;
            E.NewEnergyB = NewEnergyB;
            E.AppliedA = AppliedA;
            E.AppliedB = AppliedB;
            E.bPair = bPair;
            E.State = EEntryState::Applied;
            E.ReqHeatA = ReqHeatA;
            E.ReqHeatB = ReqHeatB;
            return true;
        }
        // IMP2-04B (P0-1): two-phase reserve. The entry is stored as Reserved (effect NOT
        // confirmed). Returns a pointer to the entry, or nullptr if the table is full.
        FEntry* Reserve(const FTxnKey& K, float NewEnergyA, float NewEnergyB, float AppliedA,
            float AppliedB, bool bPair, float ReqHeatA, float ReqHeatB, uint64_t& OutRevision)
        {
            // IMP2-04B: keys are unique in the table. A reservation whose entry was Aborted
            // reuses its slot (the key was freed); never create a second entry for one key.
            for (int32_t I = 0; I < EntryCount; ++I)
            {
                if (SameKey(Entries[I].Key, K))
                {
                    if (Entries[I].State != EEntryState::Aborted) return nullptr; // already reserved/applied
                    FScope* S0 = EnsureScope(K.ScopeId);
                    if (!S0) return nullptr;
                    FEntry& E0 = Entries[I];
                    E0 = FEntry{};
                    E0.Key = K;
                    E0.NewEnergyA = NewEnergyA; E0.NewEnergyB = NewEnergyB;
                    E0.AppliedA = AppliedA; E0.AppliedB = AppliedB;
                    E0.bPair = bPair;
                    E0.State = EEntryState::Reserved;
                    E0.ReqHeatA = ReqHeatA; E0.ReqHeatB = ReqHeatB;
                    ++PendingEvents;
                    E0.Revision = S0->Revision;
                    OutRevision = S0->Revision;
                    return &E0;
                }
            }
            if (EntryCount >= MaxEntries) { ++LedgerFullEvents; return nullptr; }
            FScope* S = EnsureScope(K.ScopeId);
            if (!S) return nullptr;
            FEntry& E = Entries[EntryCount++];
            E = FEntry{};
            E.Key = K;
            E.NewEnergyA = NewEnergyA;
            E.NewEnergyB = NewEnergyB;
            E.AppliedA = AppliedA;
            E.AppliedB = AppliedB;
            E.bPair = bPair;
            E.State = EEntryState::Reserved;
            E.ReqHeatA = ReqHeatA;
            E.ReqHeatB = ReqHeatB;
            ++PendingEvents;
            OutRevision = S->Revision; // revision is NOT bumped until applied
            E.Revision = S->Revision;
            return &E;
        }
        bool SetState(const FTxnKey& K, EEntryState NewState, uint64_t& OutRevision)
        {
            FEntry* E = FindMutable(K);
            if (!E) return false;
            if (E->State == NewState) { OutRevision = E->Revision; return true; } // idempotent
            if (E->State != EEntryState::Reserved) return false;
            if (NewState == EEntryState::Applied)
            {
                FScope* S = EnsureScope(K.ScopeId);
                if (!S) return false;
                ++S->Revision;
                ++S->Committed;
                E->Revision = S->Revision;
            }
            E->State = NewState;
            OutRevision = E->Revision;
            return true;
        }
    };

    // IMP2-04B (P1-3): ledger/refusal record are process-global; guard them with one recursive
    // mutex (recursive because CommitAtomic/CommitPairAtomic call RecordRefusal under the lock).
    inline std::recursive_mutex& AtomicLedgerMutex() { static std::recursive_mutex M; return M; }

    inline FAtomicLedger& AtomicLedger()
    {
        static FAtomicLedger Ledger;
        return Ledger;
    }
    inline void ResetAtomicLedger()
    {
        std::lock_guard<std::recursive_mutex> Lock(AtomicLedgerMutex());
        AtomicLedger() = FAtomicLedger{};
    }

    // IMP2-04B: reservation handle returned by ReserveAtomic/ReservePairAtomic.
    struct FReservation
    {
        bool bValid = false;
        bool bPair = false;
        FTxnKey Key{};
        float NewEnergyA = 0.f, NewEnergyB = 0.f;
        float AppliedA = 0.f, AppliedB = 0.f;
        float ReqHeatA = 0.f, ReqHeatB = 0.f;
        uint64_t Revision = 0;
    };

    // True when the body already holds the target energy of this reservation: the caller then
    // only finalizes; otherwise it writes once and finalizes. This makes the reserve->write->
    // finalize window safe to replay (effect applied exactly once).
    inline bool EffectMatchesEnergy(float StoredEnergyJ, const FReservation& R, bool bSecondSide = false)
    {
        const float Target = bSecondSide ? R.NewEnergyB : R.NewEnergyA;
        return StoredEnergyJ == Target;
    }

    // Reserve single-body. Returns Pending (valid reservation, effect NOT yet confirmed),
    // Duplicate (already Applied with same payload), Conflict (same key, different payload),
    // StaleRevision, Refused. Never reports Committed before the caller writes the effect.
    inline ECommitStatus ReserveAtomic(float BaseEnergyJ, float HeatJ, EModel Model,
        FRefusalRecord& Rec, const FTxnKey& Key, FReservation& Out,
        uint64_t ExpectedRevision = 0, bool bCheckRevision = false)
    {
        std::lock_guard<std::recursive_mutex> Lock(AtomicLedgerMutex());
        FAtomicLedger& L = AtomicLedger();
        Out = FReservation{};
        if (FAtomicLedger::FEntry* Prev = L.FindMutable(Key))
        {
            if (Prev->ReqHeatA != HeatJ) { ++L.ConflictEvents; return ECommitStatus::Conflict; }
            if (Prev->State == FAtomicLedger::EEntryState::Applied)
            {
                ++L.DuplicateEvents;
                return ECommitStatus::Duplicate;
            }
            if (Prev->State == FAtomicLedger::EEntryState::Reserved)
            {
                Out.bValid = true; Out.Key = Key; Out.bPair = false;
                Out.NewEnergyA = Prev->NewEnergyA; Out.AppliedA = Prev->AppliedA;
                Out.ReqHeatA = Prev->ReqHeatA; Out.Revision = Prev->Revision;
                return ECommitStatus::Pending;
            }
            // Aborted: a fresh reservation is allowed (key is not consumed by an abort).
        }
        if (bCheckRevision)
        {
            const uint64_t Cur = L.CurrentRevision(Key.ScopeId);
            if (ExpectedRevision != Cur) { ++L.StaleRevisionEvents; return ECommitStatus::StaleRevision; }
        }
        const FDebit D = ApplyRecorded(BaseEnergyJ, HeatJ, Model, Rec);
        if (D.bRejected) return ECommitStatus::Refused;
        uint64_t Rev = 0;
        if (!L.Reserve(Key, D.NewEnergyJ, 0.f, D.AppliedDeltaJ, 0.f, false, HeatJ, 0.f, Rev))
            return ECommitStatus::Refused;
        Out.bValid = true; Out.Key = Key; Out.bPair = false;
        Out.NewEnergyA = D.NewEnergyJ; Out.AppliedA = D.AppliedDeltaJ;
        Out.ReqHeatA = HeatJ; Out.Revision = Rev;
        return ECommitStatus::Pending;
    }

    // Mark the reservation's effect as written. Idempotent. Returns false if the key is unknown
    // or was aborted (never reports success for a receipt that does not exist).
    inline bool FinalizeApplied(const FTxnKey& Key, uint64_t* OutRevision = nullptr)
    {
        std::lock_guard<std::recursive_mutex> Lock(AtomicLedgerMutex());
        uint64_t Rev = 0;
        const bool bOk = AtomicLedger().SetState(Key, FAtomicLedger::EEntryState::Applied, Rev);
        if (OutRevision) *OutRevision = Rev;
        return bOk;
    }
    // Abort a reservation whose effect was NOT written. The key is freed, no revision bump.
    inline bool AbortReserved(const FTxnKey& Key)
    {
        std::lock_guard<std::recursive_mutex> Lock(AtomicLedgerMutex());
        uint64_t Rev = 0;
        return AtomicLedger().SetState(Key, FAtomicLedger::EEntryState::Aborted, Rev);
    }

    // Atomic single-body commit: validate everything first, then commit; on Refused/Duplicate/
    // StaleRevision the caller must not write any state (NewEnergyJ == BaseEnergyJ, delta 0).
    inline FCommitResult CommitAtomic(float BaseEnergyJ, float HeatJ, EModel Model,
        FRefusalRecord& Rec, const FTxnKey* Key = nullptr,
        uint64_t ExpectedRevision = 0, bool bCheckRevision = false)
    {
        std::lock_guard<std::recursive_mutex> Lock(AtomicLedgerMutex());
        FAtomicLedger& L = AtomicLedger();
        FCommitResult R;
        R.NewEnergyJ = BaseEnergyJ;
        R.AppliedDeltaJ = 0.f;
        if (Key)
        {
            if (const FAtomicLedger::FEntry* Prev = L.Find(*Key))
            {
                // IMP2-04B (P1-2): same key + different payload is a Conflict, not a Duplicate.
                if (Prev->ReqHeatA != HeatJ) { ++L.ConflictEvents; R.Status = ECommitStatus::Conflict; return R; }
                if (Prev->State == FAtomicLedger::EEntryState::Aborted) { /* freed: fall through */ }
                else if (Prev->State == FAtomicLedger::EEntryState::Reserved)
                {
                    // P0-1: receipt exists but effect was never confirmed. Re-drive the effect.
                    R.Status = ECommitStatus::Pending;
                    R.NewEnergyJ = Prev->NewEnergyA;
                    R.Revision = Prev->Revision;
                    return R;
                }
                else
                {
                    ++L.DuplicateEvents;
                    R.Status = ECommitStatus::Duplicate;
                    R.NewEnergyJ = Prev->NewEnergyA;
                    R.Revision = Prev->Revision;
                    return R;
                }
            }
            if (bCheckRevision)
            {
                const uint64_t Cur = L.CurrentRevision(Key->ScopeId);
                if (ExpectedRevision != Cur)
                {
                    ++L.StaleRevisionEvents;
                    R.Status = ECommitStatus::StaleRevision;
                    R.Revision = Cur;
                    return R;
                }
            }
            // Bounded ledger: fail-closed when the entry table is full, never lose idempotency.
            if (L.EntryCount >= FAtomicLedger::MaxEntries)
            {
                ++L.LedgerFullEvents;
                R.Status = ECommitStatus::Refused;
                R.Revision = L.CurrentRevision(Key->ScopeId);
                return R;
            }
        }
        const FDebit D = ApplyRecorded(BaseEnergyJ, HeatJ, Model, Rec);
        R.NewEnergyJ = D.NewEnergyJ;
        R.AppliedDeltaJ = D.bRejected ? 0.f : D.AppliedDeltaJ;
        R.Status = D.bRejected ? ECommitStatus::Refused : ECommitStatus::Committed;
        if (Key)
        {
            if (D.bRejected)
            {
                R.NewEnergyJ = BaseEnergyJ; // refused before mutation: state unchanged
                R.Revision = L.CurrentRevision(Key->ScopeId);
            }
            else
            {
                uint64_t Rev = 0;
                // IMP2-04B (P2-1): honour the bool; a failed store must not report Committed.
                if (!L.Commit(*Key, D.NewEnergyJ, 0.f, D.AppliedDeltaJ, 0.f, false, Rev, HeatJ, 0.f))
                {
                    R.Status = ECommitStatus::Refused;
                    R.NewEnergyJ = BaseEnergyJ;
                    R.AppliedDeltaJ = 0.f;
                    R.Revision = L.CurrentRevision(Key->ScopeId);
                    return R;
                }
                R.Revision = Rev;
            }
        }
        return R;
    }
    inline FCommitResult CommitAtomic(float BaseEnergyJ, float HeatJ)
    {
        return CommitAtomic(BaseEnergyJ, HeatJ, GActiveModel, ProcessRecord(), nullptr, 0, false);
    }

    // Atomic two-body commit (contact reaction): ALL sides validated and committed together,
    // or NONE. One refusal event is recorded once when either side cannot pay; one ledger
    // entry per transaction. Refused/Duplicate/Stale return AppliedA=AppliedB=0 and the
    // unchanged base energies (a refusal is never reported as heat release).
    struct FPairCommit
    {
        ECommitStatus Status = ECommitStatus::Refused;
        float NewEnergyA = 0.f;
        float NewEnergyB = 0.f;
        float AppliedA = 0.f;
        float AppliedB = 0.f;
        uint64_t Revision = 0;
    };
    // Defensive path only: ApplyRecorded already counted the refusal, so here we only make sure
    // the request magnitude is visible without incrementing RefusedEvents a second time.
    inline void RecordRefusal_NoDouble(FRefusalRecord& Rec, float HeatJ)
    {
        if (HeatJ < 0.f) Rec.RefusedRequestJ += double(-HeatJ);
    }

    inline FPairCommit CommitPairAtomic(float BaseA, float HeatA, float BaseB, float HeatB,
        EModel Model, FRefusalRecord& Rec, const FTxnKey* Key = nullptr,
        uint64_t ExpectedRevision = 0, bool bCheckRevision = false)
    {
        std::lock_guard<std::recursive_mutex> Lock(AtomicLedgerMutex());
        FAtomicLedger& L = AtomicLedger();
        FPairCommit R;
        R.NewEnergyA = BaseA;
        R.NewEnergyB = BaseB;
        if (Key)
        {
            if (const FAtomicLedger::FEntry* Prev = L.Find(*Key))
            {
                // IMP2-04B (P1-2): same key + different payload -> Conflict, not Duplicate.
                if (Prev->ReqHeatA != HeatA || Prev->ReqHeatB != HeatB)
                {
                    ++L.ConflictEvents;
                    R.Status = ECommitStatus::Conflict;
                    R.Revision = Prev->Revision;
                    return R;
                }
                if (Prev->State == FAtomicLedger::EEntryState::Aborted) { /* freed: fall through */ }
                else if (Prev->State == FAtomicLedger::EEntryState::Reserved)
                {
                    R.Status = ECommitStatus::Pending;
                    R.NewEnergyA = Prev->NewEnergyA; R.NewEnergyB = Prev->NewEnergyB;
                    R.Revision = Prev->Revision;
                    return R;
                }
                else
                {
                    ++L.DuplicateEvents;
                    R.Status = ECommitStatus::Duplicate;
                    R.NewEnergyA = Prev->NewEnergyA;
                    R.NewEnergyB = Prev->NewEnergyB;
                    R.Revision = Prev->Revision;
                    return R;
                }
            }
            if (bCheckRevision)
            {
                const uint64_t Cur = L.CurrentRevision(Key->ScopeId);
                if (ExpectedRevision != Cur)
                {
                    ++L.StaleRevisionEvents;
                    R.Status = ECommitStatus::StaleRevision;
                    R.Revision = Cur;
                    return R;
                }
            }
            if (L.EntryCount >= FAtomicLedger::MaxEntries)
            {
                ++L.LedgerFullEvents;
                R.Status = ECommitStatus::Refused;
                R.Revision = L.CurrentRevision(Key->ScopeId);
                return R;
            }
        }
        const bool CanA = CanExchange(BaseA, HeatA, Model);
        const bool CanB = CanExchange(BaseB, HeatB, Model);
        if (!CanA || !CanB)
        {
            // Ownership of refusal accounting stays here, exactly once (failing side request).
            RecordRefusal(CanA ? HeatB : HeatA, Model, Rec);
            // IMP2-02B (R-07): record WHICH side failed and the requested magnitudes as
            // information only. Refused heat is NOT applied, NOT released and NOT carried.
            ++Rec.RefusedPairEvents;
            if (!CanA)
            {
                if (HeatA < 0.f) Rec.RefusedRequestAJ += double(-HeatA);
            }
            else
            {
                ++Rec.RefusedSecondSideEvents;
                if (HeatB < 0.f) Rec.RefusedRequestBJ += double(-HeatB);
            }
            R.Status = ECommitStatus::Refused;
            if (Key) R.Revision = L.CurrentRevision(Key->ScopeId);
            return R;
        }
        // ApplyRecorded (not Apply): legacy clamp telemetry is accounted per side exactly as the
        // pre-01B per-side AddHeatEnergy path did; in canon, CanExchange already passed so the
        // defensive rejection below cannot double-count a refusal.
        const FDebit DA = ApplyRecorded(BaseA, HeatA, Model, Rec);
        const FDebit DB = ApplyRecorded(BaseB, HeatB, Model, Rec);
        if (DA.bRejected || DB.bRejected)
        {
            // Defensive: Apply and CanExchange share the predicate; if they ever diverge, abort
            // the pair with NO mutation. ApplyRecorded already counted the refusal exactly once.
            ++Rec.RefusedPairEvents;
            if (Model == EModel::CanonRejectAtomic && DA.bRejected) RecordRefusal_NoDouble(Rec, HeatA);
            else if (Model == EModel::CanonRejectAtomic) RecordRefusal_NoDouble(Rec, HeatB);
            R.Status = ECommitStatus::Refused;
            if (Key) R.Revision = L.CurrentRevision(Key->ScopeId);
            return R;
        }
        R.Status = ECommitStatus::Committed;
        R.NewEnergyA = DA.NewEnergyJ;
        R.NewEnergyB = DB.NewEnergyJ;
        R.AppliedA = DA.AppliedDeltaJ;
        R.AppliedB = DB.AppliedDeltaJ;
        if (Key)
        {
            uint64_t Rev = 0;
            if (!L.Commit(*Key, DA.NewEnergyJ, DB.NewEnergyJ, DA.AppliedDeltaJ, DB.AppliedDeltaJ, true, Rev, HeatA, HeatB))
            {
                R.Status = ECommitStatus::Refused;
                R.NewEnergyA = BaseA; R.NewEnergyB = BaseB;
                R.AppliedA = 0.f; R.AppliedB = 0.f;
                R.Revision = L.CurrentRevision(Key->ScopeId);
                return R;
            }
            R.Revision = Rev;
        }
        return R;
    }

    // ---- IMP2-04B (P0-1): two-phase PAIR commit ---------------------------------------------
    // ReservePairAtomic validates and records a Pending reservation; the caller writes A and B
    // and calls FinalizeApplied(Key). On replay of a Pending key it returns Pending with the
    // same targets so the caller can re-drive the effect (EffectMatchesEnergy tells whether the
    // body already holds it). Never reports Committed before the write.
    inline ECommitStatus ReservePairAtomic(float BaseA, float HeatA, float BaseB, float HeatB,
        EModel Model, FRefusalRecord& Rec, const FTxnKey& Key, FReservation& Out,
        uint64_t ExpectedRevision = 0, bool bCheckRevision = false)
    {
        std::lock_guard<std::recursive_mutex> Lock(AtomicLedgerMutex());
        FAtomicLedger& L = AtomicLedger();
        Out = FReservation{};
        if (FAtomicLedger::FEntry* Prev = L.FindMutable(Key))
        {
            if (Prev->ReqHeatA != HeatA || Prev->ReqHeatB != HeatB) { ++L.ConflictEvents; return ECommitStatus::Conflict; }
            if (Prev->State == FAtomicLedger::EEntryState::Applied)
            {
                ++L.DuplicateEvents;
                Out.bValid = true; Out.bPair = true; Out.Key = Key;
                Out.NewEnergyA = Prev->NewEnergyA; Out.NewEnergyB = Prev->NewEnergyB;
                Out.AppliedA = Prev->AppliedA; Out.AppliedB = Prev->AppliedB;
                Out.ReqHeatA = Prev->ReqHeatA; Out.ReqHeatB = Prev->ReqHeatB; Out.Revision = Prev->Revision;
                return ECommitStatus::Duplicate;
            }
            if (Prev->State == FAtomicLedger::EEntryState::Reserved)
            {
                Out.bValid = true; Out.bPair = true; Out.Key = Key;
                Out.NewEnergyA = Prev->NewEnergyA; Out.NewEnergyB = Prev->NewEnergyB;
                Out.AppliedA = Prev->AppliedA; Out.AppliedB = Prev->AppliedB;
                Out.ReqHeatA = Prev->ReqHeatA; Out.ReqHeatB = Prev->ReqHeatB; Out.Revision = Prev->Revision;
                return ECommitStatus::Pending;
            }
        }
        if (bCheckRevision)
        {
            const uint64_t Cur = L.CurrentRevision(Key.ScopeId);
            if (ExpectedRevision != Cur) { ++L.StaleRevisionEvents; return ECommitStatus::StaleRevision; }
        }
        const bool CanA = CanExchange(BaseA, HeatA, Model);
        const bool CanB = CanExchange(BaseB, HeatB, Model);
        if (!CanA || !CanB)
        {
            RecordRefusal(CanA ? HeatB : HeatA, Model, Rec);
            ++Rec.RefusedPairEvents;
            if (!CanA) { if (HeatA < 0.f) Rec.RefusedRequestAJ += double(-HeatA); }
            else { ++Rec.RefusedSecondSideEvents; if (HeatB < 0.f) Rec.RefusedRequestBJ += double(-HeatB); }
            return ECommitStatus::Refused;
        }
        const FDebit DA = ApplyRecorded(BaseA, HeatA, Model, Rec);
        const FDebit DB = ApplyRecorded(BaseB, HeatB, Model, Rec);
        if (DA.bRejected || DB.bRejected)
        {
            ++Rec.RefusedPairEvents;
            if (Model == EModel::CanonRejectAtomic && DA.bRejected) RecordRefusal_NoDouble(Rec, HeatA);
            else if (Model == EModel::CanonRejectAtomic) RecordRefusal_NoDouble(Rec, HeatB);
            return ECommitStatus::Refused;
        }
        uint64_t Rev = 0;
        if (!L.Reserve(Key, DA.NewEnergyJ, DB.NewEnergyJ, DA.AppliedDeltaJ, DB.AppliedDeltaJ, true, HeatA, HeatB, Rev))
            return ECommitStatus::Refused;
        Out.bValid = true; Out.bPair = true; Out.Key = Key;
        Out.NewEnergyA = DA.NewEnergyJ; Out.NewEnergyB = DB.NewEnergyJ;
        Out.AppliedA = DA.AppliedDeltaJ; Out.AppliedB = DB.AppliedDeltaJ;
        Out.ReqHeatA = HeatA; Out.ReqHeatB = HeatB; Out.Revision = Rev;
        return ECommitStatus::Pending;
    }

    // ---- IMP2-04B (P0-2): durability adapter seam (A owns the durable receipt) -------------
    // The in-memory ledger above is process-local and is NOT durable. This seam let A answer
    // whether a key was already durably applied before B commits it, and lets B never claim a
    // cross-restart guarantee it does not have. Default: no adapter wired -> Unknown.
    enum class EDurableState : uint8_t { Unknown = 0, NotApplied = 1, Applied = 2 };
    struct IDurableReceiptAdapter
    {
        virtual ~IDurableReceiptAdapter() = default;
        virtual EDurableState QueryApplied(const FTxnKey& Key) = 0;   // A's durable journal
        virtual bool RecordApplied(const FTxnKey& Key, float NewEnergyA, float NewEnergyB) = 0;
    };
    inline IDurableReceiptAdapter*& DurableReceiptAdapter()
    {
        static IDurableReceiptAdapter* Ptr = nullptr;
        return Ptr;
    }
    inline bool bDurableReceiptWired() { return DurableReceiptAdapter() != nullptr; }
    // Fail-closed gate for cross-restart paths: returns false unless A confirms NotApplied or
    // an Applied receipt exists (then Duplicate). Without a wired adapter it refuses.
    inline ECommitStatus CheckDurableBeforeCommit(const FTxnKey& Key)
    {
        std::lock_guard<std::recursive_mutex> Lock(AtomicLedgerMutex());
        IDurableReceiptAdapter* Ad = DurableReceiptAdapter();
        if (!Ad) return ECommitStatus::Refused; // fail-closed: no durable authority wired
        const EDurableState S = Ad->QueryApplied(Key);
        if (S == EDurableState::Applied) { ++AtomicLedger().DuplicateEvents; return ECommitStatus::Duplicate; }
        if (S == EDurableState::NotApplied) return ECommitStatus::Pending; // ok to proceed
        return ECommitStatus::Refused; // Unknown -> refuse
    }
}
