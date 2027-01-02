#include "TerraWakeCascade.h"
#include <cstdio>
#include <chrono>
int main()
{
    const int N=120000;
    TerraActivity::FCascade G(64, 1); G.Resize(N);
    for(int i=0;i<N;++i) G.Request(i,1,1);
    auto T0=std::chrono::steady_clock::now();
    uint64_t Sum=0; const int Calls=20000;
    for(int i=0;i<Calls;++i) Sum+=G.OldestPendingAge();
    auto T1=std::chrono::steady_clock::now();
    const double Us=std::chrono::duration<double,std::micro>(T1-T0).count()/Calls;
    std::printf("pending=%d calls=%d age_us_per_call=%.3f sum=%llu age=%llu\n",N,Calls,Us,(unsigned long long)Sum,(unsigned long long)G.OldestPendingAge());
    return 0;
}
