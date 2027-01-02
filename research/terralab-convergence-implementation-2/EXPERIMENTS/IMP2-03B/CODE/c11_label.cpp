#include "TerraCellIndex.h"
#include <cstdio>
#include <set>
int main(){
  TerraActivity::FCellIndex Idx; Idx.Reset(16000.);
  for(int32_t I=0;I<200;++I) Idx.Upsert(I,double(I)*100.,0.,0.);
  std::set<int32_t> Visited;
  const bool Ok=Idx.Query(0.,0.,0.,1.e9,[&](int32_t I){ Visited.insert(I); });
  // EXACT printf from C's driver_02c.cpp C11 (line: printf("INFO C11 index_refused=%d partial_visitors=%zu\n",int(Ok),Visited.size());)
  std::printf("INFO C11 index_refused=%d partial_visitors=%zu\n",int(Ok),Visited.size());
  std::printf("ACTUAL: Query returned=%d (0=false=refused) partial_visitors=%zu -> label says index_refused=0 while the index WAS refused\n",int(Ok),Visited.size());
  return 0;
}
