#include "TerraWakeCascade.h"
#include <cstdio>
using TerraActivity::FCascade;
int main(){
  FCascade G(4,99); G.Resize(4); G.SetResidentBound(2);
  G.Connect(0,1); G.Connect(0,2); G.Connect(1,3); G.Connect(1,2); G.Connect(3,0);
  bool r1=G.Request(1,2,99); bool r2=G.Request(0,1,99);
  std::printf("r1=%d r2=%d\n",int(r1),int(r2));
  int g=0; while((G.Residents()||G.Missing()) && g++<20){ std::printf("-- step g=%d res=%zu miss=%llu\n",g,G.Residents(),(unsigned long long)G.Missing()); G.Drain(4); }
  std::printf("final masks=%u,%u,%u,%u drained=%llu\n",G.Mask(0),G.Mask(1),G.Mask(2),G.Mask(3),(unsigned long long)G.DrainedCount());
  return 0;
}
