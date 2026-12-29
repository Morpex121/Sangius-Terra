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
    struct FBucket
    {
        int32 First=INDEX_NONE;
        int32 Cached=INDEX_NONE;
    };
    TMap<FBucketKey,FBucket> Head;
    TArray<TArray<int32>> Rows;
    int32 IndexBudget=0;
    static constexpr int32 AllIndices=-2;
    int32 LastRow=INDEX_NONE;
    bool Revisit=false;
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
        ContactWidth=W;
        Key.Reserve(P.Num());
        Next.Reserve(P.Num());
        Head.Reserve(P.Num());
        // The grid dies before positions change. Only occupied cells can own a row.
        Revisit=Force;
        IndexBudget=FMath::Min(P.Num(),8192)*32;
#if WITH_DEV_AUTOMATION_TESTS
        if(Stats.DisableRowCache) IndexBudget=0;
#endif
        for (int32 I=0;I<P.Num();++I)
        {
            const auto& X=P[I].Pos;
            // Keep division error below half a float support ulp. Strict
            // float(d)<H leaves at least 2^-25 W at the widest kernel.
            if (X.ContainsNaN() || X.GetAbsMax()>=W*16777216.) return false;
            const FIntVector Cell(FMath::FloorToInt(X.X/W),FMath::FloorToInt(X.Y/W),FMath::FloorToInt(X.Z/W));
            Key.Add(Cell);
            int32& First=Head.FindOrAdd(FBucketKey{Cell}).First;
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
    double ContactWidth=0.;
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
        uint64 Extra=Rows.GetAllocatedSize();
        for(const auto& R:Rows) Extra+=R.GetAllocatedSize();
        Stats.Bytes=FMath::Max(Stats.Bytes,uint64(Extra+Head.GetAllocatedSize()+Key.GetAllocatedSize()+
            Next.GetAllocatedSize()+Ordered.GetAllocatedSize()+All.GetAllocatedSize()));
    }
#endif
    // Borrowed until the next query. Preserve solver order across bucket layouts.
    const TArray<int32>& ContactRow(const FBox& Bounds)
    {
        if(Full || !Bounds.IsValid) return Sequential();
        const FBox Search=Bounds.ExpandBy(ContactWidth);
        const FVector A=Search.Min/ContactWidth,B=Search.Max/ContactWidth;
        if(A.ContainsNaN() || B.ContainsNaN() || A.GetAbsMax()>1.e9 || B.GetAbsMax()>1.e9)
            return Sequential();
        const FIntVector Lo(FMath::FloorToInt(A.X),FMath::FloorToInt(A.Y),FMath::FloorToInt(A.Z));
        const FIntVector Hi(FMath::FloorToInt(B.X),FMath::FloorToInt(B.Y),FMath::FloorToInt(B.Z));
        if(double(Hi.X-Lo.X+1)*(Hi.Y-Lo.Y+1)*(Hi.Z-Lo.Z+1)>=N) return Sequential();
        ContactIndices.Reset();
        for(int32 X=Lo.X;X<=Hi.X;++X)
            for(int32 Y=Lo.Y;Y<=Hi.Y;++Y)
                for(int32 Z=Lo.Z;Z<=Hi.Z;++Z)
                    if(const auto* Bucket=Head.Find(FBucketKey{FIntVector(X,Y,Z)}))
                        for(int32 J=Bucket->First;J!=INDEX_NONE;J=Next[J]) ContactIndices.Add(J);
        ContactIndices.Sort();
        return ContactIndices;
    }
private:
    TArray<int32> ContactIndices;
public:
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
        if(C==Last)
        {
            if(LastRow==AllIndices) return Sequential();
            return LastRow>=0?Rows[LastRow]:Ordered;
        }
        Last=C;
        auto& Bucket=Head.FindChecked(FBucketKey{C});
        LastRow=Bucket.Cached;
        if(LastRow!=INDEX_NONE)
        {
#if WITH_DEV_AUTOMATION_TESTS
            ++Stats.RowHits;
#endif
            return LastRow==AllIndices?Sequential():Rows[LastRow];
        }
#if WITH_DEV_AUTOMATION_TESTS
        ++Stats.RowGathers;
#endif
#if WITH_DEV_AUTOMATION_TESTS
        const double Start=Stats.Timed?FPlatformTime::Seconds():0.;
#endif
        Ordered.Reset();
        for (int32 Z=-1;Z<=1;++Z)
        for (int32 Y=-1;Y<=1;++Y)
        for (int32 X=-1;X<=1;++X)
        {
            const FBucket* First=Head.Find(FBucketKey{C+FIntVector(X,Y,Z)});
            if (First)
                for (int32 J=First->First;J!=INDEX_NONE;J=Next[J]) Ordered.Add(J);
        }
#if WITH_DEV_AUTOMATION_TESTS
        const double Mid=Stats.Timed?FPlatformTime::Seconds():0.;
        if (Stats.Timed) Stats.Gather+=Mid-Start;
#endif
        if (Ordered.Num()==N)
        {
            LastRow=AllIndices;
            if(IndexBudget>0) Bucket.Cached=AllIndices;
            return Sequential();
        }
        Ordered.Sort();
#if WITH_DEV_AUTOMATION_TESTS
        if (Stats.Timed) Stats.Sort+=FPlatformTime::Seconds()-Mid;
#endif
        if(Ordered.Num()<=IndexBudget && Rows.Num()<2048 &&
            (Revisit || Next[Bucket.First]!=INDEX_NONE))
        {
            IndexBudget-=Ordered.Num();
            LastRow=Bucket.Cached=Rows.Add(Ordered);
            return Rows[LastRow];
        }
        return Ordered;
    }
};
}
