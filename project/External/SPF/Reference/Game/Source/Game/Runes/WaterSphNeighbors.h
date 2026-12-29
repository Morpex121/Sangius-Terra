#pragma once
#include "Runes/WaterSphCore.h"

namespace WaterSph
{
// Pass-local linked buckets. No particle pointers survive a public call.
class FNeighborGrid
{
    struct FBucketKey
    {
        FIntVector Cell;
        bool operator==(const FBucketKey& Other) const { return Cell==Other.Cell; }
        friend uint32 GetTypeHash(const FBucketKey& K)
        {
            // Unsigned arithmetic is intentional. Equality always checks all axes.
            return uint32(K.Cell.X)*73856093u ^ uint32(K.Cell.Y)*19349663u ^ uint32(K.Cell.Z)*83492791u;
        }
    };
    TMap<FBucketKey,int32> Head;
    TArray<FIntVector> Key;
    TArray<int32> Next, Ordered, All;
    FIntVector Last=FIntVector(MAX_int32,0,0);
    bool Full=false;
#if WITH_DEV_AUTOMATION_TESTS
    FNeighborProbe& Stats;
#endif
    bool Build(const TArray<FParticle>& P,bool Force)
    {
        double W=0;
        for (const auto& G:P)
        {
            const float H=2.f*G.RadiusCm;
            if (!FMath::IsFinite(H) || H<0 ||
                (Force && (!(G.DensityKgM3>0) || !FMath::IsFinite(G.PressurePa)))) return false;
            W=FMath::Max(W,double(H));
        }
        if (!(W>0)) return false;
        Key.Reserve(P.Num());
        Next.Reserve(P.Num());
        Head.Reserve(P.Num());
        for (int32 I=0;I<P.Num();++I)
        {
            const auto& X=P[I].Pos;
            // Keep division error below half a float support ulp. Strict
            // float(d)<H leaves at least 2^-25 W at the widest kernel.
            if (X.ContainsNaN() || X.GetAbsMax()>=W*16777216.) return false;
            const FIntVector Cell(FMath::FloorToInt(X.X/W),FMath::FloorToInt(X.Y/W),FMath::FloorToInt(X.Z/W));
            Key.Add(Cell);
            int32& First=Head.FindOrAdd(FBucketKey{Cell},INDEX_NONE);
            Next.Add(First);
            First=I;
        }
        return true;
    }
    const TArray<int32>& Sequential()
    {
        if (All.IsEmpty())
        {
            All.Reserve(N);
            for (int32 J=0;J<N;++J) All.Add(J);
        }
        return All;
    }
    int32 N;
public:
    FNeighborGrid(const TArray<FParticle>& P,bool Force
#if WITH_DEV_AUTOMATION_TESTS
        ,FNeighborProbe& Probe
#endif
    )
#if WITH_DEV_AUTOMATION_TESTS
        : Stats(Probe)
#endif
    {
        N=P.Num();
#if WITH_DEV_AUTOMATION_TESTS
        const double Start=Stats.Timed?FPlatformTime::Seconds():0.;
#endif
        Full=!Build(P,Force);
#if WITH_DEV_AUTOMATION_TESTS
        ++Stats.Builds;
        if (Full) ++Stats.Fallbacks;
        if (Stats.Timed) Stats.Build+=FPlatformTime::Seconds()-Start;
#endif
    }
#if WITH_DEV_AUTOMATION_TESTS
    ~FNeighborGrid()
    {
        Stats.Bytes=FMath::Max(Stats.Bytes,uint64(Head.GetAllocatedSize()+Key.GetAllocatedSize()+
            Next.GetAllocatedSize()+Ordered.GetAllocatedSize()+All.GetAllocatedSize()));
    }
#endif
    const TArray<int32>& PressureRow(int32 I,float Gravity)
    {
        // With initial -0 on Z even an out-of-support signed zero product
        // can change the sign bit. Keep every term in that special case.
        return Gravity==0.f?Sequential():Row(I);
    }
    const TArray<int32>& Row(int32 I)
    {
        if (Full) return Sequential();
        const auto& C=Key[I];
        if (C==Last) return Ordered.Num()==N?Sequential():Ordered;
        Last=C;
#if WITH_DEV_AUTOMATION_TESTS
        const double Start=Stats.Timed?FPlatformTime::Seconds():0.;
#endif
        Ordered.Reset();
        for (int32 Z=-1;Z<=1;++Z)
        for (int32 Y=-1;Y<=1;++Y)
        for (int32 X=-1;X<=1;++X)
        {
            const int32* First=Head.Find(FBucketKey{C+FIntVector(X,Y,Z)});
            if (First)
                for (int32 J=*First;J!=INDEX_NONE;J=Next[J]) Ordered.Add(J);
        }
#if WITH_DEV_AUTOMATION_TESTS
        const double Mid=Stats.Timed?FPlatformTime::Seconds():0.;
        if (Stats.Timed) Stats.Gather+=Mid-Start;
#endif
        if (Ordered.Num()==N) return Sequential();
        Ordered.Sort();
#if WITH_DEV_AUTOMATION_TESTS
        if (Stats.Timed) Stats.Sort+=FPlatformTime::Seconds()-Mid;
#endif
        return Ordered;
    }
};
}
