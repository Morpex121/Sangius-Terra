// IMP2-01B — atomic ledger driver. Compiled against the REAL branch header
// project/Source/Game/Materials/MaterialHeatDebitContract.h (and Conductivity contract).
// The UE-side call sites (AddHeatEnergy / ApplyFieldDelta / ApplyContactReaction) are MODELLED
// line-for-line here (no UE headers in this sandbox); the contract code is real.
//
// Model of the FIXED call-site order (IMP2-01B):
//   AddHeatEnergy:        base = lazy(U, T) ; CommitAtomic(base, Q) ; write NewEnergyJ only if Committed
//   ApplyFieldDelta:      dQ = max(m,0)*cp*dT (J) ; base ; CommitAtomic(base, dQ) ; write only if Committed
//   ApplyContactReaction: dA,dB (J) ; baseA,baseB ; CommitPairAtomic(...) ; write both only if Committed
#include "MaterialConductivityContract.h"
#include "MaterialHeatDebitContract.h"
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <string>

using namespace MaterialHeatDebitContract;
using HModel = MaterialHeatDebitContract::EModel;

static int Pass = 0, Fail = 0;
static void Check(const char* id, bool ok, const std::string& d)
{
    if (ok) ++Pass; else ++Fail;
    std::printf("%s %s | %s\n", ok ? "PASS" : "FAIL", id, d.c_str());
}
static std::string f6(double v) { char b[64]; std::snprintf(b, sizeof(b), "%.6g", v); return b; }

struct FBody { float U = 0.f; float T = 300.f; float Progress = 0.f; float Mass = 1.f; };
static float CpModel(const FBody&) { return 4217.f; } // water liquid, J/kg/K

static FCommitResult AddHeatEnergyFixed(FBody& B, float Q, const FTxnKey* Key = nullptr,
    uint64_t ExpRev = 0, bool bCheck = false)
{
    const float SafeMass = (B.Mass > 1e-6f) ? B.Mass : 1e-6f;
    const float Base = (B.U <= 0.f && B.T > 0.f) ? SafeMass * CpModel(B) * B.T : B.U; // lazy as value, not a write
    const FCommitResult R = CommitAtomic(Base, Q, GActiveModel, ProcessRecord(), Key, ExpRev, bCheck);
    if (R.Status == ECommitStatus::Committed) { B.U = R.NewEnergyJ; }
    return R;
}
static ECommitStatus ApplyFieldDeltaFixed(FBody& B, float RateKPerS, float DtS, float MassKg,
    const FTxnKey* Key = nullptr, uint64_t ExpRev = 0, bool bCheck = false)
{
    const float dT = RateKPerS * DtS;
    const float dQ = ((MassKg > 0.f) ? MassKg : 0.f) * CpModel(B) * dT; // J
    const float SafeMass = (MassKg > 1e-6f) ? MassKg : 1e-6f;
    const float Lazy = (B.T > 0.f) ? SafeMass * CpModel(B) * B.T : B.U;
    const float Base = DebitBaseEnergy(B.U, Lazy);
    const FCommitResult R = CommitAtomic(Base, dQ, GActiveModel, ProcessRecord(), Key, ExpRev, bCheck);
    if (R.Status == ECommitStatus::Committed) { B.U = R.NewEnergyJ; }
    return R.Status;
}
struct FPairOut { ECommitStatus Status; float UA, UB; float AppliedA, AppliedB; };
static FPairOut ApplyContactReactionFixed(FBody& A, FBody& B, float DeltaAK, float DeltaBK,
    const FTxnKey* Key = nullptr, uint64_t ExpRev = 0, bool bCheck = false)
{
    const float SafeA = (A.Mass > 1e-6f) ? A.Mass : 1e-6f;
    const float SafeB = (B.Mass > 1e-6f) ? B.Mass : 1e-6f;
    const float dA = SafeA * CpModel(A) * DeltaAK; // J
    const float dB = SafeB * CpModel(B) * DeltaBK;
    const float BaseA = DebitBaseEnergy(A.U, (A.T > 0.f) ? SafeA * CpModel(A) * A.T : A.U);
    const float BaseB = DebitBaseEnergy(B.U, (B.T > 0.f) ? SafeB * CpModel(B) * B.T : B.U);
    const FPairCommit C = CommitPairAtomic(BaseA, dA, BaseB, dB, GActiveModel, ProcessRecord(),
        Key, ExpRev, bCheck);
    if (C.Status == ECommitStatus::Committed) { A.U = C.NewEnergyA; B.U = C.NewEnergyB; }
    return FPairOut{C.Status, A.U, B.U, C.AppliedA, C.AppliedB};
}

