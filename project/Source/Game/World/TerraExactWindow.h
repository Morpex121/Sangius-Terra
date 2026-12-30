#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>
namespace TerraActivity
{
    // One pass over samples, one compact selection from the winning bin.
    // The last bin includes outliers. Refinement returns the original float,
    // preserving the exact threshold comparison even on a histogram boundary.
    template<int Capacity>
    struct FWindow
    {
        static constexpr int Bins=128;
        float Values[Capacity];
        int Count=0;
        int Histogram[Bins]={};
        static int Bin(float V) { return V>=Bins-1 ? Bins-1 : int(V); }
        bool Add(float V)
        {
            if(!(V>=0.f && std::isfinite(V)) || Count==Capacity) return false;
            Values[Count++]=V;
            ++Histogram[Bin(V)];
            return true;
        }
        float Select(int Rank)
        {
            if(Rank<0 || Rank>=Count) return 0.f;
            int Winner=0;
            while(Rank>=Histogram[Winner]) Rank-=Histogram[Winner++];
            int Kept=0;
            for(int I=0;I<Count;++I) if(Bin(Values[I])==Winner) Values[Kept++]=Values[I];
            std::nth_element(Values,Values+Rank,Values+Kept);
            return Values[Rank];
        }
    };
}
