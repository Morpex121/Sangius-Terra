// IMP2-04B driver: fixes for A's review (P0-1 two-phase receipt, P0-2 durable seam, P1/P2).
// Compiled against the REAL branch headers. UE call-sites modelled line-for-line.
#include "MaterialHeatDebitContract.h"
#include "MaterialConductivityContract.h"
#include <cstdio>
#include <cmath>
#include <limits>
#include <string>
#include <vector>
using namespace MaterialHeatDebitContract;
using CM = MaterialConductivityContract::EModel;
using MM = MagicalConductivityContract::EModel;
static int Pass = 0, Fail = 0;
static void Check(const char* id, bool ok, const std::string& d)
{ if (ok) ++Pass; else ++Fail; std::printf("%s %s | %s\n", ok ? "PASS" : "FAIL", id, d.c_str()); }
static std::string S(float v) { char b[64]; std::snprintf(b, sizeof(b), "%.6g", v); return b; }

// Line-for-line model of the new two-phase ApplyContactReactionImpl call-site.
struct FBody { float U = 100.f; float Progress = 1.f; };
static int ApplyContact(FBody& A, FBody& B, float HeatA, float HeatB, FTxnKey Key,
    bool bCrashAfterReserve, bool bCrashAfterWrite, float& OutAppliedSum)
{
    FReservation Res;
    const ECommitStatus St = ReservePairAtomic(A.U, HeatA, B.U, HeatB, EModel::CanonRejectAtomic,
        ProcessRecord(), Key, Res);
    if (St == ECommitStatus::Duplicate) return (int)St;
    if (St != ECommitStatus::Pending) return (int)St;
    if (bCrashAfterReserve) return (int)ECommitStatus::Pending; // died before the write
    if (!EffectMatchesEnergy(A.U, Res, false)) { A.U = Res.NewEnergyA; OutAppliedSum += Res.AppliedA; }
    if (!EffectMatchesEnergy(B.U, Res, true)) { B.U = Res.NewEnergyB; OutAppliedSum += Res.AppliedB; }
    if (bCrashAfterWrite) return (int)ECommitStatus::Pending; // died before finalize
    if (!FinalizeApplied(Key)) return (int)ECommitStatus::Refused;
    A.Progress = 0.f;
    return (int)ECommitStatus::Committed;
}

