#include "TerraWakeCascade.h"
#include <cstdio>
#include <vector>
#include <random>
using TerraActivity::FCascade;
int main(){
  // Hypothesis: after the public predicate (Residents()||DeferredEdges()) becomes false,
  // resume state may still hold work -> caller stops, bits lost.
  std::mt19937 R(31337); int Stops=0, WithResume=0;
  for(int T=0;T<5000;++T){
    int V=4+int(R()%12), Bound=1+int(R()%4);
    std::vector<std::pair<int,int>> E; int NE=1+int(R()%20);
    for(int i=0;i<NE;++i) E.push_back({int(R()%V),int(R()%V)});
    std::vector<std::pair<int,uint8_t>> Q; int NQ=1+int(R()%5);
    for(int i=0;i<NQ;++i) Q.push_back({int(R()%V),uint8_t(1u<<(R()%3))});
    FCascade A(4,7); A.Resize(V); A.SetResidentBound(Bound);
    for(auto&e:E) A.Connect(e.first,e.second);
    for(auto&q:Q){ int g=0; while(!A.Request(q.first,q.second,7)){ if(++g>1000) break; while(A.Residents()) A.Drain(1);} }
    int g=0;
    while((A.Residents()||A.DeferredEdges()) && g++<100000) A.Drain(4);
    ++Stops;
    if(A.TraceResumeCount()>0 || A.TraceResumeListSize()>0){ ++WithResume;
      if(WithResume<=3) std::printf("EARLY STOP: V=%d bound=%d resume_vertices=%llu resume_list=%llu real_deferred=%llu public=%llu missing=%llu drained=%llu\n",
        V,Bound,(unsigned long long)A.TraceResumeCount(),(unsigned long long)A.TraceResumeListSize(),
        (unsigned long long)A.TraceDeferredReal(),(unsigned long long)A.DeferredEdges(),
        (unsigned long long)A.Missing(),(unsigned long long)A.DrainedCount()); }
  }
  std::printf("early stops with resume state still set: %d/%d\n",WithResume,Stops);
  return 0;
}
