#include "Misc/AutomationTest.h"
#include "Runes/WaterSphCore.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Engine/World.h"
#include "World/SimLoadGovernor.h"
#include "GameFramework/WorldSettings.h"

namespace WaterPending
{
using WaterSph::FCore;
static void Put(FCore& C,double X,double V=0)
{
    C.AddLatticeGrain(FVector(X,0,0),FVector(V,0,0),2,WaterSph::ETier::LocalActive);
}
static FCore Prefix(bool Tail=true,bool Dense=false)
{
    FCore C;
    for (int I=0;I<512;++I) Put(C,0,Dense?0:I);
    if (Tail) { Put(C,50); Put(C,52); }
    C.Params.ActiveCapLocal=Dense?1:C.ParticleCount()-1;
    return C;
}
// Independent oracle for these uniform, unfrozen, unbounded 2 cm fixtures.
static int Pairs(const FCore& C)
{
    int Count=0;
    const auto& X=C.GetParticles();
    for (int I=0;I<X.Num();++I)
    for (int J=0;J<I;++J)
        if (X[I].Vel==X[J].Vel && X[I].TemperatureK==X[J].TemperatureK &&
            X[I].RegionId==X[J].RegionId && X[I].Tier==X[J].Tier &&
            FVector::Distance(X[I].Pos,X[J].Pos)<4.) ++Count;
    return Count;
}
static bool Bounded(const FCore& C)
{
    const auto S=C.LastCoarsen();
    return S.Visits<=32768 && S.Merges<=256 && S.Passes<=4 &&
        C.ParticleCount()<=4096 && S.Before-S.After==S.Merges;
}

#define WATER_PENDING_TEST(Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPending##Name, "Game.Water.Pending." #Name, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter) bool FPending##Name::RunTest(const FString&)

WATER_PENDING_TEST(StaticPrefixProgress)
{
    auto C=Prefix();
    TestEqual(TEXT("unique eligible pair"),Pairs(C),1);
    int Calls=0,Visits=0;
    while (!C.CapsRespected() && Calls<10)
    {
        C.EnforceCaps();
        const auto S=C.LastCoarsen();
        ++Calls;
        Visits+=S.Visits;
        AddInfo(FString::Printf(TEXT("PP static request=%d visits=%d rejected=%d merges=%d pending=%d"),Calls,S.Visits,S.Rejected,S.Merges,S.bExhausted));
        TestTrue(TEXT("bounded, no false completion"),Bounded(C) && !S.Unresolved());
    }
    AddInfo(FString::Printf(TEXT("PP static calls=%d total=%d actual=%d"),Calls,Visits,C.ParticleCount()));
    TestTrue(TEXT("finite tail progress"),C.CapsRespected() && C.ParticleCount()==513);
    TestTrue(TEXT("tail centre and cell volume"),C.GetParticles().Last().Pos.X==51 &&
        FMath::Abs(FMath::Cube(double(C.GetParticles().Last().RadiusCm))-16.)<16.e-6);
    return true;
}

WATER_PENDING_TEST(ContinuousChurn)
{
    auto C=Prefix();
    Put(C,-100,550);
    C.Params.ActiveCapLocal=514;
    auto& X=C.GetParticlesMutable();
    int Calls=0;
    for (;Calls<12 && !C.CapsRespected();++Calls)
    {
        X.Last().Pos.X-=1;
        C.EnforceCaps();
        TestTrue(TEXT("safe churn"),Bounded(C) && !C.LastCoarsen().Unresolved());
    }
    AddInfo(FString::Printf(TEXT("PP churn calls=%d actual=%d"),Calls,C.ParticleCount()));
    TestTrue(TEXT("stable tail reached"),C.CapsRespected() && X[512].Pos.X==51);
    // Live integration moving only an isolated grain. Distinct domains
    // disallow prefix merges but do not alter any solver predicates.
    auto D=Prefix(false,true);
    D.Params.ActiveCapLocal=514;
    D.Params.GravityCmS2=0;
    for (int I=0;I<512;++I) D.GetParticlesMutable()[I].RegionId=I+1;
    Put(D,50); Put(D,50); Put(D,-100,-10);
    int Frames=0;
    while (!D.CapsRespected() && Frames<12)
    {
        D.ComputeDensityPressure();
        D.StepForces(.001f);
        D.EnforceCaps();
        ++Frames;
        if (!Bounded(D) || D.LastCoarsen().Unresolved()) return false;
    }
    AddInfo(FString::Printf(TEXT("PP integrated churn requests=%d lastX=%.6f"),Frames,D.GetParticles().Last().Pos.X));
    TestTrue(TEXT("integration leaves tail reachable"),D.CapsRespected() && D.GetParticles().Last().Pos.X < -100.);
    return true;
}

WATER_PENDING_TEST(DenseCompatible)
{
    for (int R=0;R<5;++R)
    {
        auto C=Prefix(false,true);
        const double Start=FPlatformTime::Seconds();
        int Visits=0,Merges=0;
        for (int I=0;I<10;++I)
        {
            C.EnforceCaps();
            Visits+=C.LastCoarsen().Visits;
            Merges+=C.LastCoarsen().Merges;
            if (!Bounded(C)) return false;
        }
        const double Us=1.e6*(FPlatformTime::Seconds()-Start);
        AddInfo(FString::Printf(TEXT("PP dense visits=%d merges=%d totalUs=%.2f"),Visits,Merges,Us));
        double Mass=0,Vol=0;
        for (const auto& G:C.GetParticles()) { Mass+=G.MassKg; Vol+=FMath::Cube(double(G.RadiusCm)); }
        TestTrue(TEXT("dense mass and volume"),Merges>0 && FMath::Abs(Mass-4.096)<1.e-6 &&
            FMath::Abs(Vol-4096.)<=4096.e-6 && C.GetVolume().MassKg==0);
    }
    return true;
}
WATER_PENDING_TEST(CompleteNoPair)
{
    auto C=Prefix(false);
    TestEqual(TEXT("oracle no pairs"),Pairs(C),0);
    int Refused=0;
    for (int I=1;I<=8;++I)
    {
        C.EnforceCaps();
        const auto S=C.LastCoarsen();
        Refused+=S.Rejected;
        TestTrue(TEXT("unique coverage until final entry"),Bounded(C) && S.CoveredVisits==32768*I &&
            S.CoveredRows==64*I && S.bExhausted==(I<8) && S.Unresolved()==(I==8));
    }
    TestEqual(TEXT("all unordered candidates rejected once"),Refused,512*511/2);
    AddInfo(FString::Printf(TEXT("PP complete visits=%lld rows=%d refused=%d"),C.LastCoarsen().CoveredVisits,C.LastCoarsen().CoveredRows,Refused));
    C.EnforceCaps();
    TestTrue(TEXT("complete proof reused"),C.LastCoarsen().bCached && C.LastCoarsen().Unresolved() && C.LastCoarsen().Visits==0);
    return true;
}

WATER_PENDING_TEST(MutationInvalidation)
{
    for (int I=0;I<8;++I)
    {
        auto C=Prefix(false);
        auto& X=C.GetParticlesMutable();
        X[1].Vel=FVector::ZeroVector; X[1].EnergyJ=0;
        const auto Original=X[1];
        switch (I)
        {
            case 0:X[1].Pos.X=4;break;
            case 1:X[1].Vel.X=1;X[1].EnergyJ=4.e-7f;break;
            case 2:X[1].TemperatureK+=1.e-9;break;
            case 3:X[1].RadiusCm=1;break;
            case 4:X[1].RegionId=1;break;
            case 5:X[1].Tier=int32(WaterSph::ETier::Far);break;
            case 6:X[1].MassKg*=2;break;
            case 7:X[1].EnergyJ=1;break;
        }
        C.EnforceCaps();
        if (!TestTrue(TEXT("prefix pending"),C.LastCoarsen().bExhausted)) return false;
        X[1]=Original;
        if (!TestTrue(TEXT("mutation via retained alias"),C.LastCoarsen().bStale)) return false;
        for (int K=0;K<10 && !C.CapsRespected();++K)
        {
            C.EnforceCaps();
            if (!Bounded(C) || C.LastCoarsen().Unresolved()) return false;
        }
        TestTrue(TEXT("previously visited pair found"),C.CapsRespected() && X[0].MassKg==.016f);
    }
    FCore D;
    Put(D,0); Put(D,4);
    D.Params.ActiveCapLocal=1;
    auto& Alias=D.GetParticlesMutable();
    D.EnforceCaps();
    TestTrue(TEXT("support excluded"),D.LastCoarsen().Unresolved());
    Alias[1].Pos.X-=1.e-10;
    TestTrue(TEXT("subfloat movement invalidates proof"),D.LastCoarsen().bStale && !D.LastCoarsen().Unresolved());
    D.EnforceCaps();
    TestTrue(TEXT("new contact"),D.CapsRespected());
    FCore Big;
    Put(Big,1.e14); Put(Big,1.e14+1);
    Big.Params.ActiveCapLocal=1;
    Big.EnforceCaps();
    TestTrue(TEXT("unavailable distinct"),Big.LastCoarsen().bIndexUnavailable &&
        !Big.LastCoarsen().Unresolved() && !Big.LastCoarsen().bExhausted);
    return true;
}

WATER_PENDING_TEST(StructuralMutation)
{
    auto C=Prefix(false);
    C.EnforceCaps();
    auto& X=C.GetParticlesMutable();
    const auto M=[](const FCore& Core)
    {
        double Mass=Core.GetVolume().MassKg;
        for (const auto& G:Core.GetParticles()) Mass+=G.MassKg;
        return Mass;
    };
    const double Original=M(C);
    X.RemoveAt(0);
    Put(C,500);
    TestTrue(TEXT("same count new identities"),C.LastCoarsen().bStale);
    C.EnforceCaps();
    if (C.SplitGrain(511,123)<0 || !C.LastCoarsen().bStale) return false;
    for (int I=0;I<10 && C.ParticleCount()>512;++I)
    {
        C.EnforceCaps();
        if (!Bounded(C)) return false;
    }
    if (!TestTrue(TEXT("split remerged"),C.ParticleCount()==512 && FMath::Abs(M(C)-Original)<1.e-6)) return false;
    C.EnforceCaps();
    if (!C.LastCoarsen().bExhausted) return false;
    auto V=C.GetVolume();
    V.bFrozen=true; V.TemperatureK=260;
    if (C.FreezeMovingPatch(V)!=512) return false;
    const auto Hash=C.HashState();
    C.EnforceCaps();
    TestTrue(TEXT("frozen isolated"),C.HashState()==Hash && C.IceCells().Num()==512 && FMath::Abs(M(C)-Original)<1.e-6);
    if (C.ThawMovingPatch(295)!=512) return false;
    C.EnforceCaps();
    TestTrue(TEXT("fresh thaw"),!C.LastCoarsen().bResumed && C.LastCoarsen().bExhausted);
    C.Params.SleepFramesRequired=1;
    X.Last().CooldownFrames=0;
    C.StepSleep(.01f);
    if (!TestEqual(TEXT("natural sleep"),C.ParticleCount(),511)) return false;
    if (C.WakeFromVolume(FVector(600,0,0),20,1)!=1) return false;
    TestTrue(TEXT("wake rebuild and conservation"),!C.LastCoarsen().bResumed && Bounded(C) &&
        FMath::Abs(M(C)-Original)<1.e-6);
    return true;
}

WATER_PENDING_TEST(Determinism)
{
    auto A=Prefix(),B=Prefix();
    for (int I=0;I<10;++I)
    {
        if (I==2) for (auto* C:{&A,&B}) C->GetParticlesMutable()[4].RegionId=3;
        A.EnforceCaps(); B.EnforceCaps();
        const auto X=A.LastCoarsen(),Y=B.LastCoarsen();
        TestTrue(TEXT("fixed schedule"),A.HashState()==B.HashState() && X.Visits==Y.Visits &&
            X.Rejected==Y.Rejected && X.CoveredRows==Y.CoveredRows && X.Merges==Y.Merges);
    }
    TestTrue(TEXT("both complete"),A.CapsRespected() && B.CapsRespected());
    return true;
}

WATER_PENDING_TEST(SearchStateIsolation)
{
    auto A=Prefix(),B=Prefix();
    A.CoarsenOnce(); A.EnforceCaps(); B.EnforceCaps();
    TestTrue(TEXT("core-local cursor"),A.LastCoarsen().CoveredRows==128 && B.LastCoarsen().CoveredRows==64);
    A=Prefix();
    A.EnforceCaps();
    TestTrue(TEXT("reset"),A.LastCoarsen().CoveredRows==64 && !A.LastCoarsen().bResumed);
    return true;
}
#undef WATER_PENDING_TEST
}
#endif
