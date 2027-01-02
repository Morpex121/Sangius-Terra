#include "TerraWakeCascade.h"
#include <cstdio>
using TerraActivity::FCascade;
int main(){
  FCascade G(4,99); G.Resize(5); G.SetResidentBound(2);
  G.Connect(3,0); G.Connect(2,0); G.Connect(2,3); G.Connect(4,2);
  G.Connect(4,1); G.Connect(4,4); G.Connect(3,2); G.Connect(0,4);
  bool r2=G.Request(2,2,99); bool r4=G.Request(4,4,99);
  std::printf("req2=%d req4=%d\n",int(r2),int(r4));
  int g=0; while((G.Residents()||G.Missing()) && g++<100) { std::printf("-- Drain step g=%d res=%zu missing=%llu\n",g,G.Residents(),(unsigned long long)G.Missing()); G.Drain(4); }
  std::printf("final masks: %u %u %u %u %u drained=%llu\n",G.Mask(0),G.Mask(1),G.Mask(2),G.Mask(3),G.Mask(4),(unsigned long long)G.DrainedCount());
  return 0;
}
