// Probe: receipt (ledger entry) is committed BEFORE the caller applies the physical effect.
// Models ApplyContactReactionImpl line-for-line (B's own driver does the same); contract code is real.
#include "MaterialHeatDebitContract.h"
#include <cstdio>
#include <string>
using namespace MaterialHeatDebitContract;

struct FBody { float U = 100.f; float Progress = 1.f; bool bFuel = true; };

static int Pass = 0, Fail = 0;
static void Check(const char* id, bool ok, const std::string& d)
{
    if (ok) ++Pass; else ++Fail;
    std::printf("%s %s | %s\n", ok ? "PASS" : "FAIL", id, d.c_str());
}

// Line-for-line model of MaterialReactions::ApplyContactReactionImpl (02B):
//   CommitPairAtomic(...) -> if (Status != Committed) return Status;   // NO write
//   if (FiredFuel) FiredFuel->ContactReactionProgress = 0.f;
//   A.ApplyCommittedEnergy(...); B.ApplyCommittedEnergy(...); bOutApplied = true;
static ECommitStatus ModelApply(FBody& A, FBody& B, float HeatA, float HeatB,
    const FTxnKey* Key, bool bCrashAfterLedger, bool& bApplied)
{
    bApplied = false;
    const FPairCommit C = CommitPairAtomic(A.U, HeatA, B.U, HeatB,
        EModel::CanonRejectAtomic, ProcessRecord(), Key);
    if (C.Status != ECommitStatus::Committed) return C.Status;   // Duplicate/Stale/Refused -> no write
    if (bCrashAfterLedger) return ECommitStatus::Committed;      // process died before the effect
    A.U = C.NewEnergyA;
    B.U = C.NewEnergyB;
    A.Progress = 0.f;
    bApplied = true;
    return C.Status;
}

int main()
{
    // 1) crash between ledger commit and physical effect -> effect lost forever
    {
        ResetAtomicLedger();
        FBody A, B;
        FTxnKey K{51, 1, 0};
        bool bAp1 = false, bAp2 = false;
        const ECommitStatus S1 = ModelApply(A, B, 400.f, 600.f, &K, true, bAp1);   // crash here
        const float UAfterCrash = A.U;
        const ECommitStatus S2 = ModelApply(A, B, 400.f, 600.f, &K, false, bAp2);  // replay after restart
        Check("receipt_committed_effect_lost_retry_is_Duplicate",
            S1 == ECommitStatus::Committed && !bAp1 && S2 == ECommitStatus::Duplicate && !bAp2 &&
            A.U == UAfterCrash && AtomicLedger().EntryCount == 1,
            "crash=" + std::string(S1 == ECommitStatus::Committed ? "Committed" : "other") +
            " applied1=" + std::to_string((int)bAp1) +
            " retry=" + std::string(S2 == ECommitStatus::Duplicate ? "Duplicate" : "other") +
            " applied2=" + std::to_string((int)bAp2) +
            " U=" + std::to_string(A.U) + " entries=" + std::to_string(AtomicLedger().EntryCount));
    }
    // 2) duplicate leaves progress at 1.0 -> the event can never re-fire nor reset
    {
        ResetAtomicLedger();
        FBody A, B;
        FTxnKey K{52, 1, 0};
        bool bAp = false;
        ModelApply(A, B, 400.f, 600.f, &K, true, bAp);
        const float P1 = A.Progress;
        bool bAp2 = false;
        ModelApply(A, B, 400.f, 600.f, &K, false, bAp2);
        Check("duplicate_does_not_reset_reaction_progress",
            P1 == 1.f && A.Progress == 1.f && !bAp2,
            "progress=" + std::to_string(A.Progress) + " (stays 1.0; next tick would fire again and hit Duplicate)");
    }
    // 3) restart replay: ledger is an in-memory static -> same key applies a second time
    {
        ResetAtomicLedger();
        FBody A, B;
        FTxnKey K{53, 1, 0};
        bool bAp = false;
        ModelApply(A, B, 400.f, 600.f, &K, false, bAp);
        const float UAfterFirst = A.U;
        ResetAtomicLedger();                                     // process restart
        bool bAp2 = false;
        const ECommitStatus S2 = ModelApply(A, B, 400.f, 600.f, &K, false, bAp2);
        Check("restart_replay_double_applies_physical_effect",
            bAp && bAp2 && S2 == ECommitStatus::Committed && A.U > UAfterFirst,
            "U_after_first=" + std::to_string(UAfterFirst) + " U_after_restart_replay=" + std::to_string(A.U) +
            " (no durable receipt; A owns durability, but 02B claims idempotency)");
    }
    std::printf("SUMMARY pass=%d fail=%d\n", Pass, Fail);
    return Fail ? 1 : 0;
}
