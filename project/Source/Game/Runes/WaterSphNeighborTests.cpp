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

WATER_NEIGHBOR_TEST(StableSleepCompaction)
{
    FCore C;
    WaterSph::FVolume Reservoir;
    Reservoir.MassKg=20.;
    C.SetVolume(Reservoir);
    TArray<uint64> Expected;
    double Added=0.;
    for(int32 I=0;I<256;++I)
    {
        Put(C,FVector(I*3.,0.,5.));
        auto& P=C.GetParticlesMutable().Last();
        if(I%3==1) { P.CooldownFrames=2; Expected.Add(P.Id); }
        else { P.LowEnergyFrames=C.Params.SleepFramesRequired-1; Added+=P.MassKg; }
    }
    C.StepSleep(C.Params.FixedDtS);
    if(!TestEqual(TEXT("survivor count"),C.ParticleCount(),Expected.Num())) return false;
    for(int32 I=0;I<Expected.Num();++I)
        if(C.GetParticles()[I].Id!=Expected[I]) return false;
    return TestTrue(TEXT("sleep mass"),FMath::Abs(C.GetVolume().MassKg-20.-Added)<1.e-9);
}

WATER_NEIGHBOR_TEST(BasinMotion)
{
    FCore C;
    WaterSph::FVolume Reservoir;
    Reservoir.MassKg=4000.;
    Reservoir.DensityKgM3=1000.f;
    Reservoir.Bounds=FBox(FVector(-100,-100,0),FVector(100,100,100));
    Reservoir.SurfaceZCm=100.f;
    C.SetVolume(Reservoir);
    C.SetBoundary(Reservoir.Bounds);
    double Initial=Reservoir.MassKg;
    for(int X=0;X<8;++X)
    for(int Y=0;Y<8;++Y)
    for(int Z=0;Z<8;++Z)
    {
        Put(C,FVector(-7.+2*X,-7.+2*Y,2.+2*Z));
        Initial+=C.GetParticles().Last().MassKg;
    }
    for(int I=0;I<600;++I) C.Step(C.Params.FixedDtS,11u);
    double M=C.GetVolume().MassKg,MaxSpeed=0.,Kxy=0.,Kz=0.;
    int32 Moving=0;
    for(const auto& P:C.GetParticles())
    {
        M+=P.MassKg;
        const double V=P.Vel.Size();
        if(V>=C.Params.MicroSpeedCmS) ++Moving;
        MaxSpeed=FMath::Max(MaxSpeed,V);
        Kxy+=.00005*P.MassKg*P.Vel.SizeSquared2D();
        Kz+=.00005*P.MassKg*P.Vel.Z*P.Vel.Z;
    }
    AddInfo(FString::Printf(TEXT("BASIN_MOTION active=%d overSpeed=%d vmax_cm_s=%.6f tangential_J=%.8g vertical_J=%.8g dm_kg=%.10g"),
        C.ParticleCount(),Moving,MaxSpeed,Kxy,Kz,M-Initial));
    // This diagnostic covers mass and finite motion only. SphSleepFullPath owns REST acceptance.
    return TestTrue(TEXT("mass and finite energy"),FMath::Abs(M-Initial)<1.e-6 && FMath::IsFinite(Kxy+Kz));
}

