#pragma once
#include "Runes/WaterSphNeighbors.h"


namespace WaterSph
{
// Single-use density-to-force cache. Only density may publish one cache for the next force pass.
// Rows retain ascending indices, including self. Physics kernels decide actual support.
class FFinalRdRows
{
    FNeighborProbe& Probe;
    TOptional<FNeighborGrid> Grid;
    bool bUse=false;
    bool Matches(const TArray<FParticle>& P,const FCoreParams& Params) const
    {
        if (P.Num()!=Probe.Snapshot.Num() || Probe.Starts.Num()!=P.Num()+1 ||
            Probe.Material.X!=Params.RestDensityKgM3 || Probe.Material.Y!=Params.StiffnessPa ||
            Probe.Material.Z!=Params.PolyGamma || Probe.Material.W!=Params.Viscosity) return false;
        for (int32 I=0;I<P.Num();++I)
        {
            const auto& A=P[I];
            const auto& B=Probe.Snapshot[I];
            if (A.Id!=B.Id || A.Pos!=B.Pos || A.RadiusCm!=B.RadiusCm || A.MassKg!=B.MassKg ||
                A.Tier!=B.Tier || A.RegionId!=B.RegionId || A.TemperatureK!=B.TemperatureK ||
                !(A.DensityKgM3>0) || !FMath::IsFinite(A.DensityKgM3) || !FMath::IsFinite(A.PressurePa)) return false;
        }
        return true;
    }
public:
    FFinalRdRows(const TArray<FParticle>& P,bool Force,FNeighborProbe& In,const FCoreParams& Params)
        : Probe(In)
    {
        const bool Ready=Probe.bReady;
        Probe.bReady=false;
        if (Force && Probe.bFinalRdCsr && Ready && Matches(P,Params))
        {
            ++Probe.Reused;
            bUse=true;
            return;
        }
        #if WITH_DEV_AUTOMATION_TESTS
        Grid.Emplace(P,Force,Probe);
#else
        Grid.Emplace(P,Force);
#endif
        if (!Probe.bFinalRdCsr || Force || P.IsEmpty() || P.Num()>4096) return;
        Probe.Starts.Reset();
        Probe.Indices.Reset();
        if (Probe.RetryAfter>0)
        {
            --Probe.RetryAfter;
            return;
        }
        Probe.Starts.Reserve(P.Num()+1);
        Probe.Starts.Add(0);
        for (int32 I=0;I<P.Num();++I)
        {
            const TArray<int32>& Candidates=Grid->Row(I);
            if (Candidates.Num()>262144-Probe.Indices.Num())
            {
                ++Probe.CsrFallbacks;
                Probe.RetryAfter=8;
                Probe.Indices.Reset();
                Probe.Starts.Reset();
                return;
            }
            Probe.Indices.Append(Candidates);
            Probe.Starts.Add(Probe.Indices.Num());
        }
        Probe.Material=FVector4(Params.RestDensityKgM3,Params.StiffnessPa,Params.PolyGamma,Params.Viscosity);
        Probe.Snapshot=P;
        Probe.bReady=bUse=true;
    }
    TConstArrayView<int32> Row(int32 I)
    {
        if (!bUse) return MakeArrayView(Grid->Row(I));
        return MakeArrayView(Probe.Indices).Slice(Probe.Starts[I],Probe.Starts[I+1]-Probe.Starts[I]);
    }
    TConstArrayView<int32> PressureRow(int32 I,float Gravity)
    {
        if (!bUse) return MakeArrayView(Grid->PressureRow(I,Gravity));
        if (Gravity!=0.f) return Row(I);
        if (Probe.Sequential.Num()!=Probe.Snapshot.Num())
        {
            Probe.Sequential.Reset();
            for (int32 J=0;J<Probe.Snapshot.Num();++J) Probe.Sequential.Add(J);
        }
        return MakeArrayView(Probe.Sequential);
    }
};
}
