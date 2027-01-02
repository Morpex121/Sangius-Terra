#include "TerraWakeCascade.h"
#include <cstdio>
#include <vector>
#include <random>
#include <string>
using TerraActivity::FCascade;
int main(){
  std::mt19937 R(31337); int Diffs=0;
  for(int T=0;T<5000;++T){
    int V=4+int(R()%12), Bound=1+int(R()%4);
    std::vector<std::pair<int,int>> E; int NE=1+int(R()%20);
    for(int i=0;i<NE;++i) E.push_back({int(R()%V),int(R()%V)});
    std::vector<std::pair<int,uint8_t>> Q; int NQ=1+int(R()%5);
    for(int i=0;i<NQ;++i) Q.push_back({int(R()%V),uint8_t(1u<<(R()%3))});
    FCascade A(4,7); A.Resize(V); A.SetResidentBound(Bound);
    FCascade B(4,7); B.Resize(V);
    for(auto&e:E){A.Connect(e.first,e.second);B.Connect(e.first,e.second);}
    for(auto&q:Q){ int g=0; while(!A.Request(q.first,q.second,7)){ if(++g>1000) break; while(A.Residents()) A.Drain(1);} }
    for(auto&q:Q) B.Request(q.first,q.second,7);
    int g=0; while((A.Residents()||A.Missing()) && g++<200000) A.Drain(4);
    while(B.Backlog()) B.Drain(64);
    bool same=true; for(int i=0;i<V;++i) if(A.Mask(i)!=B.Mask(i)) same=false;
    if(!same){ ++Diffs; if(Diffs<=2){
      std::printf("DIFF V=%d bound=%d edges=",V,Bound); for(auto&e:E) std::printf("%d>%d,",e.first,e.second);
      std::printf(" req="); for(auto&q:Q) std::printf("%d:%u,",q.first,unsigned(q.second));
      std::printf(" bound_masks="); for(int i=0;i<V;++i) std::printf("%u",unsigned(A.Mask(i)));
      std::printf(" unb_masks="); for(int i=0;i<V;++i) std::printf("%u",unsigned(B.Mask(i)));
      std::printf(" A.res=%zu A.miss=%llu A.drained=%llu\n",A.Residents(),(unsigned long long)A.Missing(),(unsigned long long)A.DrainedCount());
    }}
  }
  std::printf("remaining diffs=%d\n",Diffs);
  return 0;
}
