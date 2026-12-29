#if WITH_DEV_AUTOMATION_TESTS
#include "Runes/WaterSphNeighbors.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraLiquidFrameRoundTrip,"Game.Water.TerraLiquidFrame",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraLiquidFrameRoundTrip::RunTest(const FString&)
{
    WaterSph::FVolume Basin;
    Basin.Bounds=FBox(FVector(-500.),FVector(500.));
    Basin.MassKg=100.;
    WaterSph::FCore Live;
    Live.SetVolume(Basin);
    Live.SetBoundary(Basin.Bounds);
    Live.Params.bViscousBed=true;
    if(!Live.AddParticle(FVector(0,0,10),FVector(12,0,0),.125f,WaterSph::ETier::LocalActive)) return false;
    TArray<WaterSph::FLiquidAttractor> Fields;
    Fields.Add(WaterSph::FLiquidAttractor{FVector(100,0,10),200.,1.});
    Live.AdvanceLiquid(Live.Params.FixedDtS*2.,1,MakeArrayView(Fields));
    TestTrue(TEXT("field work and pending time"),Live.FieldWorkJ()>0. && Live.LiquidBacklogS()>0.);
    for(int32 Stage=0;Stage<2;++Stage)
    {
        if(Stage)
        {
            auto Ice=Live.GetVolume();
            Ice.bFrozen=true;
            Ice.TemperatureK=260.;
            if(!TestEqual(TEXT("freeze live patch"),Live.FreezeMovingPatch(Ice),1)) return false;
        }
        TArray<uint8> Bytes;
        double Kg=0.;
        FMemoryWriter Writer(Bytes,true);
        if(!TestTrue(TEXT("encode"),Live.SerializeLiquid(Writer,Kg))) return false;
        TestEqual(TEXT("mass counted once"),Kg,100.125);
        WaterSph::FCore Restored;
        Restored.SetVolume(Basin);
        Restored.SetBoundary(Basin.Bounds);
        FMemoryReader Reader(Bytes,true);
        if(!TestTrue(TEXT("decode"),Restored.SerializeLiquid(Reader,Kg))) return false;
        TestEqual(TEXT("same mechanics"),Restored.HashState(),Live.HashState());
        TestEqual(TEXT("field work"),Restored.FieldWorkJ(),Live.FieldWorkJ());
        TestEqual(TEXT("restored kg"),Kg,100.125);
        if(Stage)
        {
            const double Debt=Restored.LiquidBacklogS();
            const auto IceStart=Restored.IceCells()[0];
            Restored.AdvanceMovingIce(.01f,MakeArrayView(Fields));
            const auto IceEnd=Restored.IceCells()[0];
            TestTrue(TEXT("gravity and well move ice"),IceEnd.Pos.Z<IceStart.Pos.Z && IceEnd.Vel.X>IceStart.Vel.X);
            TestEqual(TEXT("ice does not consume queued liquid time"),Restored.LiquidBacklogS(),Debt);
            if(!TestEqual(TEXT("thaw resolved cells"),Restored.ThawMovingPatch(290.),1)) return false;
            TestTrue(TEXT("thaw preserves motion"),Restored.GetParticles()[0].Vel==IceEnd.Vel);
        }
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraFreeSurfacePressure,"Game.Water.TerraFreeSurfacePressure",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraFreeSurfacePressure::RunTest(const FString&)
{
    WaterSph::FCore Open;
    WaterSph::FVolume Basin;
    Basin.Bounds=FBox(FVector(-100.),FVector(100.));
    Basin.MassKg=20.;
    Open.SetVolume(Basin);
    Open.Params.GravityCmS2=0.f;
    Open.Params.Viscosity=0.f;
    for(int32 I=0;I<2;++I)
        if(!Open.AddLatticeGrain(FVector(3.*I,0.,0.),FVector::ZeroVector,2.f,WaterSph::ETier::LocalActive))
            return false;
    WaterSph::FCore Isolated=Open;
    Open.SetBoundary(Basin.Bounds);
    Open.ComputeDensityPressure();
    Isolated.ComputeDensityPressure();
    const auto& Surface=Open.GetParticles()[0];
    const auto& Reference=Isolated.GetParticles()[0];
    TestTrue(TEXT("same underfilled kernel"),Surface.DensityKgM3==Reference.DensityKgM3 &&
        Surface.DensityKgM3<Open.Params.RestDensityKgM3);
    TestTrue(TEXT("only the open surface releases tension"),Surface.PressurePa==0.f && Reference.PressurePa<0.f);
    Open.StepForces(.001f);
    TestTrue(TEXT("no spurious attraction"),Open.GetParticles()[0].Vel.IsZero() && Open.GetParticles()[1].Vel.IsZero());
    for(int32 I=0;I<8;++I)
        if(!Open.AddLatticeGrain(FVector((I&1)?.5:-.5,(I&2)?.5:-.5,(I&4)?.5:-.5),
            FVector::ZeroVector,2.f,WaterSph::ETier::LocalActive)) return false;
    Open.ComputeDensityPressure();
    TestTrue(TEXT("compression remains positive"),Open.GetParticles()[0].PressurePa>0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraRestReaction,"Game.Water.TerraRestReaction",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraRestReaction::RunTest(const FString&)
{
    for(bool Supported:{false,true})
    {
        WaterSph::FCore C;
        WaterSph::FVolume V;
        const FVector Origin(100000.,0.,0.);
        V.Bounds=FBox(Origin+FVector(-100.,-100.,0.),Origin+FVector(100.));
        V.MassKg=20.;
        C.SetVolume(V);
        C.SetBoundary(V.Bounds);
        C.Params.bViscousBed=true;
        const FVector Position=Origin+FVector(0.,0.,Supported?2.:12.);
        if(!C.AddLatticeGrain(Position,FVector(0.,.5,0.),2.f,WaterSph::ETier::LocalActive)) return false;
        const auto Before=C.GetParticles()[0];
        const FVector Impulse=Before.Vel*(.01*Before.MassKg);
        const FVector Moment=FVector::CrossProduct(Position*.01,Impulse);
        const double K=.00005*Before.MassKg*Before.Vel.SizeSquared();
        for(int32 I=0;I<C.Params.SleepCooldownFrames+C.Params.SleepFramesRequired+1;++I)
            C.StepSleep(C.Params.FixedDtS);
        if(!Supported)
        {
            TestEqual(TEXT("no bottom reaction in free water"),C.BedDissipationJ(),0.);
            TestEqual(TEXT("unsupported angular momentum retained"),C.ParticleCount(),1);
            continue;
        }
        TestEqual(TEXT("supported cell returns to rest"),C.ParticleCount(),0);
        TestTrue(TEXT("mass retained"),FMath::Abs(C.GetVolume().MassKg-20.-Before.MassKg)<1.e-10);
        TestTrue(TEXT("reaction closes linear and angular budgets"),
            C.BedMomentumKgMS().Equals(Impulse,1.e-12) && C.BedAngularMomentumKgM2S().Equals(Moment,1.e-12));
        TestTrue(TEXT("one heat credit"),FMath::Abs(C.BedDissipationJ()-K)<1.e-12 && C.SleepResidualJ()==0.);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraBedExchange,"Game.Water.TerraBedExchange",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraBedExchange::RunTest(const FString&)
{
    WaterSph::FCore C;
    WaterSph::FVolume V;
    V.Bounds=FBox(FVector(-100.,-100.,0.),FVector(100.));
    V.MassKg=20.;
    C.SetVolume(V);
    C.SetBoundary(V.Bounds);
    C.Params.bViscousBed=true;
    C.Params.GravityCmS2=0.f;
    if(!C.AddLatticeGrain(FVector(10.,12.,2.),FVector(40.,0.,0.),2.f,WaterSph::ETier::LocalActive))
        return false;
    const auto Before=C.GetParticles()[0];
    C.Step(C.Params.FixedDtS,11u);
    if(!TestEqual(TEXT("one mobile cell"),C.ParticleCount(),1)) return false;
    const auto& After=C.GetParticles()[0];
    const FVector P=(Before.Vel-After.Vel)*(.01*Before.MassKg);
    const FVector L=(FVector::CrossProduct(Before.Pos,Before.Vel)-
        FVector::CrossProduct(After.Pos,After.Vel))*(.0001*Before.MassKg);
    const double DeltaJ=.00005*Before.MassKg*(Before.Vel.SizeSquared()-After.Vel.SizeSquared());
    TestTrue(TEXT("finite shear without reversal"),After.Vel.X>0. && After.Vel.X<Before.Vel.X);
    TestTrue(TEXT("reaction impulse"),C.BedMomentumKgMS().Equals(P,1.e-10));
    TestTrue(TEXT("reaction moment"),C.BedAngularMomentumKgM2S().Equals(L,1.e-10));
    TestTrue(TEXT("energy accounted once"),FMath::Abs(C.BedDissipationJ()-DeltaJ)<1.e-10);
    return true;
}
#include "Terrain/StTerrainLakeVolume.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraLakeExchange,"Game.Water.TerraLakeExchange",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraLakeExchange::RunTest(const FString&)
{
    const FVector Origin=FVector::ZeroVector;
    const auto Wet=[](FBox Box){return AStTerrainLakeVolume::CylinderFraction(Box,FVector::ZeroVector,10.,0.,10.);};
    TestEqual(TEXT("dry corner"),Wet(FBox(FVector(8,8,1),FVector(10,10,5))),0.);
    TestTrue(TEXT("disk and half depth"),FMath::Abs(Wet(FBox(FVector(-10.),FVector(10.)))-UE_DOUBLE_PI/8.)<1.e-7);
    WaterSph::FCore C;
    WaterSph::FVolume Basin;
    Basin.Bounds=FBox(FVector(-100.,-100.,0.),FVector(100.));
    Basin.MassKg=100.;
    C.SetVolume(Basin);
    C.SetBoundary(Basin.Bounds);
    if(!C.AddLatticeGrain(FVector(0,0,10),Origin,2.f,WaterSph::ETier::LocalActive)) return false;
    const FBox Bounds(FVector(-5,-5,9),FVector(5,5,21));
    const FVector Com(0,0,15),V(0,0,-200);
    FVector Reaction;
    if(!TestTrue(TEXT("impact"),C.CoupleEntry(Bounds,Com,V,1.,Reaction))) return false;
    const auto& G=C.GetParticles()[0];
    TestTrue(TEXT("reaction"),Reaction.Z>0. && (Reaction+G.Vel*double(G.MassKg)).IsNearlyZero());
    TestTrue(TEXT("work"),FMath::Abs(.00005*G.MassKg*G.Vel.SizeSquared()-C.BodyWorkJ()+C.EntryDissipationJ())<1.e-8);
    const FVector After=V+Reaction;
    TestFalse(TEXT("no repeated impact"),C.CoupleEntry(Bounds,Com,After,1.,Reaction));
    TArray<uint8> Bytes;
    double Kg=0.;
    FMemoryWriter Writer(Bytes,true);
    if(!C.SerializeLiquid(Writer,Kg)) return false;
    WaterSph::FCore Loaded;
    Loaded.SetVolume(Basin);
    Loaded.SetBoundary(Basin.Bounds);
    FMemoryReader Reader(Bytes,true);
    if(!Loaded.SerializeLiquid(Reader,Kg)) return false;
    TestTrue(TEXT("exchange survives load"),Loaded.EntryMomentumKgMS()==C.EntryMomentumKgMS() &&
        Loaded.BodyWorkJ()==C.BodyWorkJ() && Loaded.EntryDissipationJ()==C.EntryDissipationJ());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraFlowDrag,"Game.Water.TerraFlowDrag",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraFlowDrag::RunTest(const FString&)
{
    WaterSph::FCore C;
    WaterSph::FVolume Basin;
    Basin.Bounds=FBox(FVector(-500.),FVector(500.));
    Basin.MassKg=100.;
    C.SetVolume(Basin);
    C.SetBoundary(Basin.Bounds);
    const FVector Stream(80,0,0),Com(0,0,10);
    for(int32 I=-60;I<=60;++I)
        if(!C.AddLatticeGrain(Com+FVector(I*4.,0,0),Stream,2.f,WaterSph::ETier::LocalActive)) return false;
    auto Reference=C;
    WaterSph::FNeighborProbe Probe;
    WaterSph::FNeighborGrid Grid(C.GetParticles(),false,Probe);
    const FBox B=FBox::BuildAABB(Com,FVector(3,1,1));
    FVector J,Direct;
    if(!TestTrue(TEXT("comoving"),C.CoupleDrag(B,Com,Stream,1.,.04,J,&Grid) && J.IsZero())) return false;
    if(!TestTrue(TEXT("current carries body"),C.CoupleDrag(B,Com,FVector::ZeroVector,1.,.04,J,&Grid) && J.X>0.)) return false;
    TestTrue(TEXT("grid preserves pair order"),Reference.CoupleDrag(B,Com,FVector::ZeroVector,1.,.04,Direct) &&
        J==Direct && C.HashState()==Reference.HashState());
    FVector P=J;
    double Energy=.00005*J.SizeSquared();
    for(const auto& G:C.GetParticles())
    {
        P+=(G.Vel-Stream)*double(G.MassKg);
        Energy+=.00005*G.MassKg*(G.Vel.SizeSquared()-Stream.SizeSquared());
    }
    TestTrue(TEXT("momentum"),P.IsNearlyZero());
    TestTrue(TEXT("dissipation"),C.EntryDissipationJ()>0. && FMath::Abs(Energy+C.EntryDissipationJ())<1.e-9);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraWakeBudget,"Game.Water.TerraWakeBudget",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraWakeBudget::RunTest(const FString&)
{
    WaterSph::FCore C;
    WaterSph::FVolume Basin;
    Basin.Bounds=FBox(FVector(-100.,-100.,0.),FVector(100.));
    Basin.MassKg=800000.;
    C.SetVolume(Basin);
    C.SetBoundary(Basin.Bounds);
    if(!TestEqual(TEXT("two full and one partial"),C.WakeFromVolume(FVector(0,0,10),20.f,4,.019),3)) return false;
    double Kg=0.;
    const auto& Cells=C.GetParticles();
    for(int32 I=0;I<Cells.Num();++I)
    {
        Kg+=Cells[I].MassKg;
        for(int32 J=0;J<I;++J)
            TestTrue(TEXT("distinct sites"),Cells[I].Pos!=Cells[J].Pos);
    }
    TestTrue(TEXT("only available mass"),Kg<=.019 && Kg>.019-1.e-9);
    TestTrue(TEXT("reservoir closure"),FMath::Abs(C.GetVolume().MassKg+Kg-Basin.MassKg)<1.e-8);
    WaterSph::FCore Floor;
    Floor.SetVolume(Basin);
    Floor.SetBoundary(Basin.Bounds);
    if(!Floor.AddLatticeGrain(FVector(10,0,2),FVector::ZeroVector,2.f,WaterSph::ETier::LocalActive)) return false;
    Floor.Step(Floor.Params.FixedDtS,1u);
    TestEqual(TEXT("support does no work"),Floor.ImpactDissipationJ(),0.);
    TestTrue(TEXT("support absorbs momentum"),Floor.WallMomentumKgMS().Z<0.);
    Floor.GetParticlesMutable()[0].Vel.Z=-200.;
    Floor.Step(Floor.Params.FixedDtS,1u);
    TestTrue(TEXT("impact dissipates"),Floor.ImpactDissipationJ()>0.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraFieldDebt,"Game.Water.TerraFieldDebt",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraFieldDebt::RunTest(const FString&)
{
    WaterSph::FCore Base;
    WaterSph::FVolume V;
    V.Bounds=FBox(FVector(-500.),FVector(500.));
    V.MassKg=20.;
    Base.SetVolume(V);
    Base.SetBoundary(V.Bounds);
    auto Live=Base;
    if(!Live.AddLatticeGrain(FVector(0,0,50),FVector::ZeroVector,2.f,WaterSph::ETier::LocalActive))
        return false;
    auto Deferred=Live;
    const double Dt=Live.Params.FixedDtS;
    TArray<WaterSph::FLiquidAttractor> Fields;
    Fields.Add(WaterSph::FLiquidAttractor{FVector(100,0,50),300.,3.});
    Live.AdvanceLiquid(Dt,128,MakeArrayView(Fields));
    Deferred.AdvanceLiquid(Dt,1,MakeArrayView(Fields));
    if(!TestTrue(TEXT("split first frame"),Deferred.LiquidBacklogS()>0.)) return false;
    Fields[0].CenterCm.X=-100.;
    Live.AdvanceLiquid(Dt,128,MakeArrayView(Fields));
    Deferred.AdvanceLiquid(Dt,0,MakeArrayView(Fields));
    double Kg=0.;
    TArray<uint8> Bytes;
    FMemoryWriter Writer(Bytes,true);
    if(!Deferred.SerializeLiquid(Writer,Kg)) return false;
    auto Loaded=Base;
    FMemoryReader Reader(Bytes,true);
    if(!Loaded.SerializeLiquid(Reader,Kg)) return false;
    Loaded.AdvanceLiquid(0.,256,{});
    TestEqual(TEXT("deferred source order"),Loaded.HashState(),Live.HashState());
    TestEqual(TEXT("no retroactive work"),Loaded.FieldWorkJ(),Live.FieldWorkJ());
    TestEqual(TEXT("accepted both spans"),Loaded.LiquidRejectedS(),0.);
    return true;
}
#endif
