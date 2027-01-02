#include "TerraWakeCascade.h"
#include <cstdio>
#include <vector>
#include <random>
#include <string>
using TerraActivity::FCascade;
int main(){
  std::mt19937 R(31337);
  int Diffs=0,Tested=0,LostBits=0,CasesWithZeroRefusals=0;
  for(int T=0;T<5000;++T){
    int V=4+int(R()%12), Bound=1+int(R()%4);
    std::vector<std::pair<int,int>> E; int NE=1+int(R()%20);
    for(int i=0;i<NE;++i) E.push_back({int(R()%V),int(R()%V)});
    std::vector<std::pair<int,uint8_t>> Q; int NQ=1+int(R()%5);
    for(int i=0;i<NQ;++i) Q.push_back({int(R()%V),uint8_t(1u<<(R()%3))});
    FCascade A(4,7); A.Resize(V); A.SetResidentBound(Bound);
    FCascade B(4,7); B.Resize(V);
    for(auto&e:E){A.Connect(e.first,e.second);B.Connect(e.first,e.second);}
    int Ref=0;
    for(auto&q:Q){ int g=0; while(!A.Request(q.first,q.second,7)){ ++Ref; if(++g>1000) break; while(A.Residents()) A.Drain(1);} }
    for(auto&q:Q) B.Request(q.first,q.second,7);
    int g=0; while((A.Residents()||A.Missing()) && g++<200000) A.Drain(4);
    while(B.Backlog()) B.Drain(64);
    ++Tested;
    bool same=true;
    for(int i=0;i<V;++i) if(A.Mask(i)!=B.Mask(i)){ same=false; LostBits+=__builtin_popcount(unsigned(B.Mask(i)&~A.Mask(i))); }
    if(!same){ ++Diffs; if(Ref==0) ++CasesWithZeroRefusals; }
  }
  std::printf("differential: diffs=%d/%d (%.2f%%), lost_bit_instances=%d, diffs_with_zero_refusals=%d\n",
    Diffs,Tested,100.0*Diffs/Tested,LostBits,CasesWithZeroRefusals);
  return 0;
}
