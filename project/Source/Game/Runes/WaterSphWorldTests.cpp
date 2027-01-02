#if WITH_DEV_AUTOMATION_TESTS
#include "Runes/WaterSphNeighbors.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "World/TerraSphObservation.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraSphIsolationTest,"Game.Water.TerraSphObserverIsolation",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraSphIsolationTest::RunTest(const FString&)
{
    using namespace TerraSphObservation;
    for(const int32 Count:{31,32,64,128,129})
    {
        WaterSph::FVolume Basin;
        Basin.Bounds=FBox(FVector(-500.),FVector(500.));
        Basin.MassKg=100.;
        WaterSph::FCore Live;
        Live.SetVolume(Basin);
        Live.SetBoundary(Basin.Bounds);
        for(int32 I=0;I<Count;++I)
            if(!Live.AddLatticeGrain(FVector(1.5*(I%8),1.5*(I/8),10.),FVector(I%3,0.,0.),
                2.f,WaterSph::ETier::LocalActive)) return false;
        Live.ComputeDensityPressure();
        Live.NotifyBoundaryChange(FVector(0,0,10));
        int32 Callbacks=0;
        Live.Probe.Observe=[&Callbacks](float,const TArray<WaterSph::FParticle>&,const TArray<FVector>&){ ++Callbacks; };
        auto Snapshot=[&](TArray<uint8>& Bytes)
        {
            double Kg=0.;
            FMemoryWriter Writer(Bytes,true);
            return Live.SerializeLiquid(Writer,Kg) && !Writer.IsError();
        };
        TArray<uint8> Before;
        if(!TestTrue(TEXT("archive live patch"),Snapshot(Before))) return false;
        const auto Hash=Live.HashState();
        const int32 Receipts=Live.Ledger().Num();
        const auto Hits=Live.Work().Hits;
        const bool InRange=Count>=32 && Count<=128;
        for(int32 Case=0;Case<3;++Case)
        {
            const auto Result=Compare(Live,Case==2?1:0,Case==1);
            const auto Expected=!InRange || Case==2 ? EResult::Skipped : Case==1 ? EResult::Mismatch : EResult::Match;
            TArray<uint8> After;
            if(!TestTrue(FString::Printf(TEXT("SPHOBS count=%d case=%d status=%d"),Count,Case,int32(Result)),
                Result==Expected && Snapshot(After) && Before==After && Hash==Live.HashState() &&
                Receipts==Live.Ledger().Num() && Hits==Live.Work().Hits && Callbacks==0)) return false;
        }
    }
    return true;
}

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
        TArray<uint8> Bytes;
        double SavedKg=0.;
        FMemoryWriter Writer(Bytes,true);
        if(!TestTrue(TEXT("archive settled parcel"),C.SerializeLiquid(Writer,SavedKg))) return false;
        auto Restore=[&](WaterSph::FCore& Dest)
        {
            FMemoryReader Reader(Bytes,true);
            double ReadKg=0.;
            return Dest.SerializeLiquid(Reader,ReadKg) && ReadKg==SavedKg && Reader.AtEnd();
        };
        auto Next=C;
        if(!TestTrue(TEXT("resume receipts without replay"),Restore(Next) && Next.SleepReceiptCount()==1 &&
            Next.HashState()==C.HashState() && Next.BedDissipationJ()==C.BedDissipationJ())) return false;
        Next.NotifyCamera(Position);
        TestTrue(TEXT("camera leaves saved water alone"),Next.SleepReceiptCount()==1 && Next.ParticleCount()==0);
        if(!TestEqual(TEXT("withdraw one parcel from restored reservoir"),
            Next.WakeFromVolume(Position,8.f,1),1)) return false;
        Next.StepSleep(Next.Params.FixedDtS);
        Next.NotifyFieldDeposit(Next.Params.WakeFieldEnergyJ*2.f,Position);
        double Total=Next.GetVolume().MassKg;
        for(const auto& P:Next.GetParticles()) Total+=P.MassKg;
        TestTrue(TEXT("field refreshes the withdrawn parcel without mass loss"),Next.ParticleCount()==1 && Next.GetParticles()[0].CooldownFrames==Next.Params.SleepCooldownFrames &&
            Next.SleepReceiptCount()==1 && FMath::Abs(Total-SavedKg)<1.e-9 &&
            Next.BedDissipationJ()==C.BedDissipationJ());
        const int32 At=Bytes.Num()-sizeof(uint64)-sizeof(int32);
        Bytes[At]^=2;
        auto Rejected=C;
        TestFalse(TEXT("receipt corruption rejected"),Restore(Rejected));
        // Recreate the exact v5 layout (same mechanics, no counter).
        Bytes.SetNum(At);
        const uint32 LegacyTag=0x53504835;
        FMemory::Memcpy(Bytes.GetData(),&LegacyTag,sizeof(LegacyTag));
        const uint64 Previous=C.HashState();
        Bytes.Append(reinterpret_cast<const uint8*>(&Previous),sizeof(Previous));
        auto Legacy=C;
        TestTrue(TEXT("old reservoir loads with historical counter absent"),
            Restore(Legacy) && Legacy.SleepReceiptCount()==0 && Legacy.HashState()==Previous);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraFilmExchange,"Game.Water.TerraFilmExchange",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraFilmExchange::RunTest(const FString&)
{
    WaterSph::FCore C;
    WaterSph::FVolume V;
    V.Bounds=FBox(FVector(-100.,-100.,0.),FVector(100.));
    V.MassKg=20.;
    V.DensityKgM3=1000.f;
    C.SetVolume(V);
    C.SetBoundary(V.Bounds);
    C.Params.bViscousBed=true;
    C.Params.GravityCmS2=0.f;
    constexpr float Dt=.001f;
    // At the end of one substep the parcel is at (-97,-96) cm.
    // Four tiles receive 3/8, 1/8, 3/8, 1/8 of its momentum.
    if(!C.AddLatticeGrain(FVector(-97.-double(Dt)*20.,-96.,2.),FVector(20.,0.,0.),
        2.f,WaterSph::ETier::LocalActive)) return false;
    const auto Before=C.GetParticles()[0];
    auto Slip=C;
    Slip.Params.bViscousBed=false;
    C.Step(Dt,11u);
    Slip.Step(Dt,11u);
    if(!TestTrue(TEXT("one physical substep"),C.LastSubstepCount()==1 && C.ParticleCount()==1 &&
        Slip.ParticleCount()==1)) return false;
    const auto& After=C.GetParticles()[0];
    const double Depth=Before.MassKg/(1000.*.04*.04);
    const double K=3.*double(C.Params.Viscosity)*Dt/1000.;
    const double Wide=.375*Depth,Narrow=.125*Depth;
    const double Expected=.75*std::exp(-K/(Wide*Wide))+.25*std::exp(-K/(Narrow*Narrow));
    TestTrue(TEXT("momentum of four different film columns"),FMath::Abs(After.Vel.X-20.*Expected)<1.e-7);
    TestTrue(TEXT("free slip has no shear"),Slip.GetParticles()[0].Vel.X==20. && Slip.BedDissipationJ()==0.);
    TestTrue(TEXT("momentum closes"),FMath::Abs(C.BedMomentumKgMS().X-
        .01*Before.MassKg*(20.-After.Vel.X))<1.e-12);
    TestTrue(TEXT("dissipation closes"),FMath::Abs(C.BedDissipationJ()-
        .00005*Before.MassKg*(400.-After.Vel.SizeSquared()))<1.e-12);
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
