#include "Runes/WaterSphCore.h"
#include "Materials/MaterialProfile.h"

namespace WaterSph
{
bool FCore::SearchMatches() const
{
    if (!Search.Valid || Search.Snapshot.Num()!=Particles.Num() ||
        Search.Rho!=(Volume.DensityKgM3>0?Volume.DensityKgM3:Params.RestDensityKgM3) ||
        Search.Gravity!=Params.GravityCmS2 || Search.Frozen!=Volume.bFrozen || Search.HasWall!=bHasBoundary) return false;
    auto SameBox=[](const FBox& A,const FBox& B)
    {
        return A.IsValid==B.IsValid && (!A.IsValid || (A.Min==B.Min && A.Max==B.Max));
    };
    if (!SameBox(Search.Bounds,Volume.Bounds) || (bHasBoundary && !SameBox(Search.Wall,Boundary))) return false;
    for (int32 I=0;I<Particles.Num();++I)
    {
        const auto& A=Particles[I];
        const auto& B=Search.Snapshot[I];
        if (A.Id!=B.Id || A.Pos!=B.Pos || A.Vel!=B.Vel || A.RadiusCm!=B.RadiusCm ||
            A.MassKg!=B.MassKg || A.EnergyJ!=B.EnergyJ || A.TemperatureK!=B.TemperatureK ||
            A.RegionId!=B.RegionId || A.Tier!=B.Tier) return false;
    }
    return true;
}

void FCore::SaveSearch()
{
    Search.Valid=true;
    Search.Snapshot=Particles;
    Search.Bounds=Volume.Bounds;
    Search.Wall=Boundary;
    Search.HasWall=bHasBoundary;
    Search.Frozen=Volume.bFrozen;
    Search.Gravity=Params.GravityCmS2;
    Search.Rho=Volume.DensityKgM3>0?Volume.DensityKgM3:Params.RestDensityKgM3;
}

FCoarsenStats FCore::LastCoarsen() const
{
    auto Result=CoarsenStats;
    Result.bStale=Result.After!=Particles.Num() || (Result.OverTarget() && !SearchMatches());
    return Result;
}

bool FCore::CoarsenOnce()
{
    ++WorkTotals.Singles;
    const double Start=FPlatformTime::Seconds();
    CoarsenTo(FMath::Max(0,Particles.Num()-1));
    WorkTotals.CoarsenSec+=FPlatformTime::Seconds()-Start;
    return CoarsenStats.Merges != 0;
}

void FCore::EnforceCaps()
{
    ++WorkTotals.Enforces;
    const double Start=FPlatformTime::Seconds();
    CoarsenTo(FMath::Min(Params.ActiveCapGlobal,Params.ActiveCapLocal));
    WorkTotals.CoarsenSec+=FPlatformTime::Seconds()-Start;
    VfxStats.CoarsenFines += CoarsenStats.Merges;
}

void FCore::CoarsenTo(int32 Target)
{
    #if WITH_DEV_AUTOMATION_TESTS
    Probe.bReady=false;
#endif
    auto& S = CoarsenStats;
    const bool Same=SearchMatches();
    const bool Reuse=Same && S.Unresolved() && Search.Visits>32768;
    // The row is only a fairness hint after mutation. No previous coverage,
    // bucket offsets, particle references or compatibility decisions survive.
    const int32 Hint=Search.Valid && Search.Remaining>0 && Search.Row<Particles.Num()?Search.Row:0;
    S = {};
    S.Before = S.After = Particles.Num();
    S.Target = FMath::Max(0,Target);
    if (!S.OverTarget()) { Search.Valid=false; return; }
    if (Volume.bFrozen) { Search.Row=Search.Remaining=0; Search.Visits=0; SaveSearch(); S.bComplete=true; return; }
    if (Reuse)
    {
        S.bCached=S.bComplete=true;
        S.CoveredRows=Particles.Num();
        S.CoveredVisits=Search.Visits;
        return;
    }
    S.bResumed=Same && Search.Remaining>0;
    if (!S.bResumed)
    {
        Search.Row=Hint;
        Search.Remaining=Particles.Num();
        Search.Offset=Search.Entry=0;
        Search.Visits=0;
    }
    Search.Valid=false;
    if (S.Before > HardParticleLimit) { S.bIndexUnavailable=true; return; }

    static const FMaterialProfile Water = MakeWaterProfile();
    const double Rho = Volume.DensityKgM3 > 0 ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    auto Eligible = [&](const FParticle& P)
    {
        const double Reference = Rho * FMath::Cube(double(P.RadiusCm)) * 1.e-6;
        const double KE = .00005 * P.MassKg * P.Vel.SizeSquared();
        // Fresh withdrawals carry KE. Integrated parcels include gravity.
        const double Full=MechanicalJ(P);
        const bool Recorded=FMath::Abs(P.EnergyJ-KE)<=KE*1.e-6 ||
            FMath::Abs(P.EnergyJ-Full)<=FMath::Abs(Full)*1.e-6;
        return P.Tier != int32(ETier::Rest) && P.MassKg > KINDA_SMALL_NUMBER &&
            P.RadiusCm > 0 && FMath::IsFinite(Reference) && !P.Pos.ContainsNaN() &&
            FMath::Abs(P.MassKg-Reference) <= Reference*1.e-6 &&
            FMath::IsFinite(KE+Full) && Recorded &&
            P.TemperatureK > Water.MeltingPoint_K && P.TemperatureK < Water.BoilingPoint_K &&
            (!Volume.Bounds.IsValid || Volume.Bounds.IsInsideOrOn(P.Pos)) &&
            (!bHasBoundary || Boundary.IsInsideOrOn(P.Pos));
    };
    auto Compatible = [&](const FParticle& A,const FParticle& B)
    {
        ++S.Distances;
        const double D2 = FVector::DistSquared(A.Pos,B.Pos);
        const double Reach = double(A.RadiusCm)+B.RadiusCm;
        // Single volume per core. Require direct interaction inside at least one
        // kernel, no extrapolated contact beyond rA+rB and no unresolved mixing.
        if (!FMath::IsFinite(A.MassKg+B.MassKg) || D2 > Reach*Reach || D2 >= FMath::Square(2.*FMath::Max(A.RadiusCm,B.RadiusCm))
            || A.RegionId != B.RegionId || A.Tier != B.Tier ||
            A.TemperatureK != B.TemperatureK || A.Vel != B.Vel) return false;
        if (bHasBoundary)
        {
            const FVector Centre = A.Pos+(B.Pos-A.Pos)*(B.MassKg/(double(A.MassKg)+B.MassKg));
            const double R = FMath::Pow((A.MassKg+B.MassKg)/(float(Rho)*1.e-6f),1.f/3.f);
            if (!Boundary.IsInsideOrOn(Centre-FVector(R)) || !Boundary.IsInsideOrOn(Centre+FVector(R))) return false;
        }
        return true;
    };

    // One bounded request. Rebuild only after progress. Never iterate TMap keys.
    constexpr int32 MaxPasses=4, MaxMerges=256, MaxVisits=32768;
    while (S.OverTarget())
    {
        if (S.Passes>=MaxPasses || S.Merges>=MaxMerges || S.Visits>=MaxVisits)
        {
            S.bExhausted=true;
            break;
        }
        ++S.Passes;
        const double Start=FPlatformTime::Seconds();
        double Width=0;
        TArray<int32> Active;
        for (int32 I=0;I<Particles.Num();++I)
        {
            if (!Eligible(Particles[I])) continue;
            Active.Add(I);
            Width=FMath::Max(Width,2.*Particles[I].RadiusCm);
        }
        // Width covers the largest possible interaction. Signed floor and
        // all 26 neighbours include corner pairs and the negative half-space.
        TMap<FIntVector,TArray<int32>> Grid;
        TArray<FIntVector> Cells;
        Cells.SetNum(Particles.Num());
        for (int32 I:Active)
        {
            const FVector Q=Particles[I].Pos/Width;
            if (Q.GetAbsMax() >= MAX_int32-2.) { S.bIndexUnavailable=true; break; }
            Cells[I]=FIntVector(FMath::FloorToInt(Q.X),FMath::FloorToInt(Q.Y),FMath::FloorToInt(Q.Z));
            Grid.FindOrAdd(Cells[I]).Add(I);
        }
        S.IndexUs+=(FPlatformTime::Seconds()-Start)*1.e6;
        if (S.bIndexUnavailable) { Search.Remaining=0; break; }
        TBitArray<> EligibleRows(false,Particles.Num());
        for (int32 I:Active) EligibleRows[I]=true;
        TBitArray<> Used(false,Particles.Num());
        TArray<FIntPoint> Batch;
        const int32 Limit=FMath::Min(Particles.Num()-S.Target,MaxMerges-S.Merges);
        // Circular order of raw particle rows. Stop immediately BEFORE the
        // next chargeable visit. Empty buckets can finish a pass at the limit.
        bool Paused=false;
        while (Search.Remaining>0 && Batch.Num()<Limit)
        {
            const int32 I=Search.Row;
            if (EligibleRows[I] && !Used[I])
            {
                for (int32 K=Search.Offset;K<27 && !Used[I];++K)
                {
                    const FIntVector Offset(K%3-1,(K/3)%3-1,K/9-1);
                    const auto* Bucket=Grid.Find(Cells[I]+Offset);
                    if (!Bucket) continue;
                    for (int32 JPos=K==Search.Offset?Search.Entry:0;JPos<Bucket->Num();++JPos)
                    {
                        if (S.Visits>=MaxVisits)
                        {
                            Search.Offset=K;
                            Search.Entry=JPos;
                            Paused=true;
                            break;
                        }
                        ++S.Visits;
                        ++Search.Visits;
                        const int32 J=(*Bucket)[JPos];
                        if (J<=I || Used[J]) continue;
                        if (!Compatible(Particles[I],Particles[J])) { ++S.Rejected; continue; }
                        Used[I]=true;
                        Used[J]=true;
                        Batch.Emplace(I,J);
                        break;
                    }
                    if (Paused) break;
                }
            }
            if (Paused) break;
            Search.Row=(I+1)%Particles.Num();
            --Search.Remaining;
            Search.Offset=Search.Entry=0;
        }
        // RemoveAt(B) shifts only indices above B. All outstanding indices
        // are smaller and disjoint, so revalidation reads live originals.
        Batch.Sort([](const FIntPoint& L,const FIntPoint& R){return L.Y>R.Y;});
        const int32 Previous=Particles.Num();
        for (const FIntPoint& Pair:Batch)
        {
            if (Eligible(Particles[Pair.X]) && Eligible(Particles[Pair.Y]) &&
                Compatible(Particles[Pair.X],Particles[Pair.Y]) && MergePair(Pair.X,Pair.Y)>=0)
            {
                ++S.Merges;
                Particles[Pair.X].LowEnergyFrames=0;
            }
        }
        S.After=Particles.Num();
        if (S.After==Previous)
        {
            S.CoveredRows=Particles.Num()-Search.Remaining;
            S.CoveredVisits=Search.Visits;
            S.bComplete=!Paused && Batch.IsEmpty() && Search.Remaining==0;
            S.bExhausted=!S.bComplete;
            break;
        }
        // A committed batch changes the next grid, including its width.
        Search.Row=Search.Offset=Search.Entry=0;
        Search.Remaining=Particles.Num();
        Search.Visits=0;
    }
    if (S.OverTarget()) SaveSearch();
}
}
