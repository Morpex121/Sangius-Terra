#include "TerraWakeCascade.h"
#include <cstdio>
#include <vector>
#include <random>
using TerraActivity::FCascade;
int main(){
  std::mt19937 R(555); int DiffDrained=0, DiffInvalid=0, DiffRepeats=0, N=0;
  for(int T=0;T<2000;++T){
    int V=4+int(R()%8), Bound=1+int(R()%3);
    std::vector<std::pair<int,int>> E; int NE=1+int(R()%12);
    for(int i=0;i<NE;++i) E.push_back({int(R()%V),int(R()%V)});
    std::vector<std::pair<int,uint8_t>> Q; int NQ=1+int(R()%4);
    for(int i=0;i<NQ;++i) Q.push_back({int(R()%V),uint8_t(1u<<(R()%3))});
    FCascade A(4,3); A.Resize(V); A.SetResidentBound(Bound);
    FCascade B(4,3); B.Resize(V);
    for(auto&e:E){A.Connect(e.first,e.second);B.Connect(e.first,e.second);}
    for(auto&q:Q){ int g=0; while(!A.Request(q.first,q.second,3)){ if(++g>1000) break; while(A.Residents()) A.Drain(1);} }
    for(auto&q:Q) B.Request(q.first,q.second,3);
    int g=0; while((A.Residents()||A.Missing()) && g++<50000) A.Drain(4);
    while(B.Backlog()) B.Drain(64);
    const auto SA=A.GetStats(), SB=B.GetStats(); ++N;
    if(SA.Drained!=SB.Drained) ++DiffDrained;
    if(SA.Invalid!=SB.Invalid) ++DiffInvalid;
    if(SA.Repeats!=SB.Repeats) ++DiffRepeats;
  }
  std::printf("parity over %d random cases: drained_diff=%d invalid_diff=%d repeats_diff=%d\n",N,DiffDrained,DiffInvalid,DiffRepeats);
  return 0;
}
