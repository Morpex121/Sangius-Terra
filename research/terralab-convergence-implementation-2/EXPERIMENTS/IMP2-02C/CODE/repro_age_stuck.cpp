#include "TerraWakeCascade.h"
#include <cstdio>
int main()
{
    TerraActivity::FCascade G(1, 1); G.Resize(4);
    G.Request(0, 1, 1);
    unsigned long long A0=0, A999=0; int zero=0;
    for (int t = 0; t < 1000; ++t) {
        const auto A=(unsigned long long)G.OldestPendingAge();
        if(t==0) A0=A; if(t==999) A999=A;
        if (A==0) ++zero;
        G.Drain(0);
    }
    std::printf("pending=1 backlog=%zu age_zero=%d/1000 age_first=%llu age_last=%llu ticks=%llu seq=%llu\n",
        G.Backlog(), zero, A0, A999, (unsigned long long)G.ServiceTicks(), (unsigned long long)G.Sequence());
    const bool fixed = (G.Backlog()==1) && (zero==1) && (A0==0) && (A999==999) && (G.ServiceTicks()==1000);
    std::printf("%s stuck_entry_age_monotonic_on_service_ticks\n", fixed ? "FIXED" : "STILL_BROKEN");
    return fixed ? 0 : 1;
}
