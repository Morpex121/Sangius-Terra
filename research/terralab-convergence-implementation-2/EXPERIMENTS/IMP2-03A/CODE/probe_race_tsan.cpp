// TSan probe: the ledger and refusal record are function-local statics with no synchronisation.
#include "MaterialHeatDebitContract.h"
#include <thread>
#include <vector>
#include <cstdio>
using namespace MaterialHeatDebitContract;
int main()
{
    ResetAtomicLedger();
    std::vector<std::thread> Ts;
    for (int T = 0; T < 2; ++T)
        Ts.emplace_back([T]() {
            for (int I = 0; I < 200; ++I)
            {
                FTxnKey K{static_cast<uint64_t>(T), static_cast<uint64_t>(I) + 1, 0};
                CommitAtomic(100.f, 1.f, EModel::CanonRejectAtomic, ProcessRecord(), &K);
            }
        });
    for (auto& T : Ts) T.join();
    std::printf("done entries=%d\n", AtomicLedger().EntryCount);
    return 0;
}