int main()
{
    const float NaN = std::numeric_limits<float>::quiet_NaN();
    const float Inf = std::numeric_limits<float>::infinity();

    // ===== P0-1: crash between receipt and effect must NOT lose the effect =====
    {
        ResetAtomicLedger();
        FBody A, B; FTxnKey K{51, 1, 0}; float Ap1 = 0.f, Ap2 = 0.f;
        const int S1 = ApplyContact(A, B, 400.f, 600.f, K, true, false, Ap1);  // crash after reserve
        const float UCrash = A.U;
        const int S2 = ApplyContact(A, B, 400.f, 600.f, K, false, false, Ap2); // replay
        // reserve does NOT write the body; replay is Pending and applies exactly once
        Check("P0_1_crash_after_reserve_replay_applies_once",
            S1 == (int)ECommitStatus::Pending && UCrash == 100.f &&
            S2 == (int)ECommitStatus::Committed && A.U == 500.f && B.U == 700.f &&
            Ap1 == 0.f && std::fabs(Ap2 - 1000.0) < 1e-3,
            "s1=" + std::to_string(S1) + " Ucrash=" + S(A.U) + " s2=" + std::to_string(S2) +
            " A=" + S(A.U) + " B=" + S(B.U) + " applied=" + S(Ap2));
        // and a third replay is Duplicate with no second write
        float Ap3 = 0.f;
        const int S3 = ApplyContact(A, B, 400.f, 600.f, K, false, false, Ap3);
        Check("P0_1_third_replay_duplicate_no_double_write",
            S3 == (int)ECommitStatus::Duplicate && A.U == 500.f && Ap3 == 0.f,
            "s3=" + std::to_string(S3) + " A=" + S(A.U) + " applied=" + S(Ap3));
    }
    {
        // crash AFTER the write but BEFORE finalize: replay must not double-apply
        ResetAtomicLedger();
        FBody A, B; FTxnKey K{52, 1, 0}; float Ap1 = 0.f, Ap2 = 0.f;
        const int S1 = ApplyContact(A, B, 400.f, 600.f, K, false, true, Ap1);
        const float U1 = A.U;
        const int S2 = ApplyContact(A, B, 400.f, 600.f, K, false, false, Ap2);
        Check("P0_1_crash_after_write_before_finalize_no_double_apply",
            S1 == (int)ECommitStatus::Pending && U1 == 500.f &&
            S2 == (int)ECommitStatus::Committed && A.U == 500.f && B.U == 700.f && Ap2 == 0.f,
            "s1=" + std::to_string(S1) + " U1=" + S(U1) + " s2=" + std::to_string(S2) +
            " A=" + S(A.U) + " applied2=" + S(Ap2));
    }
    {
        // abort frees the key: a refused/crashed reservation is not a fake receipt
        ResetAtomicLedger();
        FReservation R;
        FTxnKey K{53, 1, 0};
        const ECommitStatus St = ReserveAtomic(100.f, 400.f, EModel::CanonRejectAtomic, ProcessRecord(), K, R);
        const bool Ab = AbortReserved(K);
        const ECommitStatus St2 = ReserveAtomic(100.f, 400.f, EModel::CanonRejectAtomic, ProcessRecord(), K, R);
        Check("P0_1_abort_releases_key_and_replay_is_pending_not_duplicate",
            St == ECommitStatus::Pending && Ab && St2 == ECommitStatus::Pending && R.bValid && R.NewEnergyA == 500.f,
            "reserve=" + std::to_string((int)St) + " abort=" + std::to_string((int)Ab) +
            " again=" + std::to_string((int)St2) + " target=" + S(R.NewEnergyA));
        // finalize only after the write; before finalize the ledger has a Pending entry, no Committed
        const bool F1 = FinalizeApplied(K);
        const ECommitStatus St3 = ReserveAtomic(100.f, 400.f, EModel::CanonRejectAtomic, ProcessRecord(), K, R);
        Check("P0_1_finalize_turns_pending_into_duplicate",
            F1 && St3 == ECommitStatus::Duplicate,
            "finalize=" + std::to_string((int)F1) + " after=" + std::to_string((int)St3));
    }

    // ===== P0-2: durable seam is fail-closed; no false cross-restart claim =====
    {
        ResetAtomicLedger();
        FTxnKey K{61, 1, 0};
        const ECommitStatus NoAdapter = CheckDurableBeforeCommit(K);
        Check("P0_2_no_durable_adapter_fails_closed",
            !bDurableReceiptWired() && NoAdapter == ECommitStatus::Refused,
            "wired=" + std::to_string((int)bDurableReceiptWired()) + " status=" + std::to_string((int)NoAdapter));
    }
    {
        // simulated A adapter: Applied state -> Duplicate, NotApplied -> Pending (proceed)
        struct FAdapter : IDurableReceiptAdapter
        {
            EDurableState State = EDurableState::Applied;
            int Writes = 0;
            EDurableState QueryApplied(const FTxnKey&) override { return State; }
            bool RecordApplied(const FTxnKey&, float, float) override { ++Writes; State = EDurableState::Applied; return true; }
        } Ad;
        DurableReceiptAdapter() = &Ad;
        FTxnKey K{62, 1, 0};
        const ECommitStatus Applied = CheckDurableBeforeCommit(K);
        Ad.State = EDurableState::NotApplied;
        const ECommitStatus NotApplied = CheckDurableBeforeCommit(K);
        Ad.State = EDurableState::Unknown;
        const ECommitStatus Unknown = CheckDurableBeforeCommit(K);
        DurableReceiptAdapter() = nullptr;
        Check("P0_2_durable_adapter_applied_duplicate_notapplied_pending_unknown_refused",
            Applied == ECommitStatus::Duplicate && NotApplied == ECommitStatus::Pending && Unknown == ECommitStatus::Refused,
            "applied=" + std::to_string((int)Applied) + " notApplied=" + std::to_string((int)NotApplied) +
            " unknown=" + std::to_string((int)Unknown));
        // in-memory restart still loses dedup (A owns durable); B does NOT claim otherwise now
        ResetAtomicLedger();
        FBody A, B; FTxnKey K2{63, 1, 0}; float Ap = 0.f;
        ApplyContact(A, B, 400.f, 600.f, K2, false, false, Ap);
        const float U1 = A.U;
        ResetAtomicLedger(); // process restart: no durable receipt wired
        float Ap2 = 0.f;
        const int S2 = ApplyContact(A, B, 400.f, 600.f, K2, false, false, Ap2);
        Check("P0_2_restart_without_durable_wiring_reapplies_documented_limitation",
            S2 == (int)ECommitStatus::Committed && A.U > U1,
            "U1=" + S(U1) + " U2=" + S(A.U) + " (in-memory ledger only; durable seam not wired: A owns it)");
    }

    // ===== P1-2: same key different payload -> Conflict (not Duplicate); untagged unchanged =====
    {
        ResetAtomicLedger();
        FRefusalRecord Rec; FTxnKey K{71, 1, 0};
        const FPairCommit C1 = CommitPairAtomic(100.f, 400.f, 100.f, 600.f, EModel::CanonRejectAtomic, Rec, &K);
        const FPairCommit C2 = CommitPairAtomic(100.f, 400.f, 100.f, 999.f, EModel::CanonRejectAtomic, Rec, &K);
        const FPairCommit C3 = CommitPairAtomic(100.f, 400.f, 100.f, 600.f, EModel::CanonRejectAtomic, Rec, &K);
        Check("P1_2_same_key_different_payload_conflict_same_payload_duplicate",
            C1.Status == ECommitStatus::Committed && C2.Status == ECommitStatus::Conflict &&
            C3.Status == ECommitStatus::Duplicate && AtomicLedger().ConflictEvents == 1,
            "c1=" + std::to_string((int)C1.Status) + " c2=" + std::to_string((int)C2.Status) +
            " c3=" + std::to_string((int)C3.Status) + " conflicts=" + std::to_string((unsigned long long)AtomicLedger().ConflictEvents));
    }
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        const FCommitResult A1 = CommitAtomic(100.f, 100.f, EModel::CanonRejectAtomic, Rec);
        const FCommitResult A2 = CommitAtomic(100.f, 100.f, EModel::CanonRejectAtomic, Rec);
        Check("P1_2_untagged_path_no_ledger_entry_both_apply",
            A1.Status == ECommitStatus::Committed && A2.Status == ECommitStatus::Committed &&
            AtomicLedger().EntryCount == 0,
            "entries=" + std::to_string(AtomicLedger().EntryCount) + " (untagged: documented, no guard)");
    }

    // ===== P2-1: scope overflow fail-closed; revision not bumped without an entry =====
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        for (uint64_t Sc = 1; Sc <= 64; ++Sc)
        {
            FTxnKey K{Sc, 1, 0};
            CommitAtomic(100.f, 1.f, EModel::CanonRejectAtomic, Rec, &K);
        }
        const uint64_t Rev63Before = AtomicLedger().CurrentRevision(63);
        FTxnKey K64{65, 1, 0}; // scope table full (65th scope)
        const FCommitResult R = CommitAtomic(100.f, 1.f, EModel::CanonRejectAtomic, Rec, &K64);
        Check("P2_1_scope_table_full_fails_closed_no_aliasing",
            R.Status == ECommitStatus::Refused && AtomicLedger().CurrentRevision(63) == Rev63Before &&
            AtomicLedger().ScopeTableFullEvents >= 1,
            "status=" + std::to_string((int)R.Status) + " rev63=" + std::to_string((unsigned long long)AtomicLedger().CurrentRevision(63)) +
            " scopeFull=" + std::to_string((unsigned long long)AtomicLedger().ScopeTableFullEvents));
    }
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        for (uint64_t I = 0; I < 256; ++I) { FTxnKey K{1, I + 1, 0}; CommitAtomic(100.f, 1.f, EModel::CanonRejectAtomic, Rec, &K); }
        const uint64_t RevBefore = AtomicLedger().CurrentRevision(1);
        FTxnKey KOver{1, 999, 0};
        const FCommitResult R = CommitAtomic(100.f, 1.f, EModel::CanonRejectAtomic, Rec, &KOver);
        Check("P2_1_entry_table_full_refused_revision_unchanged",
            R.Status == ECommitStatus::Refused && AtomicLedger().CurrentRevision(1) == RevBefore &&
            AtomicLedger().EntryCount == 256,
            "revBefore=" + std::to_string((unsigned long long)RevBefore) + " revAfter=" +
            std::to_string((unsigned long long)AtomicLedger().CurrentRevision(1)) + " entries=" + std::to_string(AtomicLedger().EntryCount));
    }

    // ===== P2-3 / P2-4: migration validation, roundtrip, NaN comment =====
    {
        float Out = 0.f;
        const bool Neg = MaterialConductivityContract::CanonRoundTripStable(-5.f, 0.5f);
        const bool Nan = MaterialConductivityContract::CanonRoundTripStable(NaN, 0.5f);
        const bool InfB = MaterialConductivityContract::CanonRoundTripStable(Inf, 0.5f);
        const bool Pos = MaterialConductivityContract::CanonRoundTripStable(58.f, 0.5f);
        const auto AN = MaterialConductivityContract::AnalyzeMigration(NaN, 0.5f);
        Check("P2_3_roundtrip_not_tautology_and_analyze_fail_closed",
            !Neg && !Nan && !InfB && Pos && !AN.bValid,
            "pos=" + std::to_string((int)Pos) + " nan=" + std::to_string((int)Nan) + " validNaN=" + std::to_string((int)AN.bValid));
        const bool A1 = MaterialConductivityContract::TryMigrateLegacyToCanon(55.1f, 0.5f, -5.f, true, Out);
        const bool A2 = MaterialConductivityContract::TryMigrateLegacyToCanon(9999.f, 0.5f, 58.f, true, Out);
        const bool A3 = MaterialConductivityContract::TryMigrateLegacyToCanon(55.1f, 0.5f, 58.f, true, Out);
        Check("P2_3_migration_refuses_impossible_inputs_accepts_consistent",
            !A1 && !A2 && A3 && Out == 58.f,
            "negBaseline=" + std::to_string((int)A1) + " inconsistent=" + std::to_string((int)A2) + " ok=" + std::to_string((int)A3));
        const float MagNaN = MagicalConductivityContract::EffectiveSigma(2.f, NaN, MM::LegacyHalvedAtFullOx);
        Check("P2_4_magical_legacy_nan_is_half_base_comment_corrected",
            MagNaN == 1.f, "magicalLegacy(NaN ox)=" + S(MagNaN) + " (comment now says 0.5*base, not propagates)");
    }

    // ===== P1-1: step invariance honest check (same total request, different splitting) =====
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        const FCommitResult OneShot = CommitAtomic(100.f, -1000.f, EModel::CanonRejectAtomic, Rec);
        float U = 100.f; int Commits = 0;
        for (int I = 0; I < 100; ++I)
        {
            const FCommitResult R = CommitAtomic(U, -10.f, EModel::CanonRejectAtomic, Rec);
            if (R.Status == ECommitStatus::Committed) { U = R.NewEnergyJ; ++Commits; }
        }
        Check("P1_1_step_size_changes_outcome_documented_not_an_invariant",
            OneShot.Status == ECommitStatus::Refused && Commits == 10 && U == 0.f,
            "oneshot=" + std::to_string((int)OneShot.Status) + " commits100x=" + std::to_string(Commits) +
            " finalU=" + S(U) + " (documented: depends on request magnitude; no invariant claimed)");
    }

    // ===== regressions: NaN/Inf canon refusal, legacy clamp, R-05 magic =====
    {
        FRefusalRecord Rec;
        const FDebit DN = ApplyRecorded(NaN, 10.f, EModel::CanonRejectAtomic, Rec);
        const FDebit DI = ApplyRecorded(100.f, Inf, EModel::CanonRejectAtomic, Rec);
        const FDebit DO = ApplyRecorded(3.0e38f, 3.0e38f, EModel::CanonRejectAtomic, Rec);
        Check("REG_canon_nan_inf_overflow_refused",
            DN.bRejected && DI.bRejected && DO.bRejected, "nan/inf/overflow rejected");
        const FDebit DL = ApplyRecorded(100.f, -1000.f, EModel::LegacyClampAtZero, Rec);
        const double Lost = OracleLostJoules(100.0, -1000.0);
        Check("REG_legacy_clamp_unchanged", DL.NewEnergyJ == 0.f && std::fabs(Rec.LegacyLostJ - Lost) < 1e-3,
            "legacyNew=" + S(DL.NewEnergyJ) + " lost=" + S((float)Rec.LegacyLostJ));
        const float M = MagicalConductivityContract::EffectiveSigma(2.f, 0.5f, MM::LegacyHalvedAtFullOx);
        const float E = MaterialConductivityContract::EffectiveSigma(1.f, 0.5f, CM::LegacyDoubleMultiplier);
        const float EC = MaterialConductivityContract::EffectiveSigma(1.f, 0.5f, CM::CanonLinearFromBaseline);
        Check("REG_magical_independent_electrical", M == 1.5f && E == 0.5f && std::fabs(double(EC) - 0.95) < 1e-6,
            "magical=" + S(M) + " elecLegacy=" + S(E) + " elecCanon=" + S(EC));
    }
    std::printf("SUMMARY pass=%d fail=%d\n", Pass, Fail);
    return Fail ? 1 : 0;
}
