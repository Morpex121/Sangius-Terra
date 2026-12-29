#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Terrain/StTerrainLakePatch.h"
#include "Terrain/StTerrainLabGameMode.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/WaterEnergyOracle.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneTypes.h"
#include "GameFramework/WorldSettings.h"
#include "Engine/World.h"

namespace Am03Production
{
static void Frame(UWorld* W,float Dt=1.f/60.f)
{
    ++GFrameCounter;
    W->Tick(LEVELTICK_All,Dt);
}
static double Active(const WaterSph::FCore& C)
{
    double M=0;
    for (const auto& P:C.GetParticles()) M+=P.MassKg;
    return M;
}
static void Basin(WaterSph::FCore& C)
{
    WaterSph::FVolume V;
    V.Bounds=FBox(FVector(-1500,-1500,-600),FVector(1500,1500,0));
    V.MassKg=1000;
    V.TemperatureK=301;
    V.bWellMixed=false;
    C.SetVolume(V);
    C.SetBoundary(V.Bounds);
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAm03ProductionTick,"Game.Water.Production.WorldTick",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAm03ProductionTick::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("Am03WorldTick"));
    auto* W=Fixture.Get();
    if (!W->HasBegunPlay()) W->GetWorldSettings()->NotifyBeginPlay();
    auto* B=URuneShallowWaterSubsystem::Get(W);
    auto* Clock=W->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!TestTrue(TEXT("production subsystems"),B && Clock)) return false;
    auto& C=B->SphCore();
    Basin(C);
    C.bProbeWorldStep=true;
    Frame(W);
    TestTrue(TEXT("REST idle"),C.Work().Steps==0 && C.ParticleCount()==0 &&
        C.GetVolume().MassKg==1000 && C.GetVolume().TemperatureK==301);
    const FVector Point(0,0,-300);
    if (!TestEqual(TEXT("body wake"),StTerrain::WakeLakePatchFromBody(*B,Point,800,128,600),128)) return false;
    const auto Before=C.GetParticles()[0];
    const double Mass=Active(C);
    TestTrue(TEXT("single debit"),FMath::Abs(C.GetVolume().MassKg+Mass-1000)<1.e-6);
    const int32 Prior=Clock->GetExchangeSteps();
    Frame(W);
    const int32 WorldSteps=Clock->GetExchangeSteps()-Prior;
    if (!TestEqual(TEXT("still airborne"),C.ParticleCount(),128)) return false;
    const auto After=C.GetParticles()[0];
    AddInfo(FString::Printf(TEXT("AM03B world=%d solver=%lld sub=%lld z=%.9f->%.9f vz=%.9f->%.9f active=%.10f->%.10f rest=%.10f T=%.6f->%.6f"),
        WorldSteps,C.Work().Steps,C.Work().Substeps,Before.Pos.Z,After.Pos.Z,Before.Vel.Z,After.Vel.Z,
        Mass,Active(C),C.GetVolume().MassKg,Before.TemperatureK,After.TemperatureK));
    TestEqual(TEXT("one world step"),WorldSteps,1);
    TestTrue(TEXT("one solver step"),C.Work().Steps==1);
    TestTrue(TEXT("single gravity impulse"),After.Pos.Z<Before.Pos.Z && FMath::Abs(After.Vel.Z+980./60.)<1.e-4);
    TestTrue(TEXT("active state conserved"),Mass==Active(C) && After.TemperatureK==301);
    const uint64 Airborne=C.HashState();
    double MaxDQ=0;
    for (int I=0;I<120 && C.ParticleCount();++I)
    {
        Frame(W);
        double Q=C.GetVolume().MassKg*4217.*(C.GetVolume().TemperatureK-290.);
        for (const auto& G:C.GetParticles()) Q+=G.MassKg*4217.*(G.TemperatureK-290.);
        MaxDQ=FMath::Max(MaxDQ,FMath::Abs(Q-1000.*4217.*11.));
    }
    const auto Steps=C.Work().Steps;
    Frame(W);
    int32 Returned=0;
    for (const auto& E:C.Ledger()) if (E.Event==TEXT("SleepToVolume")) ++Returned;
    AddInfo(FString::Printf(TEXT("AM03B rest steps=%lld returned=%d mass=%.10f maxDQ=%.10f"),Steps,Returned,C.GetVolume().MassKg,MaxDQ));
    TestTrue(TEXT("sleep once then idle"),Steps>=30 && Returned==128 && !C.ParticleCount() && Steps==C.Work().Steps &&
        FMath::Abs(C.GetVolume().MassKg-1000.)<1.e-6 && MaxDQ<1.e-6);
    C=WaterSph::FCore();
    Basin(C);
    C.bProbeWorldStep=true;
    Frame(W);
    StTerrain::WakeLakePatchFromBody(*B,Point,800,128,600);
    Frame(W);
    TestTrue(TEXT("fixed replay"),C.HashState()==Airborne);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAm03FrameCost,"Game.Water.Production.FrameCost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAm03FrameCost::RunTest(const FString&)
{
    for (int32 N:{128,512})
    {
        CreatureFightFixture::FWorld Fixture(N==128?TEXT("Am03Small"):TEXT("Am03Large"));
        auto* W=Fixture.Get();
        if (!W->HasBegunPlay()) W->GetWorldSettings()->NotifyBeginPlay();
        auto* B=URuneShallowWaterSubsystem::Get(W);
        auto* Clock=W->GetSubsystem<URunePhysicsWorldSubsystem>();
        if (!B || !Clock) return false;
        auto& C=B->SphCore();
        Basin(C);
        C.bProbeWorldStep=true;
        const FVector Point(0,0,-300);
        for (int I=0;I<3;++I)
        {
            const auto Old=C.Work();
            const double Start=FPlatformTime::Seconds();
            int32 Created=0;
            for (int K=0;K<3;++K)
                Created+=StTerrain::WakeLakePatchFromBody(*B,Point+FVector(K*10,0,0),800,N,600);
            const double Wake=FPlatformTime::Seconds()-Start;
            const double TickStart=FPlatformTime::Seconds();
            Frame(W,I==2?.5f:1.f/60.f);
            const double World=FPlatformTime::Seconds()-TickStart;
            const auto& A=C.Work();
            AddInfo(FString::Printf(TEXT("AM03B n=%d frame=%d sources=3 created=%d steps=%lld sub=%lld wakes=%lld enforce=%lld single=%lld drop=%d us step=%.2f density=%.2f forces=%.2f boundary=%.2f sleep=%.2f coarsen=%.2f withdrawal=%.2f interactions=%.2f waterMeasured=%.2f worldTick=%.2f"),
                N,I,Created,A.Steps-Old.Steps,A.Substeps-Old.Substeps,A.Wakes-Old.Wakes,A.Enforces-Old.Enforces,
                A.Singles-Old.Singles,Clock->GetDroppedSteps(),1.e6*(A.StepSec-Old.StepSec),1.e6*(A.DensitySec-Old.DensitySec),
                1.e6*(A.ForceSec-Old.ForceSec),1.e6*(A.BoundarySec-Old.BoundarySec),1.e6*(A.SleepSec-Old.SleepSec),
                1.e6*(A.CoarsenSec-Old.CoarsenSec),1.e6*(A.WakeSec-Old.WakeSec),1.e6*Wake,
                1.e6*(Wake+A.StepSec-Old.StepSec),1.e6*World));
            TestEqual(TEXT("one withdrawal across sources"),Created,I==0?N:0);
            TestTrue(TEXT("bounded clock"),A.Steps-Old.Steps==(I==2?8:1));
            TestTrue(TEXT("no duplicate mass"),FMath::Abs(C.GetVolume().MassKg+Active(C)-1000)<1.e-6);
        }
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAm03MovingFreeze,"Game.Water.Production.MovingFreeze",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAm03MovingFreeze::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("Am03MovingFreeze"));
    auto* W=Fixture.Get();
    auto* Mode=W->SpawnActor<AStTerrainLabGameMode>();
    if (!Mode) return false;
    Mode->StartPlay();
    auto* Lake=Mode->GetLakeVolume();
    auto* B=URuneShallowWaterSubsystem::Get(W);
    auto* Clock=W->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!TestTrue(TEXT("lake subsystems"),Lake && B && Clock)) return false;
    auto* R=Lake->FindComponentByClass<URunePhysicsComponent>();
    auto* P=Lake->FindComponentByClass<UMaterialStatePresentationComponent>();
    if (!TestTrue(TEXT("phase route"),R && P)) return false;
    P->RefreshState();
    Lake->Tick(.016f);
    auto& C=B->SphCore();
    C.bProbeWorldStep=true;
    const auto Bounds=C.GetVolume().Bounds;
    const FVector Point=Bounds.GetCenter()+FVector(.7*Bounds.GetExtent().X,0,0);
    const double Original=C.GetVolume().MassKg;
    if (!TestEqual(TEXT("live patch"),StTerrain::WakeLakePatchFromBody(*B,Point,800,32),32)) return false;
    // Use the owning fixed clock between actor updates. No synthetic velocity.
    for (int I=0;I<12;++I) Clock->Tick(1.f/60.f);
    double KE=0, Pz=0;
    for (const auto& G:C.GetParticles())
    {
        KE+=.00005*G.MassKg*G.Vel.SizeSquared();
        Pz+=.01*G.MassKg*G.Vel.Z;
    }
    const double PatchMass=Active(C);
    TestTrue(TEXT("moving before phase"),C.Work().Steps==12 && KE>0 && Pz<0);
    const auto* State=Lake->FindComponentByClass<UMaterialStateComponent>();
    if (!State) return false;
    const auto& Profile=State->Profile;
    const double Cs=Profile.GetSpecificHeatForPhase(EMaterialPhase::Solid);
    const double Cl=Profile.GetSpecificHeatForPhase(EMaterialPhase::Liquid);
    const double Tm=Profile.MeltingPoint_K, Fusion=Profile.LatentHeatFusion_JPerKg;
    const double T0=Profile.Temperature_K, StartJ=R->GetMagicInjectionJ(TEXT("Cast"));
    const WaterEnergyOracle::FState Initial(C.GetParticles(),false,Tm,Cs,Cl,Fusion);
    AddInfo(Initial.Row(TEXT("beforeIsa")));
    const int32 First=C.Ledger().Num();
    FRuneCastContext Ctx;
    Ctx.CastDirection=-FVector::UpVector;
    Ctx.HitPosition=FVector(Point.X,Point.Y,Bounds.Max.Z);
    R->ApplyCast({FRune{ERuneId::Isa,1.f,FVector::ZeroVector}},Ctx);
    P->RefreshState();
    Lake->Tick(.016f);
    if (!TestTrue(TEXT("phase drained"),C.GetVolume().bFrozen && C.ParticleCount()==0)) return false;
    const double T1=Profile.Temperature_K;
    const double Q=R->GetMagicInjectionJ(TEXT("Cast"))-StartJ;
    const double ExpectedQ=State->GetMassKg()*(Cs*(T1-Tm)-Fusion-Cl*(T0-Tm));
    AddInfo(FString::Printf(TEXT("ENERGY1 bodyKg=%.10f T0=%.9f T1=%.9f Tm=%.9f Cs=%.6f Cl=%.6f Lf=%.6f Qcast=%.10f Qoracle=%.10f iceT=%.9f"),
        double(State->GetMassKg()),T0,T1,Tm,Cs,Cl,Fusion,Q,ExpectedQ,C.GetVolume().TemperatureK));
    const WaterEnergyOracle::FState Solid(C.IceCells(),true,Tm,Cs,Cl,Fusion);
    AddInfo(Solid.Row(TEXT("afterIsa")));
    TestTrue(TEXT("resolved ice retains mechanical state"),Initial.SameMotion(Solid));
    TestTrue(TEXT("Isa thermal source closes on body"),Q<0 && FMath::Abs(Q-ExpectedQ)<=1.e-6*FMath::Abs(ExpectedQ));
    TestTrue(TEXT("uniform patch receives its share once"),
        FMath::Abs(Solid.H-Initial.H-Q*PatchMass/State->GetMassKg())<=1.e-6*FMath::Abs(Solid.H-Initial.H));
    double Reported=0, Momentum=0, Latent=0;
    for (int I=First;I<C.Ledger().Num();++I)
    {
        const auto& E=C.Ledger()[I];
        Reported+=E.EnergyJ;
        Momentum+=E.ImpulseKgCmS;
        Latent+=E.EnthalpyJ;
    }
    AddInfo(FString::Printf(TEXT("AM03B freeze steps=%lld patchKg=%.10f massDelta=%.12f PzKgMS=%.10f KEJ=%.10f afterActive=%d ledgerImpulseKgCmS=%.10f ledgerEnergyJ=%.10f latentJ=%.10f expectedLatentJ=%.10f"),
        C.Work().Steps,PatchMass,C.GetVolume().MassKg-Original,Pz,KE,C.ParticleCount(),Momentum,Reported,Latent,PatchMass*350016.));
    TestTrue(TEXT("mass retained"),FMath::Abs(C.GetVolume().MassKg-Original)<1.e-6);
    TestTrue(TEXT("latent only"),FMath::Abs(Latent-PatchMass*350016.)<1.e-6);
    // Necessary audit condition only. Recording the loss alone cannot close physics.
    TestTrue(TEXT("freeze must not erase incoming mechanical state before accounting"),
        Reported>=KE-1.e-6 && Momentum>=FMath::Abs(Pz)*100.-1.e-6);
    if (!C.IceCells().IsEmpty())
    {
        const auto FirstIce=C.IceCells()[0];
        Clock->Tick(1.f/60.f);
        const auto& Second=C.IceCells()[0];
        TestTrue(TEXT("ice actually moves under gravity"),
            Second.Pos.Z<FirstIce.Pos.Z && FMath::Abs(Second.Vel.Z-FirstIce.Vel.Z+980./60.)<1.e-4);
        const WaterEnergyOracle::FState Prior(C.IceCells(),true,Tm,Cs,Cl,Fusion);
        TestTrue(TEXT("free ice K+U unchanged between casts"),
            FMath::Abs(Prior.K+Prior.U-Solid.K-Solid.U)<1.e-9);
        R->ApplyCast({FRune{ERuneId::Fehu,1.f,FVector::ZeroVector}},Ctx);
        P->RefreshState();
        Lake->Tick(.016f);
        const WaterEnergyOracle::FState Melt(C.GetParticles(),false,Tm,Cs,Cl,Fusion);
        AddInfo(Prior.Row(TEXT("beforeFehu")));
        AddInfo(Melt.Row(TEXT("afterFehu")));
        TestTrue(TEXT("moving thaw exact"),Prior.SameMotion(Melt) && !C.GetVolume().bFrozen &&
            C.IceCells().IsEmpty() && FMath::Abs(C.GetVolume().MassKg+Melt.M-Original)<1.e-6);
        const double Heat=R->GetMagicInjectionJ(TEXT("Cast"))-StartJ-Q;
        AddInfo(FString::Printf(TEXT("ENERGY1 Fehu Q=%.9f T=%.9f"),Heat,double(Profile.Temperature_K)));
        TestTrue(TEXT("thaw heat once"),Heat>0 &&
            FMath::Abs(Melt.H-Prior.H-Heat*PatchMass/State->GetMassKg())<=1.e-6*FMath::Abs(Melt.H-Prior.H));
    }
    return true;
}
}
#endif
