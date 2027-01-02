#include "TerraWakeCascade.h"
#include <cstdio>
using TerraActivity::FCascade;
int main(){
  FCascade G(4,7); G.Resize(4); G.SetResidentBound(4);
  G.Request(0,1,7); while(G.Residents()) G.Drain(4);
  std::printf("after serve: bad=%llu missing=%llu seen=%llu distinct=%llu mask0=%u\n",
    (unsigned long long)G.CountLostOrInconsistent(),(unsigned long long)G.Missing(),
    (unsigned long long)G.SeenCount(),(unsigned long long)G.DistinctCount(),G.Mask(0));
  G.Request(0,2,7);
  std::printf("after re-admit new bit: bad=%llu missing=%llu seen=%llu distinct=%llu mask0=%u (legit state: 0 pending bit2, already seen bit1)\n",
    (unsigned long long)G.CountLostOrInconsistent(),(unsigned long long)G.Missing(),
    (unsigned long long)G.SeenCount(),(unsigned long long)G.DistinctCount(),G.Mask(0));
  while(G.Residents()) G.Drain(4);
  std::printf("after drain: bad=%llu missing=%llu seen=%llu distinct=%llu mask0=%u\n",
    (unsigned long long)G.CountLostOrInconsistent(),(unsigned long long)G.Missing(),
    (unsigned long long)G.SeenCount(),(unsigned long long)G.DistinctCount(),G.Mask(0));
  return 0;
}
