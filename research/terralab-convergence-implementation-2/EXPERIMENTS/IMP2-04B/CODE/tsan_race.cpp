#include "MaterialHeatDebitContract.h"
#include <thread>
#include <vector>
#include <cstdio>
using namespace MaterialHeatDebitContract;
int main(){
  ResetAtomicLedger();
  std::vector<std::thread> Ts;
  for(int T=0;T<4;++T) Ts.emplace_back([T](){
    for(int I=0;I<200;++I){ FTxnKey K{uint64_t(T+1), uint64_t(I)+1, 0};
      CommitAtomic(100.f, 1.f, EModel::CanonRejectAtomic, ProcessRecord(), &K); }});
  for(auto&t:Ts) t.join();
  std::printf("done entries=%d stats Committed_scope1=%llu\n", AtomicLedger().EntryCount,
    (unsigned long long)AtomicLedger().CurrentRevision(1));
  return 0;
}
