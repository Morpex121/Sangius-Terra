#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Terrain/StTerrainLakePatch.h"
#include "GameFramework/WorldSettings.h"
#include "Engine/World.h"

namespace WaterNeighborCost
{
using WaterSph::FCore;
struct FSample
{
    TArray<double> Time;
    double Build=0,Gather=0,Sort=0,Density=0,Pressure=0,Viscosity=0,Boundary=0;
    int64 Hits=0,Candidates=0,Steps=0,Sub=0;
    uint64 Bytes=0,Hash=0;
    int32 Profiles=0;
    void Take(int R,double Seconds,const FCore& C,const WaterSph::FWaterWork& W,const WaterSph::FNeighborProbe& Prev)
    {
        const auto& P=C.Probe;
        if (R>=0) Time.Add(1.e6*Seconds);
        if (R==-1)
        {
            Candidates=P.Candidates-Prev.Candidates;
            Hits=P.Hits-Prev.Hits;
            Bytes=P.Bytes;
        }
        if (R < -1)
        {
            ++Profiles;
            Build+=P.Build-Prev.Build;
            Gather+=P.Gather-Prev.Gather;
            Sort+=P.Sort-Prev.Sort;
            Density+=C.Work().DensitySec-W.DensitySec;
            Pressure+=P.Pressure-Prev.Pressure;
            Viscosity+=P.Viscosity-Prev.Viscosity;
            Boundary+=C.Work().BoundarySec-W.BoundarySec;
        }
        Steps=C.Work().Steps-W.Steps;
        Sub=C.Work().Substeps-W.Substeps;
        Hash=C.HashState();
    }
    FString Report(const TCHAR* Label,int N,int Frame,int Brute)
    {
        Time.Sort();
        const int M=Time.Num();
        const double Scale=1.e6/Profiles;
        return FString::Printf(TEXT("NBR %s N=%d f=%d brute=%d n=%d steps=%lld sub=%lld median=%.2f p95=%.2f max=%.2f build=%.2f gather=%.2f sort=%.2f density=%.2f pressure=%.2f visc=%.2f boundary=%.2f candidates=%lld hits=%lld bytes=%llu"),
            Label,N,Frame,Brute,M,Steps,Sub,Time[M/2],Time[(95*M+99)/100-1],Time.Last(),Build*Scale,Gather*Scale,
            Sort*Scale,Density*Scale,Pressure*Scale,Viscosity*Scale,Boundary*Scale,Candidates,Hits,Bytes);
    }
};
static void Setup(FCore& C,int R,int B)
{
    C.Probe.Brute=B!=0;
    C.Probe.Timed=R < -1;
    C.Probe.Count=R==-1;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNeighborCostTest,"Game.Water.SphNeighbor.FrameCost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNeighborCostTest::RunTest(const FString&)
{
    for (int N:{128,512})
    {
        CreatureFightFixture::FWorld Fixture(N==128?TEXT("Nbr128"):TEXT("Nbr512"));
        auto* W=Fixture.Get();
        if (!W->HasBegunPlay()) W->GetWorldSettings()->NotifyBeginPlay();
        auto* Bridge=URuneShallowWaterSubsystem::Get(W);
        if (!Bridge) return false;
        auto& C=Bridge->SphCore();
        FSample Result[2][3];
        for (int R=-4;R<21;++R)
        {
            for (int Order=0;Order<2;++Order)
            {
                const int B=Order^(R&1);
                Bridge->ReleaseSplashParticles(Bridge->GetActiveFluidParticleCount());
                C=FCore();
                WaterSph::FVolume V;
                V.Bounds=FBox(FVector(-1500,-1500,-600),FVector(1500,1500,0));
                V.MassKg=1000; V.TemperatureK=301; V.bWellMixed=false;
                C.SetVolume(V); C.SetBoundary(V.Bounds);
                C.bProbeWorldStep=true;
                Setup(C,R,B);
                for (int F=0;F<3;++F)
                {
                    const auto Old=C.Work();
                    const auto Prev=C.Probe;
                    const double Start=FPlatformTime::Seconds();
                    int Spawned=0;
                    for (int K=0;K<3;++K)
                        Spawned+=StTerrain::WakeLakePatchFromBody(*Bridge,FVector(K*10,0,-300),800,N,600);
                    const double Interaction=FPlatformTime::Seconds()-Start;
                    ++GFrameCounter;
                    W->Tick(LEVELTICK_All,F==2?.5f:1.f/60.f);
                    auto& S=Result[B][F];
                    S.Take(R,Interaction+C.Work().StepSec-Old.StepSec,C,Old,Prev);
                    if (Spawned!=(F==0?N:0) || S.Steps!=(F==2?8:1) || S.Sub!=4*S.Steps ||
                        (Order && (S.Hash!=Result[1-B][F].Hash || S.Hits!=Result[1-B][F].Hits)))
                    {
                        AddError(FString::Printf(TEXT("protocol mismatch N=%d R=%d F=%d B=%d steps=%lld sub=%lld"),N,R,F,B,S.Steps,S.Sub));
                        return false;
                    }
                }
            }
        }
        for (int F=0;F<3;++F) for (int B:{1,0}) AddInfo(Result[B][F].Report(TEXT("world"),N,F,B));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNeighborLayouts,"Game.Water.SphNeighbor.LayoutCost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNeighborLayouts::RunTest(const FString&)
{
    const TCHAR* Labels[]={TEXT("uniform"),TEXT("cluster"),TEXT("variable"),TEXT("dense")};
    for (int N:{128,512,2048,4096})
    for (int L=0;L<(N>512?1:4);++L)
    {
        FCore Base;
        for (int I=0;I<N;++I)
        {
            const int J=L==1?I%32:I;
            FVector X(2*(J%16),2*((J/16)%16),2*(J/256));
            if (L==1) X.X+=60*(I/32);
            if (L==3) X=FVector::ZeroVector;
            const float Dx=L==2 && I%7==0?4.f:2.f;
            Base.AddLatticeGrain(X,FVector(I%5,0,0),Dx,WaterSph::ETier::LocalActive);
        }
        FSample Results[2];
        for (int R=N>512?-2:-4;R<(N>512?3:21);++R)
        for (int Order=0;Order<2;++Order)
        {
            const int B=Order^(R&1);
            FCore C=Base;
            Setup(C,R,B);
            const double T=FPlatformTime::Seconds();
            C.ComputeDensityPressure();
            const double Mid=FPlatformTime::Seconds();
            C.StepForces(.0001f);
            const double End=FPlatformTime::Seconds();
            auto& S=Results[B];
            S.Take(R,End-T,C,Base.Work(),Base.Probe);
            if (R < -1) S.Density+=Mid-T;
            if (Order && (S.Hash!=Results[1-B].Hash || S.Hits!=Results[1-B].Hits)) { AddError(TEXT("layout mismatch")); return false; }
        }
        for (int B:{1,0}) AddInfo(Results[B].Report(Labels[L],N,0,B));
    }
    return true;
}
}
#endif
