#include "MaterialHeatDebitContract.h"
#include <cstdio>
using namespace MaterialHeatDebitContract;
int main(){
    ResetAtomicLedger(); FRefusalRecord Rec; FTxnKey K{1, 1, 0};
    const FPairCommit C1 = CommitPairAtomic(100.f, 400.f, 100.f, 600.f, EModel::CanonRejectAtomic, Rec, &K);
    std::printf("commit1 status=%d newA=%.1f newB=%.1f\n", (int)C1.Status, C1.NewEnergyA, C1.NewEnergyB);
    const FPairCommit C2 = CommitPairAtomic(100.f, 400.f, 100.f, 600.f, EModel::CanonRejectAtomic, Rec, &K);
    std::printf("replay  status=%d newA=%.1f newB=%.1f appliedA=%.1f appliedB=%.1f\n", (int)C2.Status, C2.NewEnergyA, C2.NewEnergyB, C2.AppliedA, C2.AppliedB);
    return 0;
}
