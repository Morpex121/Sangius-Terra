#include "TerraWakeCascade.h"
#include <cstdio>
int main()
{
    TerraActivity::FCascade G(8, 1); G.Resize(4);
    G.Request(0, 1, 1); G.Request(2, 1, 1);
    const size_t B0 = G.Backlog();
    const bool ShrinkOk = G.Resize(1);
    const size_t B1 = G.Backlog();
    const auto S = G.GetStats();
    std::printf("shrink_with_backlog: before=%zu shrink_ret=%d after=%zu refused_shrink=%llu\n",
        B0, int(ShrinkOk), B1, (unsigned long long)S.RefusedShrink);
    G.Drain(8);
    const uint8_t M0=G.Mask(0), M2=G.Mask(2);
    std::printf("drained masks: m0=%u m2=%u\n", unsigned(M0), unsigned(M2));
    const bool ShrinkAfter = G.Resize(1);
    std::printf("shrink_after_drain ret=%d\n", int(ShrinkAfter));
    const bool ok = (B0==2) && !ShrinkOk && (B1==2) && S.RefusedShrink==1 && M0==1 && M2==1 && ShrinkAfter;
    std::printf("%s shrink_refused_while_pending_no_target_lost\n", ok ? "FIXED" : "STILL_BROKEN");
    return ok ? 0 : 1;
}
