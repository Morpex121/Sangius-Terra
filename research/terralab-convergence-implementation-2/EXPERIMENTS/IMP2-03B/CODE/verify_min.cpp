#include "TerraWakeCascade.h"
#include <cstdio>
#include <string>
using TerraActivity::FCascade;
int main(){
  const int V=4, Bound=2;
  const std::pair<int,int> E[]={{0,1},{0,2},{1,3},{1,2},{3,0}};
  for(int Mode=0;Mode<2;++Mode){
    FCascade G(4,99); G.Resize(V); if(Mode==1) G.SetResidentBound(Bound);
    for(auto&e:E) G.Connect(e.first,e.second);
    bool r1=G.Request(1,2,99); int ref=0;
    bool r2=G.Request(0,1,99);
    while(!r2){ ++ref; while(G.Residents()) G.Drain(1); r2=G.Request(0,1,99); }
    int g=0; while((G.Residents()||G.Missing()) && g++<10000) G.Drain(4);
    std::printf("%s: r1=%d r2=%d refused=%d masks=%u,%u,%u,%u drained=%llu missing=%llu lostIncons=%llu\n",
      Mode?"BOUNDED  ":"UNBOUNDED",int(r1),int(r2),ref,
      G.Mask(0),G.Mask(1),G.Mask(2),G.Mask(3),
      (unsigned long long)G.DrainedCount(),(unsigned long long)G.Missing(),
      (unsigned long long)G.CountLostOrInconsistent());
  }
  return 0;
}
