// Negative control on the PREVIOUS commit (ec6450db): fanout 200, cap 4 -> backlog 199, bypass 195.
#include "TerraWakeCascade.h"
#include <cstdio>
int main(){
  TerraActivity::FCascade G(1,5); G.Resize(200); G.SetExternalAdmissionCap(4);
  for(int I=1;I<200;++I) G.Connect(0,I);
  G.Request(0,1,5); G.Drain(1);
  const auto S=G.GetStats();
  std::printf("OLD_HEADER: cap=%zu backlog=%zu bypass=%llu maxbacklog=%llu residents=%zu\n",
    G.GetBacklogCap(),G.Backlog(),(unsigned long long)S.PropagationBypassedCap,(unsigned long long)S.MaxBacklog,G.Backlog());
  std::printf("OLD_HEADER_CONFIRMED backlog_grew_past_cap=%d\n", int(G.Backlog()>G.GetBacklogCap()));
  return 0;
}