int main()
{
    const float Big = 3.0e38f, NaN = std::numeric_limits<float>::quiet_NaN();
    const bool bCanon = (GActiveModel == HModel::CanonRejectAtomic);
    std::printf("MODEL heatdebit=%s conduct=%s\n",
        bCanon ? "canon" : "legacy",
        (MaterialConductivityContract::GActiveModel ==
            MaterialConductivityContract::EModel::CanonLinearFromBaseline) ? "canon" : "legacy");

    // Shared: a committed single debit advances by exactly Q (both models).
    {
        FRefusalRecord Rec;
        const FCommitResult R = CommitAtomic(1000.f, 250.f, HModel::CanonRejectAtomic, Rec);
        Check("A1_commit_accepts_valid_debit",
            R.Status == ECommitStatus::Committed && R.NewEnergyJ == 1250.f && R.AppliedDeltaJ == 250.f,
            "new=" + f6(R.NewEnergyJ) + " applied=" + f6(R.AppliedDeltaJ));
    }

    if (bCanon)
    {
        // A2: refused debit (insufficient resource) leaves state byte-identical, delta 0, refusal counted once.
        {
            FRefusalRecord Rec;
            const float U0 = 100.f;
            const FCommitResult R = CommitAtomic(U0, -1000.f, HModel::CanonRejectAtomic, Rec);
            Check("A2_refused_leaves_state_unchanged_and_collects_once",
                R.Status == ECommitStatus::Refused && R.NewEnergyJ == U0 && R.AppliedDeltaJ == 0.f &&
                Rec.RefusedEvents == 1 && Rec.RefusedRequestJ == 1000.0,
                "new=" + f6(R.NewEnergyJ) + " applied=" + f6(R.AppliedDeltaJ) +
                " refusedEvents=" + std::to_string((unsigned long long)Rec.RefusedEvents));
        }
        // A3: lazy init must NOT be written when the debit is refused (no partial commit).
        {
            FRefusalRecord Rec;
            FBody B; B.U = 0.f; B.T = 300.f; B.Mass = 1.f;
            const float Lazy = CpModel(B) * B.T;
            const FCommitResult R = CommitAtomic(Lazy, -1.0e9f, HModel::CanonRejectAtomic, Rec);
            Check("A3_lazy_init_not_written_on_refusal",
                R.Status == ECommitStatus::Refused && B.U == 0.f && R.NewEnergyJ == Lazy &&
                Rec.RefusedEvents == 1 && Rec.RefusedRequestJ == 1.0e9,
                "storedU=" + f6(B.U) + " lazyBase=" + f6(Lazy) + " status=Refused");
        }
        // A4: finite overflow and non-finite input are refused with no mutation.
        {
            FRefusalRecord Rec;
            const FCommitResult R1 = CommitAtomic(Big, Big, HModel::CanonRejectAtomic, Rec);
            const FCommitResult R2 = CommitAtomic(NaN, 5.f, HModel::CanonRejectAtomic, Rec);
            const FCommitResult R3 = CommitAtomic(100.f, -Big - Big, HModel::CanonRejectAtomic, Rec);
            Check("A4_overflow_and_nonfinite_refused_no_mutation",
                R1.Status == ECommitStatus::Refused && R1.NewEnergyJ == Big && R1.AppliedDeltaJ == 0.f &&
                R2.Status == ECommitStatus::Refused && R3.Status == ECommitStatus::Refused &&
                Rec.RefusedEvents == 3 && Rec.LegacyNonFiniteEvents == 0,
                "refused=" + std::to_string((unsigned long long)Rec.RefusedEvents) + "/3");
        }
        // A6: field-delta refusal leaves the body untouched.
        {
            FBody B; B.U = 100.f; B.T = 300.f; B.Mass = 1.f;
            const ECommitStatus St = ApplyFieldDeltaFixed(B, -1000.f, 1.0f, 1.f);
            Check("A6_fielddelta_refusal_no_side_effects", St == ECommitStatus::Refused && B.U == 100.f,
                "U=" + f6(B.U) + " status=Refused");
        }
        // B2: second side cannot pay -> BOTH sides unchanged, one refusal event, progress preserved.
        {
            FRefusalRecord Rec0;
            const uint64_t Before = Rec0.RefusedEvents;
            const uint64_t RefBefore = ProcessRecord().RefusedEvents;
            FBody A; A.U = 1.5e6f; A.T = 300.f; A.Progress = 1.f;
            FBody B; B.U = 10.f;  B.T = 1.f;   B.Mass = 1.f;
            const FPairOut R = ApplyContactReactionFixed(A, B, -25.f, -25.f);
            const uint64_t RefAfter = ProcessRecord().RefusedEvents;
            Check("B2_second_side_refusal_atomic_no_side_effects",
                R.Status == ECommitStatus::Refused && A.U == 1.5e6f && B.U == 10.f &&
                R.AppliedA == 0.f && R.AppliedB == 0.f && A.Progress == 1.f &&
                RefAfter == RefBefore + 1,
                "UA=" + f6(A.U) + " UB=" + f6(B.U) + " progressA=" + f6(A.Progress) +
                " refusedDelta=" + std::to_string((unsigned long long)(RefAfter - RefBefore)));
            (void)Before; (void)Rec0;
        }
        // B3: refusal is NOT heat release — a refused pair reports no applied delta.
        {
            FBody A; A.U = 100.f; A.T = 300.f;
            FBody B; B.U = 100.f; B.T = 300.f;
            const FPairOut R = ApplyContactReactionFixed(A, B, -1000.f, -1000.f);
            Check("B3_refusal_is_not_heat_release",
                R.Status == ECommitStatus::Refused && R.AppliedA == 0.f && R.AppliedB == 0.f &&
                A.U == 100.f && B.U == 100.f,
                "appliedA=" + f6(R.AppliedA) + " appliedB=" + f6(R.AppliedB));
        }
        // C1: duplicate transaction is idempotent — no second mutation.
        {
            ResetAtomicLedger();
            FRefusalRecord Rec;
            FTxnKey K{7, 1, 0};
            FBody B; B.U = 1000.f; B.T = 300.f;
            const FCommitResult R1 = CommitAtomic(1000.f, 250.f, HModel::CanonRejectAtomic, Rec, &K);
            if (R1.Status == ECommitStatus::Committed) B.U = R1.NewEnergyJ;
            const FCommitResult R2 = CommitAtomic(B.U, 250.f, HModel::CanonRejectAtomic, Rec, &K);
            Check("C1_duplicate_txn_no_second_mutation",
                R1.Status == ECommitStatus::Committed && R2.Status == ECommitStatus::Duplicate &&
                R2.AppliedDeltaJ == 0.f && B.U == 1250.f && Rec.RefusedEvents == 0 &&
                AtomicLedger().DuplicateEvents == 1,
                "U=" + f6(B.U) + " dupApplied=" + f6(R2.AppliedDeltaJ));
        }
        // C2: duplicate pair transaction is idempotent too.
        {
            ResetAtomicLedger();
            FBody A; A.U = 5000.f; A.T = 300.f;
            FBody B; B.U = 5000.f; B.T = 300.f;
            FTxnKey K{9, 1, 0};
            const FPairOut R1 = ApplyContactReactionFixed(A, B, 25.f, 25.f, &K);
            const float UA1 = A.U, UB1 = B.U;
            const FPairOut R2 = ApplyContactReactionFixed(A, B, 25.f, 25.f, &K);
            Check("C2_duplicate_pair_no_second_mutation",
                R1.Status == ECommitStatus::Committed && R2.Status == ECommitStatus::Duplicate &&
                A.U == UA1 && B.U == UB1 && R2.AppliedA == 0.f && R2.AppliedB == 0.f,
                "UA=" + f6(A.U) + " UB=" + f6(B.U) + " dupApplied=" + f6(R2.AppliedA));
        }
        // C3: stale revision refused with no mutation.
        {
            ResetAtomicLedger();
            FTxnKey K{11, 1, 0};
            FBody B; B.U = 1000.f; B.T = 300.f;
            const ECommitStatus St = ApplyFieldDeltaFixed(B, 10.f, 0.5f, 1.f, &K, 5, true);
            Check("C3_stale_revision_refused_no_mutation",
                St == ECommitStatus::StaleRevision && B.U == 1000.f &&
                AtomicLedger().StaleRevisionEvents == 1 && AtomicLedger().CurrentRevision(11) == 0,
                "U=" + f6(B.U) + " staleEvents=" + std::to_string((unsigned long long)AtomicLedger().StaleRevisionEvents));
        }
        // C4: revision advances monotonically; next txn accepted only with the current revision.
        {
            ResetAtomicLedger();
            FTxnKey K1{13, 1, 0}, K2{13, 2, 0};
            FBody B; B.U = 1000.f; B.T = 300.f;
            const ECommitStatus S1 = ApplyFieldDeltaFixed(B, 10.f, 0.5f, 1.f, &K1, 0, true);
            const uint64_t Rev = AtomicLedger().CurrentRevision(13);
            const float U1 = B.U;
            const ECommitStatus S2 = ApplyFieldDeltaFixed(B, 10.f, 0.5f, 1.f, &K2, Rev, true);
            Check("C4_revision_advances_monotonically",
                S1 == ECommitStatus::Committed && S2 == ECommitStatus::Committed &&
                AtomicLedger().CurrentRevision(13) == 2 && B.U > U1,
                "rev=" + std::to_string((unsigned long long)AtomicLedger().CurrentRevision(13)) +
                " U1=" + f6(U1) + " U2=" + f6(B.U));
        }
        // C5: refusal may be retried (refusal != lost) — same key commits on retry.
        {
            ResetAtomicLedger();
            FRefusalRecord Rec;
            FTxnKey K{17, 1, 0};
            const FCommitResult R1 = CommitAtomic(100.f, -500.f, HModel::CanonRejectAtomic, Rec, &K);
            const FCommitResult R2 = CommitAtomic(100.f, 50.f, HModel::CanonRejectAtomic, Rec, &K);
            Check("C5_refusal_retry_same_key_commits",
                R1.Status == ECommitStatus::Refused && R2.Status == ECommitStatus::Committed &&
                R2.NewEnergyJ == 150.f && Rec.RefusedEvents == 1 && Rec.RefusedRequestJ == 500.0 &&
                AtomicLedger().CurrentRevision(17) == 1,
                "new=" + f6(R2.NewEnergyJ) + " rev=" +
                std::to_string((unsigned long long)AtomicLedger().CurrentRevision(17)));
        }
        // C6: bounded ledger fails closed when full.
        {
            ResetAtomicLedger();
            FRefusalRecord Rec;
            int Refused = 0, Committed = 0;
            for (int i = 0; i < FAtomicLedger::MaxEntries + 10; ++i)
            {
                FTxnKey K{100 + uint64_t(i), 1, 0};
                const FCommitResult R = CommitAtomic(1000.f, 1.f, HModel::CanonRejectAtomic, Rec, &K);
                if (R.Status == ECommitStatus::Committed) ++Committed;
                else if (R.Status == ECommitStatus::Refused) ++Refused;
            }
            Check("C6_bounded_ledger_fails_closed",
                Committed == FAtomicLedger::MaxEntries && Refused == 10 &&
                AtomicLedger().EntryCount == FAtomicLedger::MaxEntries &&
                AtomicLedger().LedgerFullEvents == 10,
                "committed=" + std::to_string(Committed) + " refused=" + std::to_string(Refused) +
                " entries=" + std::to_string(AtomicLedger().EntryCount));
        }
        // G1: generation separates a restored body from a pre-restore transaction.
        {
            ResetAtomicLedger();
            FRefusalRecord Rec;
            FTxnKey KG{21, 1, 0};
            const FCommitResult R1 = CommitAtomic(1000.f, 100.f, HModel::CanonRejectAtomic, Rec, &KG);
            FTxnKey KG2{21, 1, 1};
            const FCommitResult R2 = CommitAtomic(1000.f, 100.f, HModel::CanonRejectAtomic, Rec, &KG2);
            Check("G1_generation_separates_restored_txn",
                R1.Status == ECommitStatus::Committed && R2.Status == ECommitStatus::Committed &&
                AtomicLedger().CurrentRevision(21) == 2,
                "rev=" + std::to_string((unsigned long long)AtomicLedger().CurrentRevision(21)));
        }
        // A5: field-delta call site accepted dQ = m*cp*dT (J) advances the state once.
        {
            FBody B; B.U = 5000.f; B.T = 300.f; B.Mass = 2.f;
            const ECommitStatus St = ApplyFieldDeltaFixed(B, 10.f, 0.5f, 2.f);
            const float dQ = 2.f * CpModel(B) * (10.f * 0.5f);
            Check("A5_fielddelta_commit_once_exact_units",
                St == ECommitStatus::Committed && B.U == 5000.f + dQ,
                "U=" + f6(B.U) + " expected=" + f6(5000.0 + double(dQ)));
        }
        // B1: contact reaction commits BOTH sides atomically (exothermic +dT).
        {
            FBody A; A.U = 5000.f; A.T = 300.f; A.Progress = 1.f;
            FBody B; B.U = 5000.f; B.T = 300.f; B.Mass = 2.f;
            const FPairOut R = ApplyContactReactionFixed(A, B, 25.f, 25.f);
            Check("B1_pair_commit_both_sides_atomic",
                R.Status == ECommitStatus::Committed && A.U > 5000.f && B.U > 5000.f,
                "UA=" + f6(A.U) + " UB=" + f6(B.U) + " appliedA=" + f6(R.AppliedA) + " appliedB=" + f6(R.AppliedB));
        }
    }
    else
    {
        // Legacy default: bit-identical arithmetic, clamp telemetry intact, lazy init preserved.
        {
            FRefusalRecord Rec;
            int diffs = 0;
            const float vals[] = {0.f, 1.f, 100.f, 1e6f, -1.f, -100.f, 1e30f, -1e30f};
            for (float U : vals) for (float Q : vals)
            {
                const float Ref = (0.f > (U + Q)) ? 0.f : (U + Q); // Alpha05 FMath::Max(0, U+Q)
                const FCommitResult R = CommitAtomic(U, Q, HModel::LegacyClampAtZero, Rec);
                if (R.NewEnergyJ != Ref || R.Status != ECommitStatus::Committed) ++diffs;
            }
            Check("L1_legacy_bit_identical_over_grid", diffs == 0, "diffs=" + std::to_string(diffs) + "/64");
        }
        {
            FRefusalRecord Rec;
            const FCommitResult R = CommitAtomic(100.f, -1000.f, HModel::LegacyClampAtZero, Rec);
            Check("L2_legacy_clamp_telemetry_intact",
                R.Status == ECommitStatus::Committed && R.NewEnergyJ == 0.f &&
                Rec.LegacyClampEvents == 1 && Rec.LegacyLostJ == 900.0 && Rec.RefusedEvents == 0,
                "new=" + f6(R.NewEnergyJ) + " lost=" + f6(Rec.LegacyLostJ) +
                " clamp=" + std::to_string((unsigned long long)Rec.LegacyClampEvents));
        }
        {
            FBody B; B.U = 0.f; B.T = 300.f; B.Mass = 1.f;
            const float Lazy = CpModel(B) * B.T;
            const FCommitResult R = AddHeatEnergyFixed(B, 0.f);
            Check("L3_legacy_lazy_init_preserved",
                R.Status == ECommitStatus::Committed && R.NewEnergyJ == Lazy && B.U == Lazy,
                "U=" + f6(B.U) + " lazy=" + f6(Lazy));
        }
        {
            FBody A; A.U = 5000.f; A.T = 300.f;
            FBody B; B.U = 5000.f; B.T = 300.f;
            const FPairOut R = ApplyContactReactionFixed(A, B, 25.f, 25.f);
            Check("L4_legacy_pair_commit_unchanged",
                R.Status == ECommitStatus::Committed && A.U > 5000.f && B.U > 5000.f,
                "UA=" + f6(A.U) + " UB=" + f6(B.U));
        }
    }
    std::printf("SUMMARY pass=%d fail=%d model=%s\n", Pass, Fail, bCanon ? "canon" : "legacy");
    return Fail ? 1 : 0;
}
