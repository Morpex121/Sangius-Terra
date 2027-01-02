// IMP2-03A review probe (agent A) — adversarial checks against the 02B snapshot headers.
// Real contract headers from the 02B snapshot are included unmodified:
//   REVIEW/MaterialHeatDebitContract.h, REVIEW/MaterialConductivityContract.h
// The probes below reproduce the exact call sequences the 02B driver claims to test,
// plus the sequences it does NOT test. No claim of UE/GPU/Windows.
#include "MaterialHeatDebitContract.h"
#include "MaterialConductivityContract.h"
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <string>
#include <thread>
#include <vector>

using namespace MaterialHeatDebitContract;
using HModel = MaterialHeatDebitContract::EModel;
using CM = MaterialConductivityContract::EModel;
using MM = MagicalConductivityContract::EModel;

static int Pass = 0, Fail = 0;
static void Check(const char* id, bool ok, const std::string& d)
{
    if (ok) ++Pass; else ++Fail;
    std::printf("%s %s | %s\n", ok ? "PASS" : "FAIL", id, d.c_str());
}
static std::string f6(double v) { char b[64]; std::snprintf(b, sizeof(b), "%.9g", v); return b; }
static const char* St(ECommitStatus S)
{
    switch (S)
    {
    case ECommitStatus::Committed: return "Committed";
    case ECommitStatus::Refused: return "Refused";
    case ECommitStatus::Duplicate: return "Duplicate";
    case ECommitStatus::StaleRevision: return "StaleRevision";
    }
    return "?";
}

