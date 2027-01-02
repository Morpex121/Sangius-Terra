#include "TerraWakeCascade.h"
#include <cstdio>
#include <vector>
int main()
{
    const int N = 200;
    TerraActivity::FCascade G(1, 5); G.Resize(N); G.SetExternalAdmissionCap(4);
    for (int i = 1; i < N; ++i) G.Connect(0, i);
    G.Request(0, 1, 5);
    G.Drain(1);
    const auto S = G.GetStats();
    std::printf("external_cap=%zu backlog=%zu bypass=%llu maxbacklog=%llu over_by=%zu\n",
        G.GetBacklogCap(), G.Backlog(), (unsigned long long)S.PropagationBypassedCap,
        (unsigned long long)S.MaxBacklog, G.Backlog() - G.GetBacklogCap());
    G.Resize(250); // new slot so this is a genuine NEW external admission, not a repeat
    const bool Refused = !G.Request(210, 1, 5);
    std::printf("external_request_while_backlog_over_cap refused=%d\n", int(Refused));
    const bool ok = (G.Backlog()==199) && (S.PropagationBypassedCap==195) && Refused && (G.GetBacklogCap()==4);
    std::printf("%s external_admission_bound_only_cascade_growth_counted\n", ok ? "FIXED" : "STILL_BROKEN");
    return ok ? 0 : 1;
}
