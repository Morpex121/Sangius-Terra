#include "TerraWakeCascade.h"
#include <cstdio>
int main()
{
    TerraActivity::FCascade G(8, 1); G.Resize(4);
    G.Request(0, 1, 1);
    G.Drain(8);
    std::printf("after_first: backlog=%zu missing=%llu distinct=%llu\n",
        G.Backlog(), (unsigned long long)G.Missing(), (unsigned long long)G.GetStats().Distinct);
    G.Request(0, 2, 1);
    std::printf("after_readmit: backlog=%zu missing=%llu distinct=%llu seen_mask=%u\n",
        G.Backlog(), (unsigned long long)G.Missing(), (unsigned long long)G.GetStats().Distinct,
        unsigned(G.Mask(0)));
    const bool fixed = (G.Backlog() == 1) && (G.Missing() == 1);
    std::printf("%s missing_counts_readmitted_debt\n", fixed ? "FIXED" : "STILL_BROKEN");
    return fixed ? 0 : 1;
}
