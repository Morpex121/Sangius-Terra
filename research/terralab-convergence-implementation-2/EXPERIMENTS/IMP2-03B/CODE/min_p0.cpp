#include "TerraWakeCascade.h"
#include <cstdio>
using TerraActivity::FCascade;
static void Run(int Bound){
  FCascade G(4,99); G.Resize(5); if(Bound) G.SetResidentBound(Bound);
  G.Connect(3,0); G.Connect(2,0); G.Connect(2,3); G.Connect(4,2);
  G.Connect(4,1); G.Connect(4,4); G.Connect(3,2); G.Connect(0,4);
  G.Request(2,2,99); G.Request(4,4,99);
  int g=0; while((G.Residents()||G.Missing()) && g++<10000) G.Drain(4);
  std::printf("bound=%d masks:",Bound);
  for(int i=0;i<5;++i) std::printf(" %u",unsigned(G.Mask(i)));
  std::printf(" drained=%llu missing=%llu lostIncons=%llu\n",
    (unsigned long long)G.DrainedCount(),(unsigned long long)G.Missing(),
    (unsigned long long)G.CountLostOrInconsistent());
}
int main(){ Run(0); Run(2); return 0; }
