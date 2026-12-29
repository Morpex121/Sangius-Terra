#include "Runes/WaterSphCore.h"
#include "Misc/AutomationTest.h"
#include <cmath>

#if WITH_DEV_AUTOMATION_TESTS
namespace WaterNeighborParity
{
using WaterSph::FCore;
using WaterSph::FParticle;
static void Put(FCore& C,FVector X,float R=2,FVector V=FVector::ZeroVector)
{
    C.AddLatticeGrain(X,V,R,WaterSph::ETier::LocalActive);
}
template<class T> static bool Bits(const T& A,const T& B)
{
    return FMemory::Memcmp(&A,&B,sizeof(T))==0;
}
static bool Same(const FCore& A,const FCore& B)
{
    if (A.HashState()!=B.HashState() || A.LastSubstepCount()!=B.LastSubstepCount() ||
        A.ParticleCount()!=B.ParticleCount() || A.IceCells().Num()!=B.IceCells().Num() ||
        A.Probe.Accel.Num()!=B.Probe.Accel.Num() || A.Ledger().Num()!=B.Ledger().Num()) return false;
    for (int I=0;I<A.Probe.Accel.Num();++I)
        if (!Bits(A.Probe.Accel[I],B.Probe.Accel[I])) return false;
    for (bool Ice:{false,true})
    {
        const auto& X=Ice?A.IceCells():A.GetParticles();
        const auto& Y=Ice?B.IceCells():B.GetParticles();
        for (int I=0;I<X.Num();++I)
        {
            const auto& P=X[I]; const auto& Q=Y[I];
            if (!Bits(P.Pos,Q.Pos) || !Bits(P.Vel,Q.Vel) || !Bits(P.MassKg,Q.MassKg) ||
                !Bits(P.RadiusCm,Q.RadiusCm) || !Bits(P.DensityKgM3,Q.DensityKgM3) ||
                !Bits(P.PressurePa,Q.PressurePa) || !Bits(P.EnergyJ,Q.EnergyJ) ||
                !Bits(P.TemperatureK,Q.TemperatureK) || P.Tier!=Q.Tier || P.Id!=Q.Id ||
                P.RegionId!=Q.RegionId || P.LowEnergyFrames!=Q.LowEnergyFrames ||
                P.CooldownFrames!=Q.CooldownFrames) return false;
        }
    }
    return true;
}
static bool Passes(FCore& A,FCore& B,float Dt=.001f)
{
    B.Probe.Brute=true;
    A.Probe.Capture=B.Probe.Capture=true;
    A.ComputeDensityPressure(); B.ComputeDensityPressure();
    if (!Same(A,B)) return false;
    A.StepForces(Dt); B.StepForces(Dt);
    return Same(A,B);
}
static bool Pairs(FCore& C)
{
    TArray<int32> Expected[3];
    const auto& X=C.GetParticles();
    for (int I=0;I<X.Num();++I)
    for (int J=0;J<X.Num();++J)
    {
        if (I==J) continue;
        const float D=float(FVector::Distance(X[I].Pos,X[J].Pos));
        const int Pair=I*4096+J;
        if (D<2.f*X[J].RadiusCm) Expected[0].Add(Pair);
        if (D>KINDA_SMALL_NUMBER && D<2.f*FMath::Max(X[I].RadiusCm,X[J].RadiusCm)) Expected[1].Add(Pair);
        if (J>I && D>KINDA_SMALL_NUMBER && D<2.f*FMath::Max(X[I].RadiusCm,X[J].RadiusCm))
            Expected[2].Add(Pair);
    }
    C.Probe.Count=C.Probe.Trace=true;
    FCore B=C;
    if (!Passes(C,B)) return false;
    for (int K=0;K<3;++K)
        if (Expected[K]!=C.Probe.Pairs[K] || Expected[K]!=B.Probe.Pairs[K]) return false;
    return true;
}

#define WATER_NEIGHBOR_TEST(Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNeighbor##Name, "Game.Water.SphNeighbor." #Name, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter) bool FNeighbor##Name::RunTest(const FString&)

WATER_NEIGHBOR_TEST(PairSetParity)
{
    FCore Edge;
    for (double X:{0.,0.,-4.01,-3.99,4.,std::nextafter(4.,0.),double(std::nextafter(4.f,0.f)),
        double(std::nextafter(4.f,5.f)),double(KINDA_SMALL_NUMBER),
        double(std::nextafter(float(KINDA_SMALL_NUMBER),1.f)),12.,-12.})
        Put(Edge,FVector(X,0,0));
    Edge.GetParticlesMutable()[1].RadiusCm=0;
    TestTrue(TEXT("coincident, zero radius, signed cells, exact float cutoffs"),Pairs(Edge));
    FCore Variable;
    for (int I=0;I<128;++I)
    {
        Put(Variable,FVector(I*3-190,I%7,I%5),I%3==0?16.f:I%3==1?8.f:2.f);
        auto& G=Variable.GetParticlesMutable().Last();
        G.RegionId=I; G.TemperatureK+=I; G.Tier=I%3;
    }
    TestTrue(TEXT("mixed supports independent of metadata"),Pairs(Variable));
    FCore Corner;
    for (double X:{-4.01,-3.99,3.99,4.01}) Put(Corner,FVector(X,X,X));
    TestTrue(TEXT("opposite corners across signed XYZ planes"),Pairs(Corner));
    FCore Far;
    for (double X:{1.e14,1.e14+2,-1.e14}) Put(Far,FVector(X,0,0));
    TestTrue(TEXT("coordinate fallback"),Pairs(Far) && Far.Probe.Fallbacks==2);
    FCore Empty;
    TestTrue(TEXT("empty"),Pairs(Empty));
    FCore Zero;
    Put(Zero,FVector::ZeroVector);
    Zero.GetParticlesMutable()[0].RadiusCm=0;
    Zero.ComputeDensityPressure();
    TestTrue(TEXT("no positive width"),Zero.Probe.Fallbacks==1 && Zero.GetParticles()[0].DensityKgM3==0);
    return true;
}

WATER_NEIGHBOR_TEST(BitwiseParity)
{
    FCore A;
    A.SetBoundary(FBox(FVector(-500,-500,-2000),FVector(500,500,500)));
    for (int I=0;I<128;++I)
        Put(A,FVector((I%16)*3,(I/16)*8,250),2,FVector(0,0,10));
    A.Probe.Capture=true;
    FCore B=A; B.Probe.Brute=true;
    for (int I=0;I<120;++I)
    {
        if (I==20) { A.MergePair(0,1); B.MergePair(0,1); }
        if (I==40) { A.SplitGrain(0,7); B.SplitGrain(0,7); }
        if (I==60)
        {
            WaterSph::FVolume V; V.MassKg=2;
            A.SetVolume(V); B.SetVolume(V);
            A.WakeFromVolume(FVector(300,0,0),100,4); B.WakeFromVolume(FVector(300,0,0),100,4);
        }
        A.Step(1.f/60.f,7); B.Step(1.f/60.f,7);
        if (!Same(A,B)) { AddError(FString::Printf(TEXT("bit mismatch frame %d"),I)); return false; }
    }
    A.Params.GravityCmS2=B.Params.GravityCmS2=0;
    TestTrue(TEXT("signed zero"),Passes(A,B));
    return true;
}

WATER_NEIGHBOR_TEST(SubstepRebuild)
{
    FCore A;
    Put(A,FVector(-12,0,0),2,FVector(10000,0,0));
    Put(A,FVector::ZeroVector);
    Put(A,FVector(100,0,0));
    FCore B=A;
    for (int I=0;I<4;++I)
    {
        if (!Passes(A,B) || A.Probe.Builds!=2*(I+1)) return false;
    }
    A.Step(.005f,0); B.Step(.005f,0);
    TestTrue(TEXT("every CFL pass"),Same(A,B) && A.LastSubstepCount()>1 &&
        A.Probe.Builds==8+2*A.LastSubstepCount());
    return true;
}

WATER_NEIGHBOR_TEST(DenseWorstCase)
{
    FCore C;
    for (int I=0;I<512;++I) Put(C,FVector::ZeroVector);
    TestTrue(TEXT("all ordered pairs and no truncation"),Pairs(C) && C.Probe.Pairs[0].Num()==512*511);
    return true;
}

WATER_NEIGHBOR_TEST(MutableInput)
{
    FCore C;
    for (int I=0;I<12;++I) Put(C,FVector(I*10,0,0));
    FCore B=C;
    if (!Passes(C,B)) return false;
    for (auto* S:{&C,&B})
    {
        auto& X=S->GetParticlesMutable();
        X[0].Pos=X[1].Pos+FVector(1,0,0);
        X.RemoveAt(5);
        Put(*S,FVector(-3,0,0));
    }
    TestTrue(TEXT("mutable input"),Passes(C,B));
    return true;
}

WATER_NEIGHBOR_TEST(FrozenCells)
{
    FCore A;
    Put(A,FVector(0,0,50),2,FVector(10,0,0));
    Put(A,FVector(2,0,50),2,FVector(-10,0,0));
    FCore B=A;
    if (!Passes(A,B)) return false;
    for (auto* C:{&A,&B})
    {
        auto V=C->GetVolume(); V.bFrozen=true; V.TemperatureK=250;
        if (C->FreezeMovingPatch(V)!=2) return false;
        const auto Hash=C->HashState();
        C->ComputeDensityPressure(); C->StepForces(.01f);
        if (C->HashState()!=Hash || C->Probe.Accel.Num()!=0 || C->ThawMovingPatch(290)!=2) return false;
    }
    TestTrue(TEXT("thaw"),Passes(A,B));
    for (auto* C:{&A,&B})
    {
        for (auto& G:C->GetParticlesMutable()) { G.EnergyJ=0; G.Vel=FVector::ZeroVector; G.CooldownFrames=0; }
        C->Params.SleepFramesRequired=1;
        C->StepSleep(.01f);
        if (C->ParticleCount()!=0 || C->WakeFromVolume(FVector::ZeroVector,10,1)!=1) return false;
    }
    TestTrue(TEXT("sleep/wake"),Passes(A,B));
    return true;
}
#undef WATER_NEIGHBOR_TEST
}
#endif
