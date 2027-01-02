#include "TerraWakeCascade.h"
#include <cstdio>
#include <vector>
using TerraActivity::FCascade;
int main(){
  // starvation: continuous inflow of high-priority (low id) vs a pending older id with bound small
  FCascade G(4,77); G.Resize(4096); G.SetResidentBound(4);
  for(int i=0;i<50;++i) G.Request(i,1,77);
  uint64_t MaxAge=0; std::vector<int32_t> Order;
  for(int S=0;S<500;++S){ G.Request(1000+S,1,77); G.Drain(2,&Order);
    if(G.OldestPendingAgeTicks()>MaxAge) MaxAge=G.OldestPendingAgeTicks(); }
  // was id 0 served early?
  bool Old0 = G.Mask(0)!=0;
  // check fifo of order
  bool Fifo=true; for(size_t i=1;i<Order.size();++i) if(Order[i]<=Order[i-1]) Fifo=false;
  std::printf("oldest0_served=%d fifo=%d max_age_ticks=%llu served=%zu missing=%llu\n",int(Old0),int(Fifo),(unsigned long long)MaxAge,Order.size(),(unsigned long long)G.Missing());
  // a stricter starvation test: bound=1, continuous new requests; does a pending older vertex get served?
  FCascade H(4,78); H.Resize(4096); H.SetResidentBound(1);
  for(int i=1;i<100;++i) H.Connect(0,i);
  H.Request(0,1,78);
  int servedOld=0;
  for(int S=0;S<200;++S){ H.Request(2000+S,1,78); H.Drain(1); if(H.Mask(0)) servedOld=1; }
  std::printf("bound1: mask0=%u served_targets_mid=%llu missing=%llu\n",H.Mask(0),(unsigned long long)H.SeenCount(),(unsigned long long)H.Missing());
  // does an always-full queue starve an older vertex? bound=2, keep re-adding newer ids
  FCascade K(4,79); K.Resize(4096); K.SetResidentBound(2);
  for(int i=0;i<30;++i) K.Request(i,1,79);
  int s0=0;
  for(int S=0;S<500;++S){ K.Request(3000+S,1,79); K.Drain(1); if(K.Mask(0)) s0=1; }
  std::printf("bound2 inflow: mask0_served=%d missing=%llu drained=%llu\n",s0,(unsigned long long)K.Missing(),(unsigned long long)K.DrainedCount());
  return 0;
}