int main()
{
    const float NaN = std::numeric_limits<float>::quiet_NaN();
    const float Inf = std::numeric_limits<float>::infinity();

    // ================= P-A: idempotency across restart (ledger is a function-local static) ======
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        FTxnKey K{7, 1, 0};
        const FCommitResult R1 = CommitAtomic(1000.f, 100.f, HModel::CanonRejectAtomic, Rec, &K);
        // Simulated process restart: the only state the contract owns is the static ledger.
        ResetAtomicLedger();
        const FCommitResult R2 = CommitAtomic(1100.f, 100.f, HModel::CanonRejectAtomic, Rec, &K);
        const bool bRepro = (R1.Status == ECommitStatus::Committed) && (R2.Status == ECommitStatus::Committed);
        Check("P-A_restart_replay_reapplies_same_key", bRepro,
            "first=" + std::string(St(R1.Status)) + " second=" + std::string(St(R2.Status)) +
            " secondNew=" + f6(R2.NewEnergyJ) + " (expected Duplicate/1100 by contract)");
    }

    // ================= P-B: same key + DIFFERENT payload must be Conflict, not Duplicate ========
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        FTxnKey K{9, 1, 0};
        const FCommitResult R1 = CommitAtomic(1000.f, 100.f, HModel::CanonRejectAtomic, Rec, &K);
        const FCommitResult R2 = CommitAtomic(1000.f, 999.f, HModel::CanonRejectAtomic, Rec, &K);
        Check("P-B_same_key_different_payload_reported_as_Duplicate", R2.Status == ECommitStatus::Duplicate,
            "second=" + std::string(St(R2.Status)) + " storedNew=" + f6(R2.NewEnergyJ) +
            " requestedHeat=999 -> different payload silently folded into Duplicate");
    }

    // ================= P-C: step-size dependence of the refusal decision (same total request) ===
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        // Total request -1000 J at U=100 J, canon model.
        const FCommitResult OneShot = CommitAtomic(100.f, -1000.f, HModel::CanonRejectAtomic, Rec);
        float U = 100.f; int Commits = 0; float Applied = 0.f;
        for (int i = 0; i < 100; ++i)
        {
            const FCommitResult F = CommitAtomic(U, -10.f, HModel::CanonRejectAtomic, Rec);
            if (F.Status == ECommitStatus::Committed) { U = F.NewEnergyJ; ++Commits; Applied += F.AppliedDeltaJ; }
        }
        Check("P-C_step_size_changes_outcome_for_equal_total_request",
            OneShot.Status == ECommitStatus::Refused && Commits > 0 && U == 0.f,
            "oneShot(-1000)=" + std::string(St(OneShot.Status)) + " newU=" + f6(OneShot.NewEnergyJ) +
            " | 100x(-10): commits=" + std::to_string(Commits) + " appliedTotal=" + f6(Applied) + " finalU=" + f6(U));
    }

    // ================= P-D: 02B's own step_size_consistent_decision test is not a step invariant =
    {
        // Reproduce exactly what the 02B driver asserts.
        FRefusalRecord Rec;
        const FPairCommit Big = CommitPairAtomic(100.f, -1000.f, 100.f, -1000.f, HModel::CanonRejectAtomic, Rec);
        const FPairCommit Small = CommitPairAtomic(100.f, -10.f, 100.f, -10.f, HModel::CanonRejectAtomic, Rec);
        Check("P-D_02B_test_compares_different_requests_not_step_sizes",
            Big.Status == ECommitStatus::Refused && Small.Status == ECommitStatus::Committed,
            "bigRequest=1000J->" + std::string(St(Big.Status)) + " smallRequest=10J->" + std::string(St(Small.Status)) +
            " (two different magnitudes, not one request at two step sizes)");
    }

    // ================= P-E: scope table overflow aliases the last scope's revision =============
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        for (uint64_t S = 0; S < 64; ++S)
        {
            FTxnKey K{S, 1, 0};
            CommitAtomic(100.f, 1.f, HModel::CanonRejectAtomic, Rec, &K);
        }
        const uint64_t Rev63Before = AtomicLedger().CurrentRevision(63);
        FTxnKey Over{64, 1, 0};
        const FCommitResult R = CommitAtomic(100.f, 1.f, HModel::CanonRejectAtomic, Rec, &Over);
        const uint64_t Rev63After = AtomicLedger().CurrentRevision(63);
        const uint64_t Rev64 = AtomicLedger().CurrentRevision(64);
        Check("P-E_scope_overflow_aliases_last_scope",
            R.Status == ECommitStatus::Committed && Rev63After != Rev63Before,
            "scope63 rev " + std::to_string(Rev63Before) + "->" + std::to_string(Rev63After) +
            " after commit to scope64; CurrentRevision(64)=" + std::to_string(Rev64) +
            " ScopeTableFullEvents=" + std::to_string(AtomicLedger().ScopeTableFullEvents) +
            " R.Revision=" + std::to_string(R.Revision));
    }

    // ================= P-F: ledger entry table full -> fail-closed (documented) ================
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        int Committed = 0, Refused = 0;
        for (uint64_t I = 0; I < 300; ++I)
        {
            FTxnKey K{1, I + 1, 0};
            const FCommitResult R = CommitAtomic(100.f, 1.f, HModel::CanonRejectAtomic, Rec, &K);
            if (R.Status == ECommitStatus::Committed) ++Committed; else if (R.Status == ECommitStatus::Refused) ++Refused;
        }
        Check("P-F_entry_table_full_fails_closed", Committed == 256 && Refused == 44,
            "committed=" + std::to_string(Committed) + " refused=" + std::to_string(Refused) +
            " LedgerFullEvents=" + std::to_string(AtomicLedger().LedgerFullEvents));
    }

    // ================= P-G: untagged production path has no guard at all =======================
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        // Untagged overload == what AddHeatEnergy / ApplyFieldDelta / ApplyContactReaction use.
        const FCommitResult A = CommitAtomic(1000.f, 100.f, HModel::CanonRejectAtomic, Rec);
        const FCommitResult B = CommitAtomic(1000.f, 100.f, HModel::CanonRejectAtomic, Rec);
        Check("P-G_untagged_path_no_duplicate_guard_no_ledger_entry",
            A.Status == ECommitStatus::Committed && B.Status == ECommitStatus::Committed &&
            AtomicLedger().EntryCount == 0,
            "call1=" + std::string(St(A.Status)) + " call2=" + std::string(St(B.Status)) +
            " entries=" + std::to_string(AtomicLedger().EntryCount) +
            " (two identical requests both apply: 200 J total)");
    }

    // ================= P-H: Duplicate does not reconcile a stale caller state ==================
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        FTxnKey K{11, 1, 0};
        const FCommitResult R1 = CommitAtomic(1000.f, 100.f, HModel::CanonRejectAtomic, Rec, &K);
        // caller wrote 1100 into the body; then the body is restored from a save (1000) while
        // the in-process ledger still holds the key. Replay of the same event:
        const FCommitResult R2 = CommitAtomic(1000.f, 100.f, HModel::CanonRejectAtomic, Rec, &K);
        // ApplyContactReactionImpl: status != Committed -> return, NO write.
        Check("P-H_duplicate_returns_recorded_energy_but_caller_writes_nothing",
            R1.Status == ECommitStatus::Committed && R2.Status == ECommitStatus::Duplicate &&
            R2.NewEnergyJ == 1100.f,
            "duplicateNewEnergy=" + f6(R2.NewEnergyJ) + " appliedDelta=" + f6(R2.AppliedDeltaJ) +
            " -> a body restored at 1000 stays 1000 while the ledger says 1100");
    }

    // ================= P-I: NaN / Inf handling, canon fail-closed ==============================
    {
        FRefusalRecord Rec;
        const FCommitResult NaNBase = CommitAtomic(NaN, 10.f, HModel::CanonRejectAtomic, Rec);
        const FCommitResult NaNHeat = CommitAtomic(100.f, NaN, HModel::CanonRejectAtomic, Rec);
        const FCommitResult InfHeat = CommitAtomic(100.f, Inf, HModel::CanonRejectAtomic, Rec);
        const FCommitResult Overflow = CommitAtomic(3.0e38f, 3.0e38f, HModel::CanonRejectAtomic, Rec);
        const FCommitResult NegOver = CommitAtomic(100.f, -Inf, HModel::CanonRejectAtomic, Rec);
        const bool bAll = NaNBase.Status == ECommitStatus::Refused && NaNHeat.Status == ECommitStatus::Refused &&
            InfHeat.Status == ECommitStatus::Refused && Overflow.Status == ECommitStatus::Refused &&
            NegOver.Status == ECommitStatus::Refused;
        Check("P-I_canon_fail_closed_nonfinite_and_overflow", bAll,
            "NaNBase=" + std::string(St(NaNBase.Status)) + " NaNHeat=" + std::string(St(NaNHeat.Status)) +
            " InfHeat=" + std::string(St(InfHeat.Status)) + " overflow=" + std::string(St(Overflow.Status)) +
            " -Inf=" + std::string(St(NegOver.Status)));
        // legacy must propagate NaN exactly as Alpha05 (documented, not a defect)
        const FCommitResult LegacyNaN = CommitAtomic(NaN, 10.f, HModel::LegacyClampAtZero, Rec);
        Check("P-I_legacy_nan_propagates_as_documented",
            LegacyNaN.Status == ECommitStatus::Committed && std::isnan(LegacyNaN.NewEnergyJ),
            "status=" + std::string(St(LegacyNaN.Status)) + " new=" + f6(LegacyNaN.NewEnergyJ));
        // canon pair: one bad side refuses both
        const FPairCommit P = CommitPairAtomic(1000.f, 10.f, NaN, -5.f, HModel::CanonRejectAtomic, Rec);
        Check("P-I_canon_pair_one_bad_side_refuses_both",
            P.Status == ECommitStatus::Refused && P.AppliedA == 0.f && P.AppliedB == 0.f && P.NewEnergyA == 1000.f,
            "status=" + std::string(St(P.Status)) + " appliedA=" + f6(P.AppliedA) + " newA=" + f6(P.NewEnergyA));
    }

    // ================= P-J: both sides failing is attributed to side A only ====================
    {
        FRefusalRecord Rec;
        const FPairCommit P = CommitPairAtomic(100.f, -1000.f, 100.f, -1000.f, HModel::CanonRejectAtomic, Rec);
        Check("P-J_both_sides_fail_second_side_not_recorded",
            P.Status == ECommitStatus::Refused && Rec.RefusedSecondSideEvents == 0 && Rec.RefusedRequestBJ == 0.0,
            "pairEvents=" + std::to_string((unsigned long long)Rec.RefusedPairEvents) +
            " secondSide=" + std::to_string((unsigned long long)Rec.RefusedSecondSideEvents) +
            " reqA=" + f6(Rec.RefusedRequestAJ) + " reqB=" + f6(Rec.RefusedRequestBJ) +
            " (both sides asked -1000, reqB not recorded)");
    }

    // ================= P-K: refusal double-counts in RefusedEvents and RefusedPairEvents ======
    {
        FRefusalRecord Rec;
        CommitPairAtomic(100.f, -1000.f, 100.f, -1000.f, HModel::CanonRejectAtomic, Rec);
        Check("P-K_pair_refusal_counted_in_both_counters",
            Rec.RefusedEvents == 1 && Rec.RefusedPairEvents == 1,
            "RefusedEvents=" + std::to_string((unsigned long long)Rec.RefusedEvents) +
            " RefusedPairEvents=" + std::to_string((unsigned long long)Rec.RefusedPairEvents) +
            " -> summing the two counters double counts one refusal");
    }

    // ================= P-L: migration helper accepts impossible/negative baseline ==============
    {
        float Out = 123.f;
        const bool NegBase = MaterialConductivityContract::TryMigrateLegacyToCanon(55.1f, 0.5f, -5.f, true, Out);
        const float OutNeg = Out;
        Out = 123.f;
        const bool BigStored = MaterialConductivityContract::TryMigrateLegacyToCanon(9999.f, 0.5f, 58.f, true, Out);
        const float OutBig = Out;
        Out = 123.f;
        const bool OxNaN = MaterialConductivityContract::TryMigrateLegacyToCanon(55.1f, NaN, 58.f, true, Out);
        Check("P-L_migration_accepts_negative_baseline_and_inconsistent_stored",
            NegBase && OutNeg == -5.f && BigStored && OutBig == 58.f && !OxNaN,
            "negBaseline accepted=" + std::to_string((int)NegBase) + " out=" + f6(OutNeg) +
            " | stored9999 accepted=" + std::to_string((int)BigStored) + " out=" + f6(OutBig) +
            " | oxNaN accepted=" + std::to_string((int)OxNaN));
    }

    // ================= P-M: CanonRoundTripStable is a tautology ================================
    {
        const bool OnNaN = MaterialConductivityContract::CanonRoundTripStable(NaN, 0.5f);
        const bool OnInf = MaterialConductivityContract::CanonRoundTripStable(Inf, 0.5f);
        const bool OnNeg = MaterialConductivityContract::CanonRoundTripStable(-100.f, 0.5f);
        Check("P-M_roundtrip_stable_is_tautology_always_true", OnNaN && OnInf && OnNeg,
            "NaN=" + std::to_string((int)OnNaN) + " Inf=" + std::to_string((int)OnInf) +
            " neg=" + std::to_string((int)OnNeg) + " (same pure call compared with itself)");
    }

    // ================= P-N: legacy arithmetic unchanged vs Alpha05 formula =====================
    {
        int Diffs = 0;
        const float Es[] = {0.f, 1.f, 50.f, 100.f, 1e6f};
        const float Qs[] = {0.f, 10.f, -10.f, -100.f, -1000.f, 1000.f};
        for (float E : Es) for (float Q : Qs)
        {
            const float Old = (0.f > (E + Q)) ? 0.f : (E + Q);          // FMath::Max(0, E+Q)
            const FDebit D = MaterialHeatDebitContract::Apply(E, Q, HModel::LegacyClampAtZero);
            if (D.NewEnergyJ != Old || D.AppliedDeltaJ != (Old - E)) ++Diffs;
        }
        Check("P-N_legacy_arithmetic_matches_alpha05", Diffs == 0, "diffs=" + std::to_string(Diffs) + "/30");
    }

    // ================= P-O: ledger is a process-global static, no synchronisation ============
    {
        ResetAtomicLedger();
        const int Threads = 4, Per = 400;
        std::vector<std::thread> Ts;
        std::vector<int> Committed(Threads, 0);
        for (int T = 0; T < Threads; ++T)
        {
            Ts.emplace_back([T, &Committed, Per]()
            {
                FRefusalRecord Local;
                for (int I = 0; I < Per; ++I)
                {
                    FTxnKey K{static_cast<uint64_t>(T), static_cast<uint64_t>(I) + 1, 0};
                    const FCommitResult R = CommitAtomic(100.f, 1.f, HModel::CanonRejectAtomic, Local, &K);
                    if (R.Status == ECommitStatus::Committed) ++Committed[T];
                }
            });
        }
        for (auto& T : Ts) T.join();
        long long Total = 0; for (int C : Committed) Total += C;
        Check("P-O_tagged_concurrent_commits_ledger_inconsistent",
            Total != (long long)Threads * Per || AtomicLedger().EntryCount != Total,
            "sumCommitted=" + std::to_string(Total) + " expected=" + std::to_string(Threads * Per) +
            " EntryCount=" + std::to_string(AtomicLedger().EntryCount) +
            " LedgerFullEvents=" + std::to_string(AtomicLedger().LedgerFullEvents) +
            " (unsynchronised global ledger; ThreadSanitizer would flag the races)");
    }

    // ================= P-P: refusal must not consume the key ===================================
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        FTxnKey K{21, 1, 0};
        const FCommitResult R1 = CommitAtomic(100.f, -1000.f, HModel::CanonRejectAtomic, Rec, &K);
        const FCommitResult R2 = CommitAtomic(100.f, 50.f, HModel::CanonRejectAtomic, Rec, &K);
        Check("P-P_refused_key_is_reusable_and_commits_once",
            R1.Status == ECommitStatus::Refused && R2.Status == ECommitStatus::Committed &&
            R2.NewEnergyJ == 150.f && AtomicLedger().CurrentRevision(21) == 1,
            "r1=" + std::string(St(R1.Status)) + " r2=" + std::string(St(R2.Status)) +
            " new=" + f6(R2.NewEnergyJ) + " rev=" + std::to_string(AtomicLedger().CurrentRevision(21)));
    }

    // ================= P-Q: stale revision guard ================================================
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        FTxnKey K{31, 1, 0};
        const FCommitResult R1 = CommitAtomic(1000.f, 100.f, HModel::CanonRejectAtomic, Rec, &K, 0, true);
        FTxnKey K2{31, 2, 0};
        const FCommitResult R2 = CommitAtomic(1000.f, 100.f, HModel::CanonRejectAtomic, Rec, &K2, 0, true);
        Check("P-Q_stale_revision_refused_no_mutation",
            R1.Status == ECommitStatus::Committed && R2.Status == ECommitStatus::StaleRevision &&
            R2.AppliedDeltaJ == 0.f && R2.NewEnergyJ == 1000.f,
            "r1=" + std::string(St(R1.Status)) + " rev=" + std::to_string(R1.Revision) +
            " r2=" + std::string(St(R2.Status)) + " applied=" + f6(R2.AppliedDeltaJ));
    }

    // ================= P-R: refused transaction does not consume a revision ====================
    {
        ResetAtomicLedger();
        FRefusalRecord Rec;
        FTxnKey K{41, 1, 0};
        const FCommitResult R1 = CommitAtomic(100.f, -1000.f, HModel::CanonRejectAtomic, Rec, &K, 0, true);
        const uint64_t RevAfterRefusal = AtomicLedger().CurrentRevision(41);
        const FCommitResult R2 = CommitAtomic(100.f, 50.f, HModel::CanonRejectAtomic, Rec, &K, 0, true);
        Check("P-R_refusal_does_not_consume_revision",
            R1.Status == ECommitStatus::Refused && RevAfterRefusal == 0 &&
            R2.Status == ECommitStatus::Committed && R2.Revision == 1,
            "revAfterRefusal=" + std::to_string(RevAfterRefusal) + " r2=" + std::string(St(R2.Status)) +
            " rev=" + std::to_string(R2.Revision));
    }

    // ================= P-S: B's claimed R-05 numbers reproduce =================================
    {
        const float EC0 = 58.f;
        const float LegacyStored = MaterialConductivityContract::StoredConductivityAfterIncrement(
            EC0, 0.5f, CM::LegacyDoubleMultiplier);
        const auto A = MaterialConductivityContract::AnalyzeMigration(LegacyStored, 0.5f);
        Check("P-S_R05_numbers_reproduce",
            std::fabs(double(LegacyStored) - 55.1) < 0.01 && std::fabs(double(A.LegacySigma) - 27.55) < 0.02 &&
            std::fabs(double(A.CanonSigma) - 52.345) < 0.02 && std::fabs(A.DeltaRel - 0.9) < 0.02,
            "stored=" + f6(LegacyStored) + " legacy=" + f6(A.LegacySigma) + " canon=" + f6(A.CanonSigma) +
            " rel=" + f6(A.DeltaRel));
    }

    // ================= P-T: canonical sigma at Ox=1 is not zero (claim check) ===================
    {
        const float CanonAt1 = MaterialConductivityContract::EffectiveSigma(58.f, 1.f, CM::CanonLinearFromBaseline);
        const float LegacyAt1 = MaterialConductivityContract::EffectiveSigma(55.1f, 1.f, CM::LegacyDoubleMultiplier);
        Check("P-T_sigma_at_Ox1_legacy_zero_canon_nonzero",
            LegacyAt1 == 0.f && std::fabs(double(CanonAt1) - 52.2) < 0.05,
            "legacy=" + f6(LegacyAt1) + " canon=" + f6(CanonAt1) + " (expected 58*0.9=52.2)");
    }

    // ================= P-U: magical legacy NaN propagates (FMath::Clamp NaN->1) ================
    {
        const float MagNaN = MagicalConductivityContract::EffectiveSigma(2.f, NaN, MM::LegacyHalvedAtFullOx);
        const float MagCanonNaN = MagicalConductivityContract::EffectiveSigma(2.f, NaN, MM::CanonFailClosed);
        Check("P-U_magical_legacy_nan_gives_half_canon_zero",
            MagNaN == 1.f && MagCanonNaN == 0.f,
            "legacyNaNox=" + f6(MagNaN) + " canonNaNox=" + f6(MagCanonNaN));
    }

    // ================= P-V: legacy clamp telemetry lost-J accounting ============================
    {
        FRefusalRecord Rec;
        MaterialHeatDebitContract::ApplyRecorded(100.f, -1000.f, HModel::LegacyClampAtZero, Rec);
        const double Lost = Rec.LegacyLostJ;
        const double Oracle = MaterialHeatDebitContract::OracleLostJoules(100.0, -1000.0);
        Check("P-V_legacy_lost_joules_accounted",
            std::fabs(Lost - Oracle) < 1e-3 && Rec.LegacyClampEvents == 1,
            "lost=" + f6(Lost) + " oracle=" + f6(Oracle) + " events=" + std::to_string((unsigned long long)Rec.LegacyClampEvents));
    }

    std::printf("SUMMARY pass=%d fail=%d\n", Pass, Fail);
    return Fail ? 1 : 0;
}