WATER_NEIGHBOR_TEST(InterleavedCache)
{
    FCore Seed;
    for(int I=0;I<512;++I)
        Put(Seed,FVector((I%64)*4.-128.,(I/64)*.4,100.));
    FCore A=Seed,B=Seed,Reference=Seed;
    B.Probe.DisableRowCache=true;
    A.Probe.Capture=B.Probe.Capture=true;
    if(!TestTrue(TEXT("cached vs brute"),Passes(A,Reference))) return false;
    B.ComputeDensityPressure();
    B.StepForces(.001f);
    TestTrue(TEXT("cached vs uncached"),Same(A,B));
    double Timings[2]={};
    for(int32 Run=0;Run<22;++Run)
    {
        for(int32 Order=0;Order<2;++Order)
        {
            const int32 Mode=(Order+Run)%2;
            auto Trial=Seed;
            Trial.Probe.DisableRowCache=Mode!=0;
            const double T=FPlatformTime::Seconds();
            Trial.ComputeDensityPressure();
            Trial.StepForces(.001f);
            if(Run>=2) Timings[Mode]+=FPlatformTime::Seconds()-T;
        }
    }
    AddInfo(FString::Printf(TEXT("NEIGHBOR_TIMING mean_ms cached=%.4f uncached=%.4f runs=20"),Timings[0]*50.,Timings[1]*50.));
    TestTrue(TEXT("less neighbourhood work"),A.Probe.RowHits>0 && A.Probe.RowGathers<B.Probe.RowGathers);
    AddInfo(FString::Printf(TEXT("NEIGHBOR_CACHE particles=%d gathers=%lld baseline=%lld hits=%lld bytes=%llu baselineBytes=%llu"),
        Seed.ParticleCount(),A.Probe.RowGathers,B.Probe.RowGathers,A.Probe.RowHits,A.Probe.Bytes,B.Probe.Bytes));
    return true;
}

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
WATER_NEIGHBOR_TEST(FinalRdParity)
{
    int Cases=0;
    for (int N:{128,512,2048,4096})
    for (int Layout=0;Layout<(N<=512?4:1);++Layout)
    {
        FCore A;
        for (int I=0;I<N;++I)
        {
            const int J=Layout==1?I%32:I;
            FVector X(2.*(J%16),2.*((J/16)%16),2.*(J/256));
            if (Layout==1) X.X+=60.*(I/32);
            if (Layout==3) X=FVector::ZeroVector;
            Put(A,X,Layout==2 && I%7==0?4.f:2.f,FVector(I%5,0,0));
        }
        FCore B=A;
        A.Probe.bFinalRdCsr=true;
        A.ConfigureVectorDistances(true);
        A.Probe.Count=A.Probe.Trace=B.Probe.Count=B.Probe.Trace=N<=128;
        if (A.ParticleCount()!=N || !Passes(A,B,.0001f)) return false;
        for (int K=0;K<3;++K) if (A.Probe.Pairs[K]!=B.Probe.Pairs[K]) return false;
        AddInfo(FString::Printf(TEXT("layout=%d N=%d reused=%lld fallback=%lld"),Layout,N,A.Probe.Reused,A.Probe.CsrFallbacks));
        ++Cases;
    }
    for (int N:{128,512,2048})
    for (int Mode=0;Mode<3;++Mode)
    {
        FCore A;
        int S=1;
        while (S*S*S<N) ++S;
        A.Params.GravityCmS2=0;
        A.Params.StiffnessPa=Mode==2?2000.f:0.f;
        for (int I=0;I<N;++I)
        {
            const double Phi=.37*I+.77, Speed=Mode==1?80.:5.;
            Put(A,FVector(2.*(I%S)+10,2.*((I/S)%S)+10,2.*(I/(S*S))+10),2,
                FVector(Speed*std::sin(Phi),Speed*std::sin(1.3*Phi+.7),Speed*std::sin(2.1*Phi+1.9)));
        }
        A.SetBoundary(FBox(FVector(-50,-50,-500),FVector(S*2+70,S*2+70,2000)));
        FCore B=A;
        A.Probe.bFinalRdCsr=true;
        B.Probe.Brute=true;
        A.Probe.Capture=B.Probe.Capture=true;
        const int Frames=N==128?10:(N==512?8:3);
        for (int I=0;I<Frames;++I)
        {
            A.Step(1.f/60.f,7);
            B.Step(1.f/60.f,7);
            if (!Same(A,B)) return false;
        }
        AddInfo(FString::Printf(TEXT("dynamic=%d N=%d frames=%d reused=%lld"),Mode,N,Frames,A.Probe.Reused));
        ++Cases;
    }
    return TestEqual(TEXT("RD2 layouts + dynamic"),Cases,19);
}

WATER_NEIGHBOR_TEST(FinalRdInvalidation)
{
    FCore Seed;
    for (int I=0;I<32;++I) Put(Seed,FVector(I*3,0,0));
    Seed.Probe.bFinalRdCsr=true;
    Seed.ComputeDensityPressure();
    if (!Seed.Probe.bReady) return false;
    for (int I=0;I<=14;++I)
    {
        FCore A=Seed;
        auto& X=A.GetParticlesMutable();
        switch (I)
        {
        case 0: break;
        case 1: X[0].Pos.X+=45; break;
        case 2: X[0].RadiusCm+=1; break;
        case 3: X.Pop(); break;
        case 4: X.Swap(0,1); break;
        case 5: X[1].RegionId++; break;
        case 6: X[1].Tier++; break;
        case 7: X[1].MassKg*=2; break;
        case 8: X[1].TemperatureK+=3; break;
        case 9: A.Params.RestDensityKgM3+=10; break;
        case 10: A.Params.StiffnessPa+=10; break;
        case 11: A.Params.Viscosity+=.01f; break;
        case 12: A.Params.PolyGamma+=1; break;
        case 13: A.CoarsenOnce(); break;
        case 14: X[0].Id+=1000; break;
        }
        FCore B=A;
        B.Probe.Brute=true;
        A.StepForces(.0001f); B.StepForces(.0001f);
        if (!Same(A,B) || A.Probe.Reused!=(I==0?1:0) || A.Probe.bReady) return false;
    }
    FCore Dense;
    for (int I=0;I<513;++I) Put(Dense,FVector::ZeroVector);
    Dense.Probe.bFinalRdCsr=true;
    FCore Golden=Dense;
    return TestTrue(TEXT("bounded CSR fallback"),Passes(Dense,Golden,.0001f) &&
        Dense.Probe.CsrFallbacks==1 && !Dense.Probe.Reused);
}

#undef WATER_NEIGHBOR_TEST
}
#endif
