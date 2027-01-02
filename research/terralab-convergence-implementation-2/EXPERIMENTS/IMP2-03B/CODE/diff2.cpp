#include "TerraWakeCascade.h"
#include <cstdio>
#include <cstdint>
#include <vector>
#include <random>
#include <algorithm>
#include <string>
using TerraActivity::FCascade;
int main(){
  std::mt19937 R(2027); int Diffs=0,Tested=0; std::string First;
  for(int T=0;T<2000;++T){
    int V=4+int(R()%6), Bound=1+int(R()%3);
    std::vector<std::pair<int,int>> E; int NE=1+int(R()%14);
    for(int i=0;i<NE;++i) E.push_back({int(R()%V),int(R()%V)});
    std::vector<std::pair<int,uint8_t>> Q; int NQ=1+int(R()%4);
    for(int i=0;i<NQ;++i) Q.push_back({int(R()%V),uint8_t(1u<<(R()%3))});
    FCascade A(4,99); A.Resize(V); A.SetResidentBound(Bound);
    FCascade B(4,99); B.Resize(V);
    for(auto&e:E){A.Connect(e.first,e.second);B.Connect(e.first,e.second);}
    // bounded: submit with retry (refused external is legitimate backpressure)
    int Refused=0, Retried=0;
    for(auto&q:Q){
      int Guard=0;
      while(!A.Request(q.first,q.second,99)){
        ++Refused; if(++Guard>10000) break;
        while(A.Residents()) A.Drain(1);
      }
      if(Guard<=10000) ++Retried;
    }
    for(auto&q:Q) B.Request(q.first,q.second,99);
    int G=0; while((A.Residents()||A.Missing()) && G++<200000) A.Drain(4);
    while(B.Backlog()) B.Drain(64);
    bool Same=true; std::string BA,UB;
    for(int i=0;i<V;++i){ BA+=char('0'+A.Mask(i)); UB+=char('0'+B.Mask(i)); if(A.Mask(i)!=B.Mask(i)) Same=false; }
    ++Tested;
    if(!Same){ ++Diffs; if(First.empty()){
      char b[700]; int o=snprintf(b,sizeof(b),"V=%d bound=%d ref=%d edges=",V,Bound,Refused);
      for(auto&e:E) o+=snprintf(b+o,sizeof(b)-o,"%d>%d,",e.first,e.second);
      o+=snprintf(b+o,sizeof(b)-o," req="); for(auto&q:Q) o+=snprintf(b+o,sizeof(b)-o,"%d:%u,",q.first,unsigned(q.second));
      o+=snprintf(b+o,sizeof(b)-o," bounded=%s unbounded=%s",BA.c_str(),UB.c_str()); First=b; } }
  }
  printf("diffs=%d/%d\nfirst: %s\n",Diffs,Tested,First.c_str());
  return 0;
}
