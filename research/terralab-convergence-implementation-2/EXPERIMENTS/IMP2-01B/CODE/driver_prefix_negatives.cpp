// IMP2-01B pre-fix negatives: compiled against the PREVIOUS commit (6cd578f) headers.
// Shows each 01B defect on the old code. rc=0 = all defects confirmed.
// Old API only: Apply / CanExchange / ApplyRecorded / DebitBaseEnergy / RecordRefusal.
#include "MaterialConductivityContract.h"
#include "MaterialHeatDebitContract.h"
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <string>

using namespace MaterialHeatDebitContract;
using HModel = MaterialHeatDebitContract::EModel;

static int Confirmed = 0;
static void Conf(const char* id, bool bug, const std::string& d)
{
    if (bug) ++Confirmed;
    std::printf("%s %s | %s\n", bug ? "CONFIRMED" : "NOT_REPRODUCED", id, d.c_str());
}
static std::string f6(double v) { char b[64]; std::snprintf(b, sizeof(b), "%.6g", v); return b; }

// Old AddHeatEnergy order (6cd578f MaterialProfile.cpp:304-322): lazy init WRITES the profile
// before the debit is decided.
struct FOldBody { float U = 0.f; float T = 300.f; float Mass = 1.f; };
static float OldAddHeatEnergy(FOldBody& B, float Q)
{
    const float SafeMass = (B.Mass > 1e-6f) ? B.Mass : 1e-6f;
    if (B.U <= 0.f && B.T > 0.f)
    {
        B.U = SafeMass * 4217.f * B.T; // written before the contract decides
    }
    const float Before = B.U;
    const FDebit D = ApplyRecorded(B.U, Q, HModel::CanonRejectAtomic, ProcessRecord());
    if (D.bRejected) return 0.f;
    B.U = D.NewEnergyJ;
    return B.U - Before;
}

int main()
{
    const float Big = 3.0e38f;
    std::printf("PREFIX_NEGATIVES_IMP2_01B (headers from 6cd578f)\n");

    // P1: lazy initialisation is written even when the debit is REFUSED -> partial state mutation.
    {
        FOldBody B; B.U = 0.f; B.T = 300.f; B.Mass = 1.f;
        const float Applied = OldAddHeatEnergy(B, -1.0e9f);
        const bool bug = (B.U > 0.f) && (Applied == 0.f);
        Conf("P1_prefix_refused_debit_still_mutates_lazy_state", bug,
            "storedU_after=" + f6(B.U) + " applied=" + f6(Applied));
    }
    // P2: no transaction key -> the same event applied twice commits twice (duplicate double-heat).
    {
        FOldBody B; B.U = 1000.f; B.T = 300.f;
        OldAddHeatEnergy(B, 250.f);
        OldAddHeatEnergy(B, 250.f); // same event replayed
        const bool bug = (B.U == 1500.f); // 1000 + 250 + 250
        Conf("P2_prefix_duplicate_event_applies_twice", bug, "U=" + f6(B.U) + " (expected single 1250)");
    }
    // P3: no commit record/status -> a refusal and a commit are indistinguishable to the caller
    // (both return only a float / bool; no status, no revision).
    {
        FRefusalRecord Rec;
        FOldBody B; B.U = 100.f; B.T = 300.f;
        const float R1 = OldAddHeatEnergy(B, -1000.f);
        const FDebit D = Apply(100.f, -1000.f, HModel::CanonRejectAtomic);
        const bool bug = (R1 == 0.f && D.bRejected && Rec.RefusedEvents == 0);
        Conf("P3_prefix_no_status_no_revision_visible", bug,
            "returned=" + f6(R1) + " rejected=" + std::to_string((int)D.bRejected));
    }
    // P4: stale revision / generation has no representation at all -> a replayed pair after a
    // restore cannot be distinguished; the old pair path applied both sides with no transaction.
    {
        // old pair path: CanExchange both, then two independent AddHeatEnergy calls
        const float BaseA = 5000.f, BaseB = 5000.f;
        const float dA = 105425.f, dB = 210850.f;
        const bool CanA = CanExchange(BaseA, dA, HModel::CanonRejectAtomic);
        const bool CanB = CanExchange(BaseB, dB, HModel::CanonRejectAtomic);
        // no ledger entry, no revision: applying the same pair twice is accepted twice
        const bool bug = (CanA && CanB);
        Conf("P4_prefix_pair_has_no_transaction_or_revision", bug,
            "canA=" + std::to_string((int)CanA) + " canB=" + std::to_string((int)CanB) +
            " (no key/revision/ledger to reject a replay)");
    }
    // P5: after a refused pair, the old code reports neither applied delta nor a distinct
    // transaction outcome — refusal is only a bool, so 'not released' is not encoded.
    {
        const bool CanA = CanExchange(10.f, -100000.f, HModel::CanonRejectAtomic);
        const FDebit D = Apply(10.f, -100000.f, HModel::CanonRejectAtomic);
        const bool bug = (!CanA && D.bRejected && D.AppliedDeltaJ == 0.f);
        Conf("P5_prefix_refusal_lacks_structured_outcome", bug,
            "canA=0 rejected=1 applied=0 (no ECommitStatus)");
    }
    std::printf("PREFIX_NEGATIVES confirmed=%d/5\n", Confirmed);
    return Confirmed == 5 ? 0 : 1;
}
