#include "TerraWakeCascade.h"
#include <cstdio>
using TerraActivity::FCascade;
int main(){
  // C1-like scenario from C's driver: bound 16, fanout 200
  FCascade G(4,5); G.Resize(256); G.SetResidentBound(16);
  for(int i=1;i<200;++i) G.Connect(0,i);
  G.Request(0,1,5);
  uint64_t MaxDeferredPublic=0, MaxDeferredReal=0, MaxResume=0, MaxList=0;
  int Steps=0;
  while(G.Residents() || G.DeferredEdges()){
    G.Drain(1);
    MaxDeferredPublic = std::max<uint64_t>(MaxDeferredPublic, G.DeferredEdges());
    MaxDeferredReal = std::max<uint64_t>(MaxDeferredReal, G.TraceDeferredReal());
    MaxResume = std::max<uint64_t>(MaxResume, G.TraceResumeCount());
    MaxList = std::max<uint64_t>(MaxList, G.TraceResumeListSize());
    ++Steps;
  }
  std::printf("C1-scenario: public_DeferredEdges_max=%llu REAL_deferred_edges_max=%llu resume_vertices_max=%llu resume_list_max=%llu steps=%d missing=%llu\n",
    (unsigned long long)MaxDeferredPublic,(unsigned long long)MaxDeferredReal,
    (unsigned long long)MaxResume,(unsigned long long)MaxList,Steps,(unsigned long long)G.Missing());
  // also: after loop exit, is any resume state still set?
  std::printf("after_loop: resume_vertices=%llu resume_list=%llu deferred_real=%llu public=%llu\n",
    (unsigned long long)G.TraceResumeCount(),(unsigned long long)G.TraceResumeListSize(),
    (unsigned long long)G.TraceDeferredReal(),(unsigned long long)G.DeferredEdges());
  return 0;
}
