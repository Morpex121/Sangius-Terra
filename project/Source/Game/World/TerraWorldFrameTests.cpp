#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "World/ZoneStateSubsystem.h"
#include "World/TerraSystemLinks.h"
#include "World/TerraSteam.h"
#include "AM/Convergence/SteamDrive.h"
#include "RenderTimer.h"
#include "DynamicRHI.h"
#include "Runes/HealthComponent.h"
#include "Combat/StatusEffectComponent.h"
#include "Creature/CreatureGameplayTags.h"
#include "Creature/CreatureData.h"
#include "Creature/EcologicalEffectSubsystem.h"
#include "NPC/BasicNPC.h"
#include "Casting/CastRequest.h"
#include "Runes/RuneEffectSolver.h"
#include "World/GameTimeSubsystem.h"
#include "SMS/SmsYardResponse.h"
#include "SMS/SmsSection3D.h"
#include "WMS/WmsCopperRuntime.h"
#include "Playable/PlayableLabDirector.h"
#include "Playable/PlayableLabJournalSave.h"
#include "Playable/PlayableYardSave.h"
#include "Terrain/StTerrainForestSave.h"
#include "Terrain/StTerrainWorld.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Runes/RuneBuoyancyComponent.h"
#include "Runes/RuneWaterSplashPresenter.h"
#include "Runes/SliceDust.h"
#include "World/SimLoadGovernor.h"
#include "NiagaraSystem.h"
#include "Components/BoxComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "Misc/ScopeExit.h"
#include "Kismet/GameplayStatics.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/SliceRouter.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/GravityWellActor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Physics/EMNetworkSubsystem.h"
#include "Physics/ChemTuning.h"
#include "Materials/MaterialContactReactions.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "CharacterPhysics/MatterSeparationSoftMaterial.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraGripMaterialTest,"Game.Central.GripMaterial",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraGripMaterialTest::RunTest(const FString&)
{
    constexpr double Stretch=1.1;
    constexpr double Fiber=Stretch*Stretch-1.;
    const double Nominal=790000.*(Stretch-1./(Stretch*Stretch))+
        40000.*Stretch*Fiber*FMath::Exp(4.*Fiber*Fiber);
    TestTrue(TEXT("analytic incompressible axial force"),
        FMath::Abs(MatterSeparationRd::GripStrain(.003*Nominal)-.1)<1.e-6);
    TestEqual(TEXT("relaxed at zero force"),MatterSeparationRd::GripStrain(0.),0.);
    TestTrue(TEXT("reject compression"),MatterSeparationRd::GripStrain(-1.)<0.);
    TestTrue(TEXT("no extrapolation past range"),MatterSeparationRd::GripStrain(1.e12)<0.);
    return true;
}

#include "World/TerraWakeCascade.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraWakeCoverageTest,"Game.SimLoad.WakeCoverageK5",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraWakeCoverageTest::RunTest(const FString&)
{
    constexpr int32 N=200000;
    constexpr uint64 Epoch=42;
    TerraActivity::FCascade Graph(1024,Epoch);
    Graph.Resize(N);
    TBitArray<> Required(false,N);
    uint64 Seed=12345;
    int32 First=INDEX_NONE;
    for(int32 I=0;I<N;++I)
    {
        Seed=Seed*6364136223846793005ULL+1442695040888963407ULL;
        const int32 Id=int32((Seed>>33)%N);
        if(!I) First=Id;
        Required[Id]=true;
        if(!Graph.Request(Id,TerraActivity::Mechanical,Epoch)) return false;
    }
    const auto& Stats=Graph.Stats();
    if(!TestTrue(TEXT("one pending wake per target, reserve bounded by frontier"),
        Graph.Backlog()==126491 && Stats.Requests==N && Stats.Unique==126491 &&
        Stats.PeakReady==1024 && Stats.PeakReserve==125467 && Stats.DuplicateMasks==73509)) return false;
    while(Graph.Backlog()) Graph.Drain(127);
    auto Missing=[&](int32 Drop)
    {
        int32 Lost=0;
        for(int32 I=0;I<N;++I)
            if(Required[I] && (I==Drop || !(Graph.Mask(I)&TerraActivity::Mechanical))) ++Lost;
        return Lost;
    };
    const int32 Lost=Missing(INDEX_NONE), Negative=Missing(First);
    AddInfo(FString::Printf(TEXT("K5 seed=12345 requests=%llu unique=%llu repeats=%llu reserve=%llu wait_pops=%llu missing=%d negative=%d"),
        Stats.Requests,Stats.Unique,Stats.DuplicateMasks,Stats.PeakReserve,Stats.MaxWaitPops,Lost,Negative));
    if(!TestTrue(TEXT("exact coverage and one controlled miss"),
        !Lost && Negative==1 && Stats.Served==Stats.Unique && Stats.MaxWaitPops==126490)) return false;
    Graph.Request(First,TerraActivity::Thermal,Epoch);
    Graph.Request(First,TerraActivity::Mechanical,Epoch);
    Graph.Drain(1);
    TestTrue(TEXT("new channel still runs on a previously served vertex"),
        Stats.Unique==126491 && Stats.Served==126492 && Graph.Mask(First)==3);

    WaterSph::FCore Water;
    if(!Water.AddLatticeGrain(FVector::ZeroVector,FVector(5.,0.,0.),2.f,WaterSph::ETier::LocalActive)) return false;
    const auto& Work=Water.Work();
    const auto Before=Water.Ledger().Num();
    Water.NotifyBoundaryChange(FVector::ZeroVector);
    Water.NotifyBoundaryChange(FVector::ZeroVector);
    TestTrue(TEXT("two receipts, one recipient and one identical write saved"),
        Water.Ledger().Num()==Before+2 && Water.Ledger().Last().Count==1 &&
        Work.WakeRequests==2 && Work.Hits==2 && Work.UniqueHits==1 &&
        Work.RepeatHits==1 && Work.RedundantWrites==1 && !Work.UnclassifiedHits);
    Water.StepSleep(Water.Params.FixedDtS);
    Water.NotifyBoundaryChange(FVector::ZeroVector);
    return TestTrue(TEXT("sleep boundary admits the same recipient again"),
        Work.UniqueHits==2 && Work.Hits==3 && Work.RedundantWrites==1 &&
        Water.GetParticles()[0].CooldownFrames==Water.Params.SleepCooldownFrames);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraActivityTest,"Game.Central.ActivityContinuity",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraActivityTest::RunTest(const FString&)
{
    using FGovernor=USimLoadGovernorSubsystem;
    if(!TestTrue(TEXT("aged work remains bounded, invalid debt refuses admission"),
       FGovernor::LiquidStepBudget(3,.0,.01,true)==3 &&
       FGovernor::LiquidStepBudget(3,.02,.01,true)==6 &&
       FGovernor::LiquidStepBudget(3,.08,.01,true)==12 &&
       FGovernor::LiquidStepBudget(3,.08,.01,false)==3 &&
       !FGovernor::LiquidStepBudget(1,-1.,.01,true))) return false;
    for(int32 Cap:{0,1,2,64})
    {
        TerraActivity::FCascade Graph(Cap,42);
        Graph.Resize(5);
        Graph.Connect(0,0); Graph.Connect(0,1); Graph.Connect(1,0); Graph.Connect(0,2);
        Graph.Connect(1,3); Graph.Connect(2,3); Graph.Connect(3,3);
        if(Graph.Request(0,1,41) || !Graph.Request(0,1,42)) return false;
        Graph.Drain(1);
        if(!Graph.Backlog() || !Graph.Request(0,64,42)) return false;
        Graph.Drain(10);
        if(!TestTrue(TEXT("cycle, self-edge and diamond with overflow"),!Graph.Backlog() &&
            Graph.Mask(0)==65 && Graph.Mask(1)==65 && Graph.Mask(2)==65 && Graph.Mask(3)==65 && !Graph.Mask(4))) return false;
    }
    WaterSph::FCore Direct;
    for(int32 I=0;I<128;++I)
        if(!Direct.AddLatticeGrain(FVector(32.*(I-64),0.,0.),FVector(5.,0.,0.),2.f,WaterSph::ETier::LocalActive)) return false;
    auto Indexed=Direct;
    Indexed.ConfigureIndexedWake(true);
    for(int32 I=0;I<64;++I)
    {
        const FVector P(32.*(I-32),0.,0.);
        Direct.NotifyBoundaryChange(P);
        Indexed.NotifyBoundaryChange(P);
        if(!TestTrue(TEXT("indexed wake agrees with dense wake"),Direct.HashState()==Indexed.HashState() &&
           Direct.Ledger().Last().Count==Indexed.Ledger().Last().Count)) return false;
        if(I==16) { Direct.StepForces(.001f); Indexed.StepForces(.001f); }
    }
    AddInfo(FString::Printf(TEXT("INDEX_TEST direct=%lld candidates=%lld hits=%lld indexed=%lld"),
        Direct.Work().Scanned,Indexed.Work().Scanned,Indexed.Work().Hits,Indexed.IndexedWakes()));
    return TestTrue(TEXT("same material work with fewer distance checks"),
        Indexed.IndexedWakes()==64 && Indexed.Work().Hits==Direct.Work().Hits &&
        Indexed.Work().UniqueHits==Direct.Work().UniqueHits && Indexed.Work().RepeatHits==Direct.Work().RepeatHits &&
        Indexed.Work().Hits==Indexed.Work().UniqueHits+Indexed.Work().RepeatHits &&
        Indexed.Work().Hits>0 && Indexed.Work().Scanned<Direct.Work().Scanned);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraWholeWorldTest,"Game.Central.WholeWorld",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FTerraWholeWorldTest::RunTest(const FString&)
{
    int32 Stage=0;
    if(!FParse::Value(FCommandLine::Get(),TEXT("TerraFrameProbe="),Stage) || Stage<0 || Stage>5 ||
       !FPaths::ProjectSavedDir().Contains(TEXT("WorldProbe-"))) return false;
    UWorld* W=nullptr;
    for(const auto& C:GEngine->GetWorldContexts())
        if(C.WorldType==EWorldType::Game && FTerraWorldFrame::Get(C.World())) W=C.World();
    if(!TestNotNull(TEXT("world"),W)) return false;
    auto* F=FTerraWorldFrame::Get(W);
    auto* Z=W->GetSubsystem<UZoneStateSubsystem>();
    const FName Id=Z->ResolveZoneId();
    TActorIterator<APlayableLabDirector> Director(W);
    if(!TestTrue(TEXT("zone ready"),Director && Z->HasStoneTargets(Id) && Z->IsSnapshotApplied(Id))) return false;
    const int64 Expected=Stage==0 ? 0 : Stage==5 ? 2 : Stage==4 ? 1 : Stage-1;
    if(!TestTrue(TEXT("one generation"),F->Valid() && F->Revision()==Expected)) return false;
    auto Find=[W](FName Key)->AActor*
    {
        for(TActorIterator<AActor> It(W);It;++It)
            if(!It->IsHidden() && ZoneBodyPersistence::FindBodyId(*It)==Key) return *It;
        return nullptr;
    };
#include "World/TerraProfile.inl"
    if(!F->Links || F->Links->Resources.Num()!=(FParse::Param(FCommandLine::Get(),TEXT("TerraMixedLab"))?6:5)) return false;
    for(const auto& Resource:F->Links->Resources)
    {
        auto* Source=Find(FName(*Resource.Id));
        auto* Material=Source?Source->FindComponentByClass<UMaterialStateComponent>():nullptr;
        if(!TestTrue(TEXT("WGS ore material restored"),Material &&
            Material->Profile.MaterialName==FName(*Resource.Material))) return false;
    }
    const FString TreeKey=TEXT("TT0_Acacia");
    const FString TreeOrigin=FTerraWorldFrame::LabTreeOrigin(TreeKey);
    auto* LabTree=Find(FName(*TreeKey));
    if(!TestTrue(TEXT("authored tree belongs to the forest generation"),
        F->LabTreeOrigins.Contains(TreeOrigin) && LabTree &&
        LabTree->ActorHasTag(TEXT("ForestBody")) && LabTree->ActorHasTag(FName(*TreeOrigin)))) return false;
    auto* Fluid=URuneShallowWaterSubsystem::Get(W);
    auto* LakeClock=Fluid?Fluid->ReservoirClock.Get():nullptr;
    if(!TestNotNull(TEXT("reservoir process owner"),LakeClock)) return false;
    if(!TestTrue(TEXT("common clock owns live liquid after restoration"),
        F->CanSimulate() && F->SceneBatch.IsBound() && F->LakeBatch.IsBound() &&
        Fluid->IsWorldSimulationActive())) return false;
    if(Expected>0)
    {
        const auto* SavedSystems=Cast<UTerraSystemsSave>(F->Read(FTerraWorldFrame::Systems));
        if(!TestTrue(TEXT("material ledger covers forest and yard"),
            SavedSystems && SavedSystems->MaterialLedgerVersion==3 && !SavedSystems->MaterialLedger.IsEmpty())) return false;
    }
    if(Stage==1)
    {
        if(!LakeClock->RestoreClockRates(.5f,.75f)) return false;
    }
    else
    {
        TestEqual(TEXT("reservoir process rate restored"),LakeClock->GetStellarField().TimeRate,.5f);
        TestEqual(TEXT("reservoir actor rate restored independently"),LakeClock->GetOwner()->CustomTimeDilation,.75f);
    }
    auto* BasinActor=Cast<AStTerrainLakeVolume>(LakeClock->GetOwner());
    if(!TestNotNull(TEXT("thermal and mechanical lake have one owner"),BasinActor)) return false;
    auto& Liquid=Fluid->SphCore();
    auto LakeKg=[&]()
    {
        double Mass=Liquid.GetVolume().MassKg+BasinActor->GetLocalThermalMassKg();
        for(const auto& P:Liquid.GetParticles()) Mass+=P.MassKg;
        return Mass;
    };
    if(Stage==5)
    {
        const auto* Saved=Cast<UTerraSystemsSave>(F->Read(FTerraWorldFrame::Systems));
        UMaterialStateComponent* Plate=nullptr;
        for(TActorIterator<AActor> It(W);It;++It)
            if(It->ActorHasTag(TEXT("TerraGroundElectrode"))) Plate=It->FindComponentByClass<UMaterialStateComponent>();
        if(!TestTrue(TEXT("restored oxidized plate from repaired revision"),Saved && Plate &&
            Saved->GroundPlate.OxidationLevel>0.f && Plate->Profile.OxidationLevel==Saved->GroundPlate.OxidationLevel &&
            Plate->Profile.ElectricalConductivity==Saved->GroundPlate.ElectricalConductivity)) return false;
        const double InitialMass=LakeKg();
        const double Ice=BasinActor->GetLocalIceMassKg();
        const auto Center=Liquid.GetVolume().Bounds.GetCenter();
        const FVector Hit(Center.X,Center.Y,Liquid.GetVolume().SurfaceZCm);
        if(!TestTrue(TEXT("ice belongs to repaired revision"),Ice>0. && Saved->Ice.Num()==1)) return false;
        for(int32 I=0;I<8 && BasinActor->GetLocalIceMassKg()>0.;++I)
            if(!BasinActor->ApplyLocalThermalRune(ERuneId::Fehu,Hit,FVector::DownVector,1.f)) return false;
        if(!TestTrue(TEXT("thaw returns exactly one inventory"),BasinActor->GetLocalIceMassKg()==0. &&
            FMath::Abs(LakeKg()-InitialMass)<1.e-6)) return false;
        // Use the real thawed patch and the same FIFO that is saved by FrameLake.
        if(Liquid.ParticleCount()==0) Fluid->WakeOnFieldDeposit(W,Hit,2.f*Liquid.Params.WakeFieldEnergyJ);
        const double Step=Liquid.Params.FixedDtS;
        const double Previous=Liquid.FieldWorkJ();
        const int64 Substeps=Liquid.Work().Substeps;
        TArray<WaterSph::FLiquidAttractor> Sources;
        Sources.Add(WaterSph::FLiquidAttractor{Hit+FVector(300.,0.,0.),1500.,6.});
        Liquid.ConfigureLiveRows(true);
        Liquid.ConfigureVectorDistances(true);
        Liquid.AdvanceLiquid(Step*2.,0,MakeArrayView(Sources));
        const double HeldS=Liquid.LiquidBacklogS();
        if(!TestTrue(TEXT("zero budget queues field without advancing particles"),HeldS>=Step*2. &&
            Liquid.Work().Substeps==Substeps && Liquid.FieldWorkJ()==Previous)) return false;
        const int32 Count=USimLoadGovernorSubsystem::LiquidStepBudget(3,HeldS,Step,true);
        Liquid.AdvanceLiquid(0.,Count,{});
        AddInfo(FString::Printf(TEXT("WORLD_TEST active count=%d debt=%.8g remaining=%.8g work=%.9g reuse=%lld vector=%lld checked=%d safe=%d"),
            Liquid.ParticleCount(),HeldS,Liquid.LiquidBacklogS(),Liquid.FieldWorkJ()-Previous,
            Liquid.RowReuseCount(),Liquid.VectorBatches(),int32(Liquid.CheckedLiveRows()),int32(Liquid.UsingSafeRows())));
        if(!TestTrue(TEXT("thawed water consumes the queued source with matching scalar pressure"),
           Count>=6 && Liquid.LiquidBacklogS()<HeldS && Liquid.FieldWorkJ()!=Previous &&
           Liquid.RowReuseCount()>0 && Liquid.VectorBatches()>0 && Liquid.CheckedLiveRows() &&
           !Liquid.UsingSafeRows() && FMath::Abs(LakeKg()-InitialMass)<1.e-6)) return false;
        AddInfo(FString::Printf(TEXT("WORLD_TEST recovery oxidation=%.9g sigma=%.9g thawed=%.9g residual_kg=%.12g"),
            Plate->Profile.OxidationLevel,Plate->Profile.GetEffectiveConductivity(),Ice,LakeKg()-InitialMass));
        return true;
    }
    if(Stage==1)
    {
        const double InitialKg=LakeKg();
        const double InitialHeat=BasinActor->GetLocalThermalEnergyJ();
        const float ChargeBefore=LakeClock->GetStoredCharge();
        const auto Point=Liquid.GetVolume().Bounds.GetCenter();
        const FVector Hit(Point.X,Point.Y,Liquid.GetVolume().SurfaceZCm);
        if(!TestTrue(TEXT("Fehu wakes a real liquid sample from REST"),Liquid.ParticleCount()==0 &&
            BasinActor->ApplyLocalThermalRune(ERuneId::Fehu,Hit,FVector::DownVector,.2f) &&
            Liquid.ParticleCount()>0 && Liquid.ParticleCount()<=Liquid.Params.ActiveCapLocal &&
            BasinActor->GetLocalThermalEnergyJ()-InitialHeat>=Liquid.Params.WakeFieldEnergyJ)) return false;
        const int32 Active=Liquid.ParticleCount();
        const double Heat=BasinActor->GetLocalThermalEnergyJ();
        Fluid->WakeOnFieldDeposit(W,Hit,2.f*Liquid.Params.WakeFieldEnergyJ);
        if(!TestTrue(TEXT("repeated wake cannot create mass, charge or heat"),
            Liquid.ParticleCount()==Active && LakeClock->GetStoredCharge()==ChargeBefore &&
            FMath::Abs(LakeKg()-InitialKg)<1.e-6 && BasinActor->GetLocalThermalEnergyJ()==Heat)) return false;
        // An explicit component owns drag instead of the catalogue overlap path.
        // Place a moving probe in this same patch before committing revision 1.
        auto* Probe=W->SpawnActor<AActor>();
        if(!Probe) return false;
        ON_SCOPE_EXIT { Probe->Destroy(); };
        auto* Box=NewObject<UBoxComponent>(Probe);
        Probe->SetRootComponent(Box);
        Box->InitBoxExtent(FVector(10.));
        Box->SetMobility(EComponentMobility::Movable);
        Box->SetCollisionProfileName(TEXT("PhysicsActor"));
        Box->SetCollisionResponseToAllChannels(ECR_Ignore);
        Box->RegisterComponent();
        // Ford mode snaps the thermal tile to a hexagon. The original cast
        // point may be wet but outside the footprint of its active grains.
        FVector PatchMean=FVector::ZeroVector;
        for(const auto& Grain:Liquid.GetParticles()) PatchMean+=Grain.Pos;
        PatchMean/=double(Active);
        Box->SetWorldLocation(PatchMean-FVector(0,0,1));
        Box->SetSimulatePhysics(true);
        Box->SetPhysicsLinearVelocity(FVector(18.,0.,0.));
        auto* Float=URuneBuoyancyComponent::AddToActor(Probe);
        if(!TestTrue(TEXT("movable lake probe"),Float && Box->IsSimulatingPhysics())) return false;
        const double Lost0=Liquid.EntryDissipationJ(),Credit0=BasinActor->GetContactHeatCreditJ();
        const FVector P0=Liquid.EntryMomentumKgMS();
        const FVector V0=Box->GetPhysicsLinearVelocity();
        const double BodyKg=Box->GetMass();
        // Chaos queues AddImpulse until the next solve. Read that actual
        // game-thread accumulator, not only the pre-solve body velocity.
        const auto Handle=Box->GetBodyInstance()->GetPhysicsActorHandle();
        if(!Handle) return false;
        const FVector Pending0=Handle->GetGameThreadAPI().LinearImpulse();
        AddInfo(FString::Printf(TEXT("WORLD_TEST probe active=%d tile_delta_cm=%.4f vx=%.6f body_kg=%.6f"),
            int32(Fluid->IsWorldSimulationActive()),FVector::Dist2D(PatchMean,Hit),V0.X,BodyKg));
        Float->StepBuoyancy(1.f/60.f);
        const double Lost=Liquid.EntryDissipationJ()-Lost0;
        const FVector Received=Liquid.EntryMomentumKgMS()-P0;
        const FVector BodyDelta=((Box->GetPhysicsLinearVelocity()-V0)*BodyKg+
            Handle->GetGameThreadAPI().LinearImpulse()-Pending0)*.01;
        AddInfo(FString::Printf(TEXT("WORLD_TEST float wet=%.6f lift=%.6f impulse=%.9g lost_J=%.9g residual=%.9g"),
            Float->GetLastSubmergedFraction(),Float->GetLastBuoyancyAccelZ(),Received.X,Lost,(BodyDelta+Received).Size()));
        if(!TestTrue(TEXT("wet body and patch exchange momentum and book loss once"),
            Float->IsInWater() && Float->GetLastBuoyancyAccelZ()>0.f && Received.X>0. && Lost>0. &&
            (BodyDelta+Received).Size()<1.e-6 && FMath::Abs(LakeKg()-InitialKg)<1.e-6 &&
            FMath::Abs(BasinActor->GetContactHeatCreditJ()-Credit0-Lost)<1.e-10)) return false;
    }
    else
    {
        const auto* PriorLake=Cast<UTerraSystemsSave>(F->Read(FTerraWorldFrame::Systems));
        if(!TestTrue(TEXT("hot lake resumes in the shared revision"),PriorLake &&
            !PriorLake->LiquidPatch.IsEmpty() && PriorLake->InjectedJ>=Liquid.Params.WakeFieldEnergyJ &&
            PriorLake->LakeContactHeatJ>0. && BasinActor->GetContactHeatCreditJ()>=PriorLake->LakeContactHeatJ &&
            BasinActor->GetLocalThermalEnergyJ()==PriorLake->InjectedJ &&
            Liquid.ParticleCount()+Liquid.SleepReceiptCount()>0)) return false;
    }
    AddInfo(FString::Printf(TEXT("WORLD_TEST lake stage=%d live=%d rested=%d kg=%.9f field_J=%.9f bed_J=%.9f"),
        Stage,Liquid.ParticleCount(),Liquid.SleepReceiptCount(),LakeKg(),
        BasinActor->GetLocalThermalEnergyJ(),Liquid.BedDissipationJ()));
    AActor* Rock=Find(TEXT("TT3_Granite"));
    auto* Basalt=Find(TEXT("TT4_Basalt"));
    if(!TestTrue(TEXT("all source identities"),Basalt && Find(TEXT("TT5_Copper")) && (!!Rock==(Expected<2)))) return false;
    auto* M=Basalt->FindComponentByClass<UMaterialStateComponent>();
    if(!M) return false;
    if(Expected)
    {
        auto* J=Cast<UPlayableLabJournalSave>(F->Read(FTerraWorldFrame::Journal));
        auto* Y=Cast<UPlayableYardSave>(F->Read(FTerraWorldFrame::Yard));
        auto* Trees=Cast<UStTerrainForestSave>(F->Read(FTerraWorldFrame::Forest));
        if(!TestTrue(TEXT("whole set"),J && J->CompletedSteps.Contains(9) && Y && Y->Parts.Num()==3 && Trees && Trees->Version==1)) return false;
        const int32 TreeIndex=Trees->Origins.Find(TreeOrigin);
        if(!TestTrue(TEXT("tree identity survives the same save as mineral resources"),
            Trees->Removed.Contains(TreeOrigin) && Trees->Bodies.IsValidIndex(TreeIndex) &&
            Trees->Bodies[TreeIndex].BodyId==FName(*TreeKey))) return false;
        auto* Regional=Cast<UTerraSystemsSave>(F->Read(FTerraWorldFrame::Systems));
        if(!TestTrue(TEXT("ground electrode in same frame"),Regional &&
            Regional->GroundPlate.BodyId==TEXT("StationGround") &&
            Regional->GroundPlate.MaterialId==TEXT("Iron") && Regional->GroundPlate.MassKg>0.)) return false;
        if(!TestTrue(TEXT("saved terrain cells"),Regional && Regional->RegionVersion==1 &&
            Regional->Regions.IsValidIndex(Regional->ActiveRegion) && !Regional->WorkshopRegion.IsEmpty())) return false;
        bool Seen=false;
        for(const auto& R:Z->GetBodyRecords(Id))
            if(R.BodyId==TEXT("TT4_Basalt")) Seen=R.MaterialId==TEXT("Basalt") && R.MassKg==M->GetMassKg() &&
                F->bBasaltExact && R.InternalEnergyJ==178365248. && R.State.TemperatureK==315.f &&
                M->Profile.Temperature_K>295.f;
        if(!TestTrue(TEXT("basalt mass and heat restored"),Seen)) return false;
    }
    const double ProbeStart=FPlatformTime::Seconds();
    auto* Climate=W->GetSubsystem<UEMNetworkSubsystem>();
    if(!Climate) return false;
    if(Stage==1) Climate->SetAmbientHumidity(.25f);
    if(!TestEqual(TEXT("background humidity follows the selected revision"),
        Climate->GetAmbientHumidity(),Stage==3?.625f:.25f)) return false;
    if(Stage==2) Climate->SetAmbientHumidity(.625f);
    AddInfo(FString::Printf(TEXT("WORLD_TEST climate stage=%d RH=%.3f"),Stage,Climate->GetAmbientHumidity()));
    auto& Drive=F->Links->LabDrive;
    if(Stage==1)
    {
        Drive.Enabled=true;
        F->Links->bLabHeating=true;
        for(int32 I=0;I<50;++I) F->Links->AdvanceLabHeat(W,.1);
        F->Links->bLabHeating=false;
        if(!TestTrue(TEXT("A current to vapor to external work"),!F->Links->bDriveFault &&
            Drive.Heat==10000. && Drive.Work>0. && Drive.Vapor>0. && TerraDrive::Valid(Drive))) return false;
    }
    else
    {
        auto* Prior=Cast<UTerraSystemsSave>(F->Read(FTerraWorldFrame::Systems));
        if(!TestTrue(TEXT("E sealed load restored"),Prior && Prior->LabDrive.Enabled &&
            Prior->LabDrive.Heat==10000. && Drive.Enabled && !F->Links->bLabHeating)) return false;
        if(!TestTrue(TEXT("breaker belongs to this revision"),
            Prior->bDriveFault==(Stage==3) && F->Links->bDriveFault==Prior->bDriveFault)) return false;
        if(Stage==3)
        {
            TActorIterator<AStTerrainWorld> StationTerrain(W);
            const auto XY=F->Links->LabRoute.StationCm;
            double GroundM=0.;
            if(!StationTerrain || !StationTerrain->SampleRegionHeightM(XY.X*.01,XY.Y*.01,GroundM)) return false;
            const FVector Switch(XY,GroundM*100.);
            if(!TestTrue(TEXT("latched revision preserves heat exported before cutoff"),
               Drive.RadiatedJ>0. && Drive.RadiatedJ==Prior->LabDrive.RadiatedJ)) return false;
            AddInfo(FString::Printf(TEXT("WORLD_TEST restored radiator_J=%.9g"),Drive.RadiatedJ));
            const double Held=Drive.Elapsed;
            F->Links->AdvanceLabHeat(W,.02);
            if(!TestTrue(TEXT("Fehu cannot reclose, remote Isa ignored, local Isa acknowledges with no power"),
               Held==Prior->LabDrive.Elapsed && Drive.Elapsed==Held &&
               !F->Links->SwitchLabHeat(Switch,true) &&
               !F->Links->SwitchLabHeat(Switch+FVector(0,0,1.e6),false) && F->Links->bDriveFault &&
               F->Links->SwitchLabHeat(Switch,false) && !F->Links->bDriveFault &&
               !F->Links->bLabHeating && Drive.Heat==10000. && Drive.Elapsed==Held)) return false;
            AddInfo(TEXT("WORLD_TEST breaker restored latched, local off acknowledged, no power replay"));
        }
        auto Reference=Drive;
        if(!TerraDrive::Advance(Reference,.015,false) ||
           !TerraDrive::Advance(Reference,.017-.015,false)) return false;
        F->Links->AdvanceLabHeat(W,.017);
        if(!TestTrue(TEXT("restored drive runs a real 15ms segment and 2ms tail"),
           !F->Links->bDriveFault && Drive.Elapsed==Reference.Elapsed && Drive.Heat==Reference.Heat &&
           Drive.X==Reference.X && Drive.Speed==Reference.Speed && Drive.Energy==Reference.Energy &&
           Drive.Vapor==Reference.Vapor && Drive.Work==Reference.Work)) return false;
        AddInfo(TEXT("WORLD_TEST adaptive drive 15ms + 2ms restored, unpowered"));
        const double BeforeS=Drive.Elapsed;
        F->Links->AdvanceLabHeat(W,.01);
        if(!TestTrue(TEXT("C/E power interruption and restart without replay"),
            !F->Links->bDriveFault && Drive.Elapsed>BeforeS && Drive.Heat==10000. && TerraDrive::Valid(Drive))) return false;
    }
    AddInfo(FString::Printf(TEXT("DRIVE stage=%d cost_ms=%.4f heat=%.8g vapor=%.9g work=%.9g K=%.6f Pa=%.6f"),
        Stage,(FPlatformTime::Seconds()-ProbeStart)*1000.,Drive.Heat,Drive.Vapor,Drive.Work,Drive.Kelvin,TerraDrive::Pressure(Drive)));
    if(Stage==2)
    {
        const auto PriorDrive=Drive;
        const double Delivered=F->Links->LabHeatJ;
        F->Links->bLabHeating=true;
        F->Links->AdvanceLabHeat(W,.65);
        if(!TestTrue(TEXT("overrun trips before either heater consumes the interval"),
           F->Links->bDriveFault && !F->Links->bLabHeating &&
           Drive.Elapsed==PriorDrive.Elapsed && Drive.Heat==PriorDrive.Heat &&
           Drive.Work==PriorDrive.Work && Drive.Energy==PriorDrive.Energy &&
           Drive.X==PriorDrive.X && F->Links->LabHeatJ==Delivered)) return false;
        AddInfo(TEXT("WORLD_TEST breaker 650ms rejected atomically"));
    }
    if(Stage==3)
    {
        auto& Station=*F->Links;
        TActorIterator<AStTerrainWorld> TerrainAtStation(W);
        const auto XY=Station.LabRoute.StationCm;
        double GroundM=0.;
        if(!TerrainAtStation || !TerrainAtStation->SampleRegionHeightM(XY.X*.01,XY.Y*.01,GroundM)) return false;
        const FVector Hit(XY,GroundM*100.);
        if(!Station.SwitchLabHeat(Hit,true)) return false;
        const thermo::Params Spec;
        int32 Accepted=0;
        for(;Accepted<500;++Accepted)
        {
            const auto Before=Drive;
            const double OreJ=Station.LabHeatJ;
            Station.AdvanceLabHeat(W,.1);
            if(!Station.bDriveFault) continue;
            if(!TestTrue(TEXT("thermal limit leaves both heaters and piston unchanged"),
               !Station.bLabHeating && Drive.Elapsed==Before.Elapsed && Drive.Heat==Before.Heat &&
               Drive.Work==Before.Work && Drive.Stop==Before.Stop && Drive.Speed==Before.Speed &&
               Drive.Kelvin==Before.Kelvin && Drive.Energy==Before.Energy && Drive.X==Before.X &&
               Drive.RadiatedJ==Before.RadiatedJ && Drive.Vapor==Before.Vapor && Station.LabHeatJ==OreJ)) return false;
            break;
        }
        const auto Hot=Drive;
        const double MarginJ=TerraDrive::MassKg*Spec.c_l*(Spec.T_max-Hot.Kelvin);
        if(!TestTrue(TEXT("piston against atmosphere reaches its stop before thermal cutoff"),
           Accepted>0 && Accepted<500 && Station.bDriveFault && Hot.X==Spec.x_max && Hot.Speed==0. &&
           Hot.Stop>0. && FMath::Abs(Hot.Vapor-TerraDrive::MassKg)<1.e-12 &&
           FMath::Abs(Hot.Work-Spec.p_ext*Spec.piston_area*(Spec.x_max-Spec.x_min))<1.e-5 &&
           MarginJ>=0. && MarginJ<TerraDrive::PowerW*.1 && TerraDrive::Valid(Hot) &&
           !Station.SwitchLabHeat(Hit,true) && Station.SwitchLabHeat(Hit,false))) return false;
        for(int32 I=0;I<30;++I) Station.AdvanceLabHeat(W,.1);
        const double OutJ=Drive.RadiatedJ-Hot.RadiatedJ;
        const double ColdK=Drive.Kelvin;
        const auto LimitJ=[&](double K)
        {
            return 3.*Spec.piston_area*PhysicalUnits::StefanBoltzmann*
                (std::pow(K,4.)-std::pow(Spec.T0,4.));
        };
        if(!TestTrue(TEXT("cooling closes the reservoir balance and allows the same interval"),
           !Station.bDriveFault && !Station.bLabHeating && Drive.Heat==Hot.Heat && ColdK<Hot.Kelvin &&
           OutJ>=LimitJ(ColdK) && OutJ<=LimitJ(Hot.Kelvin) && OutJ>TerraDrive::PowerW*.1 &&
           FMath::Abs(Hot.Energy-Drive.Energy-OutJ)<1.e-5 && TerraDrive::Valid(Drive) &&
           Station.SwitchLabHeat(Hit,true))) return false;
        Station.AdvanceLabHeat(W,.1);
        if(!TestTrue(TEXT("restart does not replay rejected interval"),
           !Station.bDriveFault && Station.bLabHeating && Drive.Heat==Hot.Heat+TerraDrive::PowerW*.1 &&
           FMath::Abs(Drive.Elapsed-Hot.Elapsed-3.1)<1.e-8 && TerraDrive::Valid(Drive) &&
           Station.SwitchLabHeat(Hit,false))) return false;
        AddInfo(FString::Printf(TEXT("WORLD_TEST radiator high_K=%.8f low_K=%.8f out_J=%.8f stop_J=%.8f work_J=%.8f restart_J=%.8f"),
            Hot.Kelvin,ColdK,OutJ,Hot.Stop,Hot.Work,Drive.Heat-Hot.Heat));
    }
    const double MaterialStart=FPlatformTime::Seconds();
    auto* Copper=Find(TEXT("TT5_Copper"))->FindComponentByClass<UMaterialStateComponent>();
    if(!Copper) return false;
    auto Response=[](const FMaterialProfile& P)
    {
        EMaterialPhase Phase{};
        float K=0.f;
        P.GetStateFromEnthalpy(P.EnthalpyJPerKgAtTemperature(300.f)+10000.f,K,Phase);
        return K;
    };
    const float CuK=Response(Copper->Profile), BasaltK=Response(M->Profile);
    if(!TestTrue(TEXT("F identical specific heat input, distinct live profiles"),
        Copper->Profile.MaterialName==TEXT("Copper") && M->Profile.MaterialName==TEXT("Basalt") &&
        FMath::Abs(CuK-BasaltK)>.01f &&
        FMath::Abs(CuK-300.f-10000.f/Copper->Profile.GetSpecificHeatForPhase(EMaterialPhase::Solid))<.001f &&
        FMath::Abs(BasaltK-300.f-10000.f/M->Profile.GetSpecificHeatForPhase(EMaterialPhase::Solid))<.001f)) return false;
    AddInfo(FString::Printf(TEXT("MATERIAL CuK=%.5f basaltK=%.5f cost_us=%.2f"),CuK,BasaltK,
        (FPlatformTime::Seconds()-MaterialStart)*1.e6));
    // Independent processes must resume player and body state without replaying casts or death.
    APawn* WorldPawn=W->GetFirstPlayerController()->GetPawn();
    auto* Vitals=WorldPawn?WorldPawn->FindComponentByClass<UHealthComponent>():nullptr;
    auto* Effects=WorldPawn?WorldPawn->FindComponentByClass<UStatusEffectComponent>():nullptr;
    auto* StellarBody=Basalt->FindComponentByClass<URunePhysicsComponent>();
    auto* Ecology=W->GetSubsystem<UEcologicalEffectSubsystem>();
    if(!TestTrue(TEXT("player and creature bridges"),Vitals && Effects && StellarBody && Ecology)) return false;
    const auto Curse=CreatureGameplayTags::WhisperingBones();
    if(Stage==1)
    {
        Vitals->ApplyDamage(3.f);
        Effects->ApplyStatus(Curse,600.f);
        StellarBody->NotifyGeboCast();
        auto* HeatTarget=Rock->FindComponentByClass<URunePhysicsComponent>();
        if(!HeatTarget) return false;
        FRune Fire;
        Fire.Id=ERuneId::Fehu;
        FRuneCastContext Context;
        Context.CasterActor=WorldPawn;
        Context.HitPosition=Rock->GetActorLocation();
        const float OldK=HeatTarget->GetTemperature();
        const double StartG=FPlatformTime::Seconds();
        const auto CastResult=HeatTarget->ApplyCast({Fire},Context);
        if(!TestTrue(TEXT("C/G Fehu wakes and heats the same physical body"),
            !CastResult.bRejected && HeatTarget->IsSimLodImportant() && HeatTarget->GetTemperature()>OldK &&
            HeatTarget->GetMagicInjectionJBySource().FindRef(TEXT("Cast"))>0.f)) return false;
        AddInfo(FString::Printf(TEXT("RUNE K=%.5f after=%.5f cost_us=%.3f"),OldK,HeatTarget->GetTemperature(),
            (FPlatformTime::Seconds()-StartG)*1.e6));
        auto* Definition=NewObject<UCreatureDefinition>();
        Definition->bEcologicalKeystone=true;
        Definition->EcologicalEffectOnDeath=TEXT("SaltPanSoil");
        Ecology->ApplyDeathEcologicalEffect(WorldPawn,Definition);
        FRuneChain RequestRunes;
        RequestRunes.Runes.AddDefaulted();
        FCastRequest Request(WorldPawn,ETargetMode::ACTOR,RequestRunes,0.f,FVector::ZeroVector,Basalt);
        const auto Resolve=[&]()
        {
            return URuneEffectSolver::ResolvePackage(Request.GetRuneChain().Runes,FEnvironmentState(),
                FVector::ForwardVector,0.f,&Request).bValid;
        };
        if(!TestTrue(TEXT("one dispatch per request"),Resolve() && !Resolve())) return false;
    }
    else
    {
        auto* Saved=Cast<UTerraSystemsSave>(F->Read(FTerraWorldFrame::Systems));
        if(!TestTrue(TEXT("world restores health, timed curse and stellar counter"),
            Saved && Saved->PlayerStateVersion==1 && Vitals->GetHealth()==Vitals->MaxHealth-3.f &&
            Effects->GetRemainingDuration(Curse)>0.f && Effects->GetRemainingDuration(Curse)<=600.f &&
            StellarBody->GetStellarState().GeboCastCount==1)) return false;
        if(!TestTrue(TEXT("ecology patch persisted"),Saved->SoilChanges.Num()==1)) return false;
        auto* Soil=NewObject<UMaterialStateComponent>(WorldPawn);
        Soil->Profile.MaterialName=Ecology->SoilMaterialName;
        F->Links->RestoreSoil(Soil);
        if(!TestTrue(TEXT("new soil receives saved ecological effect"),Soil->Profile.MaterialName==TEXT("SaltPanSoil"))) return false;
    }
    FTerraWorkshop DialogueShift;
    DialogueShift.Enabled=true;
    DialogueShift.HaulStage=2;
    if(!TestTrue(TEXT("regional worker uses authored dialogue only within reach"),
        !ABasicNPC::WorkshopDialogue(FVector::ZeroVector,FVector(100,0,0),DialogueShift).IsEmpty() &&
        ABasicNPC::WorkshopDialogue(FVector::ZeroVector,FVector(201,0,0),DialogueShift).IsEmpty())) return false;
    const FVector WellOrigin(0.,0.,50000.);
    if(Stage==1 && !TestNotNull(TEXT("create field"),AGravityWellActor::SpawnWell(W,WellOrigin,100.f,20.f,300.f))) return false;
    if(Expected)
    {
        int32 Wells=0;
        for(TActorIterator<AGravityWellActor> It(W);It;++It)
        {
            FTerraWellSave Well;
            if(It->CaptureWell(Well) && Well.CenterCm.Equals(WellOrigin,1.) && Well.BaseMu==20.f && Well.LifeS<300.f) ++Wells;
        }
        if(!TestEqual(TEXT("one restored field"),Wells,1)) return false;
    }
    if(Stage==1)
    {
        M->ApplyHeatEnergy(0.f);
        M->ApplyVolumetricHeatEnergy(M->GetMassKg()*M->Profile.EnthalpyJPerKgAtTemperature(315.f)-M->Profile.InternalEnergy_J);
    }
    if(Stage==2)
    {
        auto* Grid=W->GetSubsystem<UEMNetworkSubsystem>();
        if(!TestNotNull(TEXT("charge owner"),Grid)) return false;
        Grid->RestoreNodeCharge(Rock,.125f);
        auto* SourceState=Rock->FindComponentByClass<UMaterialStateComponent>();
        if(!SourceState) return false;
        const double StartB=FPlatformTime::Seconds();
        auto* SpinRoot=Cast<UPrimitiveComponent>(Rock->GetRootComponent());
        if(!SpinRoot) return false;
        if(!SpinRoot->IsSimulatingPhysics()) SpinRoot->SetSimulatePhysics(true);
        SpinRoot->SetPhysicsAngularVelocityInRadians(FVector(0,0,.2));
        SourceState->ExchangeHeatJ(1.e-6);
        FZoneBodyRecord SourceMotion;
        if(!ZoneBodyPersistence::SnapshotBody(Rock,TEXT("TT3_Granite"),SourceMotion)) return false;
        auto* GraniteRune=Rock->FindComponentByClass<URunePhysicsComponent>();
        if(!TestNotNull(TEXT("granite charge owner"),GraniteRune)) return false;
        if(!TestTrue(TEXT("runes and fracture see the live granite material"),
            &GraniteRune->GetMaterialProfile()==&SourceState->Profile &&
            GraniteRune->GetTemperature()==SourceState->Profile.Temperature_K)) return false;
        if(!TestTrue(TEXT("B/G restored heat receipt, nonzero spin"),
            GraniteRune->GetMagicInjectionJBySource().FindRef(TEXT("Cast"))>0.f &&
            SourceMotion.AngularVelocityRadS.Size()>.1)) return false;
        GraniteRune->MarkInteracted();
        GraniteRune->ApplyContactChargeDelta(-1.1e-8f-GraniteRune->GetStoredCharge());
        if(!TestTrue(TEXT("negative charge fixture"),GraniteRune->GetStoredCharge()==-1.1e-8f)) return false;
        MaterialLabSliceBody::FSliceCutLedger Ledger;
        TArray<AActor*> Parts;
        SliceRouter::FCutWork Work;
        Work.LimitJ=1.;
        if(!TestTrue(TEXT("granite cut"),SliceRouter::TrySlice(Rock,Rock->GetActorLocation(),FVector::UpVector,11.f,&Ledger,&Parts,&Work))) return false;
        if(!TestTrue(TEXT("fragment motion respects paid work"),!Work.bRejected &&
            Ledger.CutLimitJ==Work.LimitJ && Ledger.KineticAfterJ<=Ledger.KineticBeforeJ+Work.LimitJ+
            1.e-9*(Ledger.KineticBeforeJ+Work.LimitJ))) return false;
        if(!TestTrue(TEXT("withdrawn"),Z->IsBodyDestroyed(Id,TEXT("TT3_Granite")) && Parts.Num()>=2)) return false;
        if(!TestTrue(TEXT("bounded physical chips and retained dust"),
            Ledger.ChipCount<=2 && Parts.Num()==2+Ledger.ChipCount && Ledger.MDustKg>0. &&
            FMath::Abs(Ledger.MSrcKg-Ledger.MPiecesKg-Ledger.MChipsKg-Ledger.MDustKg)<1.e-6*Ledger.MSrcKg))
            return false;
        double RuneSum=0.;
        for(auto* Piece:Parts)
        {
            auto* ChildRune=Piece->FindComponentByClass<URunePhysicsComponent>();
            if(!TestNotNull(TEXT("child charge owner"),ChildRune)) return false;
            const auto* ChildMaterial=Piece->FindComponentByClass<UMaterialStateComponent>();
            if(!TestTrue(TEXT("each part owns one material and inherits interaction priority"),
                ChildMaterial && &ChildRune->GetMaterialProfile()==&ChildMaterial->Profile &&
                ChildRune->GetTemperature()==ChildMaterial->Profile.Temperature_K &&
                ChildRune->GetSimLodImportanceRemaining()==GraniteRune->GetSimLodImportanceRemaining())) return false;
            RuneSum+=ChildRune->GetStoredCharge();
        }
        for(const auto& Row:Z->GetBodyRecords(Id))
            if(Row.Role==EZoneBodyRole::Dust && Row.ParentId==TEXT("TT3_Granite")) RuneSum+=Row.State.StoredCharge;
        if(!TestTrue(TEXT("rune split including dust"),FMath::Abs(RuneSum+1.1e-8)<2.e-15)) return false;
        FVector MomentumError=SourceMotion.LinearVelocityCmS*(.01*SourceMotion.MassKg);
        FVector MomentError=SourceMotion.AngularMomentumKgM2S;
        double TailError=SourceMotion.State.JouleCarryJ;
        int32 Received=0;
        for(const auto& Row:Z->GetBodyRecords(Id))
        {
            if(Row.ParentId!=SourceMotion.BodyId) continue;
            MomentumError-=Row.LinearVelocityCmS*(.01*Row.MassKg);
            MomentError-=Row.AngularMomentumKgM2S;
            TailError-=Row.State.JouleCarryJ;
            ++Received;
        }
        if(!TestTrue(TEXT("cut rows conserve motion and unrounded heat including fines"),
            Received==Parts.Num()+1 && MomentumError.Size()<1.e-4 &&
            MomentError.Size()<1.e-3 && FMath::Abs(TailError)<1.e-10)) return false;
        AddInfo(FString::Printf(TEXT("FRACTURE cost_ms=%.4f spin=%.5f dP=%.6g dL=%.6g"),
            (FPlatformTime::Seconds()-StartB)*1000.,SourceMotion.AngularVelocityRadS.Size(),
            MomentumError.Size(),MomentError.Size()));
        double Q=0.;
        for(auto* Piece:Parts) Q+=Grid->GetNodeCharge(Piece);
        for(const auto& R:Z->GetBodyRecords(Id))
            if(R.Role==EZoneBodyRole::Dust && R.ParentId==TEXT("TT3_Granite")) Q+=R.State.NetworkChargeC;
        if(!TestTrue(TEXT("network split C"),FMath::Abs(Q-.125)<1.e-7)) return false;
        if(!TestTrue(TEXT("assemble workshop"),Director->DebugYardLink(0,true) && Director->DebugYardLink(1,true))) return false;
        auto& L=*F->Links;
        L.Workshop.Enabled=true;
        const double Trip=L.HaulRemainingS();
        if(!TestTrue(TEXT("cut has an inbound route"),Trip>0. && FMath::IsFinite(Trip))) return false;
        const double Part=FMath::Min(1.,Trip*.25);
        const auto BeforeTrip=L.Workshop;
        L.Workshop.Hunger=.8;
        if(!TestTrue(TEXT("meal suspends trip"),L.AdvanceWorkshop(.25,true,true) &&
            L.Workshop.CurrentAction==TEXT("eat") && L.Workshop.FoodKg==BeforeTrip.FoodKg-.5 &&
            L.Workshop.HaulStage==0 && !L.Workshop.Working)) return false;
        if(!TestTrue(TEXT("no repeated ration"),L.AdvanceWorkshop(.25,true,false) &&
            L.Workshop.FoodKg==BeforeTrip.FoodKg-.5)) return false;
        L.Workshop=BeforeTrip;
        if(!TestTrue(TEXT("remote trip moves before next production batch"),
            L.AdvanceWorkshop(Part,true,true) && L.Workshop.HaulStage==1 &&
            L.Workshop.DeferredWorkS==0. && L.Workshop.ScreenedKg==0.)) return false;
        const FVector RemoteStop=L.Workshop.WorkerCm;
        L.Workshop=BeforeTrip;
        if(!TestTrue(TEXT("hauling cannot also feed the screen"),L.AdvanceWorkshop(Part,true,false) &&
            L.Workshop.HaulStage==1 && L.Workshop.ScreenedKg==0. && L.Workshop.PackedKg==0.)) return false;
        const FVector Stop=L.Workshop.WorkerCm;
        TestTrue(TEXT("remote and local worker positions agree"),Stop.Equals(RemoteStop,.001));
        if(!TestTrue(TEXT("disassembly pauses agent"),L.AdvanceWorkshop(1.,false,false) &&
            L.Workshop.WorkerCm==Stop)) return false;
        for(int32 Leg=0;Leg<64 && L.HaulRemainingS()>0.;++Leg)
            if(!L.AdvanceWorkshop(FMath::Min(60.,L.HaulRemainingS()),true,false)) return false;
        if(!TestTrue(TEXT("arrival precedes processing"),L.Workshop.HaulStage==3 &&
            L.Workshop.ScreenedKg==0. && L.Workshop.PackedKg==0.)) return false;
        L.Workshop.Enabled=false;
        const auto PriorHand=L.Workshop;
        L.ManualWorkshop(.25,true);
        L.ManualWorkshop(.25,true);
        if(!TestTrue(TEXT("hand work spends no agent time"),L.AdvanceWorkshop(.5,true,false) &&
            L.Workshop.PackedKg==.125 && L.Workshop.ScreenedKg==.125 &&
            L.Workshop.ShiftS==PriorHand.ShiftS && L.Workshop.Cursor==PriorHand.Cursor)) return false;
        L.Workshop=PriorHand;
        L.Workshop.Enabled=true;
        L.ManualWorkshop(.5,true);
        if(!TestTrue(TEXT("remote queue"),L.AdvanceWorkshop(2.,true,true) && L.Workshop.DeferredWorkS==2.)) return false;
        if(!TestTrue(TEXT("near handoff"),L.AdvanceWorkshop(2.,true,false) && L.Workshop.PackedKg==1. &&
            L.Workshop.ScreenedKg==1. && L.Workshop.DeferredWorkS==0.)) return false;
        if(!TestTrue(TEXT("assembly interruption"),Director->DebugYardLink(1,false) &&
            L.AdvanceWorkshop(5.,false,false) && L.Workshop.PackedKg==1.)) return false;
        AddInfo(FString::Printf(TEXT("WORLD_TEST network=%.9gC packed=%.6f screened=%.6f"),Q,L.Workshop.PackedKg,L.Workshop.ScreenedKg));
    }
    if(Stage<3)
    {
        const double StartSave=FPlatformTime::Seconds();
        if(!TestTrue(TEXT("single save"),Director->SaveJournalForPlayer() && F->Revision()==Expected+1)) return false;
        AddInfo(FString::Printf(TEXT("FRAME_SAVE ms=%.4f"),(FPlatformTime::Seconds()-StartSave)*1000.));
        const double StartD=FPlatformTime::Seconds();
        const auto Lineage=Z->GetBodyLineage(Id);
        if(!TestTrue(TEXT("saved mineral families"),Lineage.Num()>=3)) return false;
        for(const auto& Header:Lineage)
        {
            const auto* Full=Z->FindBodyRecord(Id,Header.BodyId);
            if(!TestTrue(TEXT("hydrate committed mineral geometry"),Full && Full->ParentId==Header.ParentId &&
                Full->MaterialId==Header.MaterialId && Full->Role==Header.Role &&
                !Full->Parts.IsEmpty() && Full->Fields.Num()==Full->Parts.Num())) return false;
        }
        AddInfo(FString::Printf(TEXT("HYDRATE rows=%d cost_us=%.2f"),Lineage.Num(),(FPlatformTime::Seconds()-StartD)*1.e6));
        if(!F->Begin()) return false;
        TestFalse(TEXT("incomplete save rejected"),F->Commit());
        F->Cancel();
    }
    if(Stage==3)
    {
        TestTrue(TEXT("motion budget restored"),F->Links && F->Links->Cuts.Num()==1 &&
            !F->Links->Cuts[0].bImpact && F->Links->Cuts[0].CutLimitJ==1. &&
            F->Links->Cuts[0].CutWorkJ>=0. && F->Links->Cuts[0].CutWorkJ<=1.);
        TestTrue(TEXT("craft receipt restored"),F->Links && F->Links->Cuts.Num()==1 &&
            F->Links->Cuts[0].Stock==TEXT("TT3_Granite") && F->Links->Cuts[0].RetainedKg>0.);
        if(!TestTrue(TEXT("suspended lot restored"),F->Links && F->Links->Workshop.Enabled &&
            F->Links->Workshop.PackedKg==1. && F->Links->Workshop.ScreenedKg==1. && !F->Links->bAssembled)) return false;
        double SavedC=0.,SavedRune=0.;
        for(const auto& R:Z->GetBodyRecords(Id))
            if(R.ParentId==TEXT("TT3_Granite"))
            {
                SavedC+=R.State.NetworkChargeC;
                SavedRune+=R.State.StoredCharge;
            }
        TestTrue(TEXT("saved rune charge including dust"),FMath::Abs(SavedRune+1.1e-8)<2.e-15);
        {
            const auto* SavedFrame=Cast<UTerraSystemsSave>(F->Read(FTerraWorldFrame::Systems));
            if(!SavedFrame || SavedFrame->WmsStoneVersion!=1) return false;
            TArray<FZoneBodyRecord> Records;
            if(!TestTrue(TEXT("resolve world bodies"),Z->TryGetBodyRecords(Id,Records))) return false;
            for(int32 I=1;I<Records.Num();++I)
                if(!TestTrue(TEXT("stable body order"),Records[I-1].BodyId.LexicalLess(Records[I].BodyId))) return false;
            TMap<FName,FName> ExpectedCatalog;
            for(const auto& Resource:F->Links->Resources)
                ExpectedCatalog.Add(FName(*Resource.Id),FName(*Resource.Material));
            for(int32 I=0;I<Records.Num()/2;++I) Records.Swap(I,Records.Num()-1-I);
            if(!TestTrue(TEXT("cut receipts reconcile in either row order"),
                FTerraSystemLinks::ValidateCutFamilies(Records,SavedFrame->Cuts))) return false;
            auto* Side=Records.FindByPredicate([](const FZoneBodyRecord& R)
                { return R.ParentId==TEXT("TT3_Granite") && R.Role==EZoneBodyRole::Side; });
            if(!TestNotNull(TEXT("saved granite product"),Side)) return false;
            const double OriginalMass=Side->MassKg;
            Side->MassKg+=SavedFrame->Cuts[0].InputKg*.01;
            TestFalse(TEXT("duplicate product mass cannot enter the world"),
                FTerraSystemLinks::ValidateCutFamilies(Records,SavedFrame->Cuts));
            Side->MassKg=OriginalMass;
            FString CatalogDigest,CatalogError;
            if(!TestTrue(TEXT("reversed zone load preserves WGS families"),
                UWmsCopperRuntimeSubsystem::ProjectCatalogFrame(Records,ExpectedCatalog,
                    SavedFrame->Generation,SavedFrame->Transaction,CatalogDigest,CatalogError) &&
                CatalogDigest==SavedFrame->WmsResourceDigest)) return false;
            FString Digest,Reason;
            if(!TestTrue(TEXT("stone projection after load"),UWmsCopperRuntimeSubsystem::ProjectStoneFrame(
                Records,SavedFrame->Generation,SavedFrame->Transaction,Digest,Reason) &&
                Digest==SavedFrame->WmsStoneDigest)) return false;
            const int32 At=Records.IndexOfByPredicate([](const FZoneBodyRecord& B){return B.BodyId==TEXT("TT4_Basalt");});
            if(At==INDEX_NONE) return false;
            Records[At].MaterialId=TEXT("Granite");
            TestFalse(TEXT("wrong mineral refused"),UWmsCopperRuntimeSubsystem::ProjectStoneFrame(
                Records,SavedFrame->Generation,SavedFrame->Transaction,Digest,Reason));
            TestEqual(TEXT("no partial digest"),Digest,SavedFrame->WmsStoneDigest);
        }
        TestTrue(TEXT("saved network charge"),FMath::Abs(SavedC-.125)<1.e-7);
        TestTrue(TEXT("finish once"),F->Links->AdvanceWorkshop(60.,true,false) &&
            F->Links->AdvanceWorkshop(60.,true,false) && F->Links->Workshop.Cursor==1);
        const auto* Cell=F->Links->FindLot(TEXT("TT3_Granite"));
        if(!TestNotNull(TEXT("single location for completed lot"),Cell)) return false;
        TActorIterator<AStTerrainWorld> Terrain(W);
        if(!Terrain) return false;
        const FVector Site((Cell->X+.5)*3200.,(Cell->Y+.5)*3200.,0.);
        {
            FTerraSystemLinks Manual;
            Manual.Cuts=F->Links->Cuts;
            auto& Raw=Manual.Cuts[0];
            Raw.PickupCm=Site;
            Raw.HasPickup=true;
            const FVector Bench=Site+FVector(400.,0.,0.);
            Manual.TrackRegions(*Terrain,Site,Bench,0.);
            Manual.TransferLot(Site);
            if(!TestTrue(TEXT("raw pickup"),Manual.CargoKg()==Raw.DustKg && Manual.Workshop.HaulStage==4)) return false;
            Manual.Workshop.Enabled=true;
            if(!TestTrue(TEXT("agent cannot collect held raw material"),Manual.AdvanceWorkshop(5.,true,false) &&
                Manual.Workshop.ShiftS==0. && Manual.Workshop.PackedKg==0.)) return false;
            auto* SaveRaw=NewObject<UTerraSystemsSave>();
            SaveRaw->Workshop=Manual.Workshop;
            SaveRaw->Cuts=Manual.Cuts;
            SaveRaw->ClockSeconds=F->Links->TimeSeconds();
            Manual.SaveRegions(*SaveRaw);
            TArray<uint8> RawBytes;
            if(!UGameplayStatics::SaveGameToMemory(SaveRaw,RawBytes)) return false;
            auto* Recovered=Cast<UTerraSystemsSave>(UGameplayStatics::LoadGameFromMemory(RawBytes));
            FTerraSystemLinks Resumed;
            if(!Recovered || !Resumed.RestoreRegions(*Recovered,*Terrain)) return false;
            Resumed.Cuts=Recovered->Cuts;
            Resumed.Workshop=Recovered->Workshop;
            Resumed.TrackRegions(*Terrain,Site,Bench,0.);
            Resumed.TransferLot(Site);
            TestTrue(TEXT("cannot deliver from afar"),Resumed.CargoKg()==Raw.DustKg);
            Resumed.TrackRegions(*Terrain,Bench,Bench,0.);
            Resumed.TransferLot(Bench);
            TestTrue(TEXT("deliver raw once"),Resumed.CargoKg()==0. && Resumed.Workshop.HaulStage==3);
        }
        auto* Snapshot=NewObject<UTerraSystemsSave>();
        Snapshot->Cuts=F->Links->Cuts;
        Snapshot->ClockSeconds=F->Links->TimeSeconds();
        Snapshot->Workshop=F->Links->Workshop;
        F->Links->SaveRegions(*Snapshot);
        TArray<uint8> Bytes;
        if(!UGameplayStatics::SaveGameToMemory(Snapshot,Bytes)) return false;
        auto* Loaded=Cast<UTerraSystemsSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
        FTerraSystemLinks Copy;
        if(!Loaded || !Copy.RestoreRegions(*Loaded,*Terrain)) return false;
        Copy.Cuts=Loaded->Cuts;
        Copy.Workshop=Loaded->Workshop;
        Copy.TrackRegions(*Terrain,Site,Site,0.);
        const auto Before=Copy.StockText();
        Copy.TrackRegions(*Terrain,FVector(100000.,0.,0.),Site,0.);
        TestFalse(TEXT("lot stays in original region"),Copy.StockText().Contains(TEXT("Granite")));
        Copy.TrackRegions(*Terrain,Site,Site,0.);
        if(!TestTrue(TEXT("revisit preserves one lot"),Before.Contains(TEXT("Granite")) &&
            Copy.StockText().Contains(TEXT("Granite")) && Copy.Workshop.Cursor==1)) return false;
        {
            FTerraSystemLinks Local;
            Local.TrackRegions(*Terrain,Site,Site,0.);
            auto* MixSave=NewObject<UTerraSystemsSave>();
            Local.SaveRegions(*MixSave);
            for(int32 N=0;N<2;++N)
            {
                auto& Ingredient=MixSave->Cuts.AddDefaulted_GetRef();
                Ingredient.Stock=N?TEXT("raw_b"):TEXT("raw_a");
                Ingredient.Material=N?TEXT("Copper"):TEXT("Granite");
                Ingredient.DustKg=N+1.;
                Ingredient.DustJ=1.e5*Ingredient.DustKg;
                MixSave->PackedAt.Add(Ingredient.Stock,*Cell);
                MixSave->WarehousePositions.Add(Ingredient.Stock,Site);
            }
            MixSave->Workshop.Cursor=2;
            if(!TestTrue(TEXT("two packed inputs"),Local.RestoreRegions(*MixSave,*Terrain))) return false;
            Local.Cuts=MixSave->Cuts;
            Local.Workshop=MixSave->Workshop;
            Local.TrackRegions(*Terrain,Site,Site,0.);
            Local.bAssembled=true;
            Local.BrowseWarehouse();
            Local.BlendSelected(Site);
            Local.BrowseWarehouse();
            Local.BlendSelected(Site);
            if(!TestFalse(TEXT("one mixed lot"),Local.BlendText(0).IsEmpty())) return false;
            Local.TransferLot(Site);
            TestEqual(TEXT("combined payload"),Local.CargoKg(),3.);
            Local.SaveRegions(*MixSave);
            FTerraSystemLinks Reload;
            Reload.Cuts=MixSave->Cuts;
            Reload.Workshop=MixSave->Workshop;
            if(!TestTrue(TEXT("restore bag"),Reload.RestoreRegions(*MixSave,*Terrain))) return false;
            auto* Half=MixSave->Transfers.Find(TEXT("raw_a"));
            if(!TestNotNull(TEXT("first component in bag"),Half)) return false;
            Half->InTransit=false;
            TestFalse(TEXT("reject split mixture"),Reload.RestoreRegions(*MixSave,*Terrain));
            TestEqual(TEXT("failed load preserves payload"),Reload.CargoKg(),3.);
            Reload.TrackRegions(*Terrain,Site,Site,0.);
            const int64 SavedCargo=Reload.LastCargoEvent;
            Reload.TransferLotOnce(Site,SavedCargo);
            Reload.TransferLotOnce(Site,SavedCargo+2);
            if(!TestTrue(TEXT("restored cargo rejects duplicate and future delivery"),
                SavedCargo==1 && Reload.LastCargoEvent==SavedCargo && Reload.CargoKg()==3.)) return false;
            Reload.TransferLot(Site);
            if(!TestTrue(TEXT("exactly one delivery after reload"),Reload.LastCargoEvent==SavedCargo+1 &&
                    Reload.CargoKg()==0.)) return false;
            TestEqual(TEXT("unloaded together"),Reload.CargoKg(),0.);
            Reload.bAssembled=true;
            Reload.BrowseWarehouse();
            Reload.SortSelected(Site);
            if(!TestTrue(TEXT("separate by density"),Reload.BlendText(0).IsEmpty())) return false;
            Reload.TransferLot(Site);
            TestEqual(TEXT("only lighter fraction in hand"),Reload.CargoKg(),1.);
            Reload.SaveRegions(*MixSave);
            if(!TestTrue(TEXT("restore after sorting"),Reload.RestoreRegions(*MixSave,*Terrain))) return false;
            TestEqual(TEXT("only granite remains in hand"),Reload.CargoKg(),1.);
            if(MixSave->Blends.Num()!=2) return false;
            const auto DuplicateSort=MixSave->Blends.Last();
            MixSave->Blends.Add(DuplicateSort);
            TestFalse(TEXT("reject repeated separation"),Reload.RestoreRegions(*MixSave,*Terrain));
            Reload.TrackRegions(*Terrain,Site,Site,0.);
            Reload.TransferLot(Site);
            Reload.BrowseWarehouse();
            Reload.BrowseWarehouse();
            Reload.CastSelected(Site);
            if(!TestEqual(TEXT("reserve copper"),Reload.Workshop.CastIndex,1)) return false;
            Reload.WorkMold(.1,Site,nullptr);
            double MoldJ=0.;
            float MoldK=0.f;
            const TCHAR* MoldStage=nullptr;
            if(!TestTrue(TEXT("furnace transfers 10 kJ in 100 ms"),
                Reload.MoldState(MoldJ,MoldK,MoldStage) && FMath::IsNearlyEqual(MoldJ,10000.,.001))) return false;
            const float BeforeRestoreK=MoldK;
            Reload.SaveRegions(*MixSave);
            MixSave->Workshop=Reload.Workshop;
            if(!TestTrue(TEXT("restore unfinished casting"),Reload.RestoreRegions(*MixSave,*Terrain))) return false;
            Reload.TrackRegions(*Terrain,Site,Site,0.);
            Reload.Workshop=MixSave->Workshop;
            if(!TestTrue(TEXT("restore heat without reheating"),
                Reload.MoldState(MoldJ,MoldK,MoldStage) && MoldK==BeforeRestoreK &&
                FMath::IsNearlyEqual(MoldJ,10000.,.001))) return false;
            for(int32 Step=0;Step<256 && Reload.Workshop.CastIndex!=INDEX_NONE;++Step)
                Reload.WorkMold(1.,Site,nullptr);
            TestFalse(TEXT("finished mold holds no transient heat"),Reload.MoldState(MoldJ,MoldK,MoldStage));
            MixSave->Workshop=Reload.Workshop;
            Reload.SaveRegions(*MixSave);
            if(!TestTrue(TEXT("cast separated metal"),MixSave->Blends.Num()==3 &&
                MixSave->Blends.Last().CastBar && MixSave->Blends.Last().CycleJ>0.)) return false;
            Reload.TransferLot(Site);
            TestEqual(TEXT("bar retains copper mass"),Reload.CargoKg(),2.);
            Reload.SaveRegions(*MixSave);
            if(!TestTrue(TEXT("restore bar in transit"),Reload.RestoreRegions(*MixSave,*Terrain))) return false;
            MixSave->Blends.Last().CycleJ+=1.;
            TestFalse(TEXT("reject edited furnace balance"),Reload.RestoreRegions(*MixSave,*Terrain));
            SmsNative::FRectangularLoad SectionLoad;
            SectionLoad.WidthM=SectionLoad.HeightM=1.;
            SectionLoad.TwistNm=1.;
            SmsNative::FSectionStress SectionStress;
            if(!TestTrue(TEXT("square torsional section modulus near 0.208 m3"),
                SmsNative::SmsSectionEnvelope(SectionLoad,SectionStress) &&
                FMath::Abs(SectionStress.PeakPa-4.804)<.005)) return false;
            SectionLoad.TwistNm=0.;
            SectionLoad.AxialN=3.;
            SectionLoad.TransverseN=4./3.;
            if(!TestTrue(TEXT("axial tension and transverse shear principal stress"),
                SmsNative::SmsSectionEnvelope(SectionLoad,SectionStress) &&
                FMath::Abs(SectionStress.PeakPa-4.)<1.e-10)) return false;
            SmsNative::FSmsYardResponse Beam;
            if(!TestTrue(TEXT("Q4 deck response"),Beam.Resolve(2.,.1,.4,1.e10,.5))) return false;
            const double Flex=Beam.DisplacementPerN;
            if(!TestTrue(TEXT("Q4 stiffer deck"),Beam.Resolve(2.,.1,.4,2.e10,.5))) return false;
            TestTrue(TEXT("linear flexibility"),FMath::Abs(2.*Beam.DisplacementPerN/Flex-1.)<1.e-6);
            auto* Clock=W->GetSubsystem<UGameTimeSubsystem>();
            if(!Clock || !Clock->CaptureCalendar(*MixSave)) return false;
            TestTrue(TEXT("captured calendar"),UGameTimeSubsystem::ValidCalendar(*MixSave));
            MixSave->CalendarDayLength=0.;
            TestFalse(TEXT("reject zero day"),UGameTimeSubsystem::ValidCalendar(*MixSave));
            TerraSteam::FLocalCloud Cloud;
            FString ForecastText;
            Cloud.Add(FVector(600.,0.,0.),.01801528,400.);
            TestTrue(TEXT("out of range steam ignored"),Cloud.Forecast(ForecastText) && ForecastText.IsEmpty());
            Cloud.Add(FVector(200.,0.,0.),.01801528,400.);
            TestTrue(TEXT("local closed mole balance"),Cloud.Forecast(ForecastText) && !ForecastText.IsEmpty());
            FTerraBasinVapor Plume;
            const FVector Origin(300.,-300.,50.); // test basin center, cm
            const FVector Adjacent=Origin+FVector(200.,0.,0.);
            if(!TestTrue(TEXT("basin steam starts"),TerraSteam::Advance(Plume,Origin,.01801528,400.,.5))) return false;
            const double FirstPa=TerraSteam::PressurePa(Plume,Origin);
            TestTrue(TEXT("spatial spread"),FirstPa>0. && TerraSteam::PressurePa(Plume,Adjacent)>0. &&
                TerraSteam::PressurePa(Plume,Origin+FVector(501.,0.,0.))==0.);
            auto Trail=Plume;
            const FVector FarSource=Origin+FVector(600.,0.,0.);
            if(!TestTrue(TEXT("old steam stays behind, new steam crosses a grid boundary"),
                TerraSteam::Advance(Trail,FarSource,.01801528,400.,0.) &&
                FMath::IsNearlyEqual(TerraSteam::PressurePa(Trail,Origin),FirstPa,1.e-9) &&
                TerraSteam::PressurePa(Trail,FarSource)==0. &&
                TerraSteam::Advance(Trail,FarSource,.03603056,400.,.5) &&
                Trail.VaporTiles.Num()==1 && TerraSteam::PressurePa(Trail,FarSource)>0.)) return false;
            auto* GasFrame=NewObject<UTerraSystemsSave>();
            GasFrame->VaporFields.Add(TEXT("SteamTrail"),Trail);
            GasFrame->BasinVapor=Plume;
            const FName SecondSource(TEXT("GasSource2"));
            GasFrame->VaporFields.Add(SecondSource,Plume).PendingLocalS=.125;
            TArray<uint8> GasBytes;
            if(!UGameplayStatics::SaveGameToMemory(GasFrame,GasBytes)) return false;
            auto* GasRead=Cast<UTerraSystemsSave>(UGameplayStatics::LoadGameFromMemory(GasBytes));
            if(!TestTrue(TEXT("gas field reload"),GasRead && TerraSteam::Valid(GasRead->BasinVapor) &&
                GasRead->BasinVapor.Moles==Plume.Moles)) return false;
            const auto* SecondField=GasRead->VaporFields.Find(SecondSource);
            if(!TestTrue(TEXT("separate vapor distribution and pending clock survive reload"),
                TerraSteam::ValidFields(GasRead->VaporFields) && SecondField &&
                SecondField->PendingLocalS==.125 && SecondField->Moles==Plume.Moles)) return false;
            const auto* SavedTrail=GasRead->VaporFields.Find(TEXT("SteamTrail"));
            if(!TestTrue(TEXT("all steam cells and offsets survive reload"),SavedTrail &&
                SavedTrail->VaporTiles==Trail.VaporTiles && SavedTrail->Moles==Trail.Moles)) return false;
            auto Suspended=*SecondField;
            if(!TestTrue(TEXT("stopped clock leaves gas distribution intact"),
                TerraSteam::Advance(Suspended,Origin,.01801528,400.,0.) &&
                FMath::IsNearlyEqual(TerraSteam::PressurePa(Suspended,Origin),FirstPa,1.e-9))) return false;
            auto& NextPlume=GasRead->BasinVapor;
            if(!TerraSteam::Advance(NextPlume,Origin,.01801528,400.,.5)) return false;
            TestTrue(TEXT("diffusion continues from saved distribution"),TerraSteam::PressurePa(NextPlume,Origin)<FirstPa);
            auto CountMol=[](const FTerraBasinVapor& V)
            {
                double Mol=0.;
                for(double N:V.Moles) Mol+=N;
                return Mol;
            };
            auto BoundedTrail=*SavedTrail;
            for(int32 I=3;I<=8;++I)
            {
                if(!TestTrue(TEXT("long vapor trail remains bounded and conservative"),
                    TerraSteam::Advance(BoundedTrail,Origin+FVector(I*1000.,0.,0.),I*.01801528,400.,.5) &&
                    BoundedTrail.Moles.Num()<=4*TerraSteam::FLocalCloud::Count &&
                    FMath::Abs(CountMol(BoundedTrail)-I)<1.e-9)) return false;
            }
            TestTrue(TEXT("same phase inventory not injected twice"),FMath::Abs(CountMol(NextPlume)-1.)<1.e-9);
            TestTrue(TEXT("condensation follows phase inventory"),TerraSteam::Advance(NextPlume,Origin,.00900764,380.,.5) &&
                FMath::Abs(CountMol(NextPlume)-.5)<1.e-9);
            TestTrue(TEXT("complete condensation clears grid"),TerraSteam::Advance(NextPlume,Origin,0.,290.,.5) &&
                NextPlume.Moles.IsEmpty());
        }
        // A delivered lot changes custody, never the source receipt or total matter.
        const FName Stock=F->Links->Cuts[0].Stock;
        const double Dust=F->Links->Cuts[0].DustKg;
        F->Links->TrackRegions(*Terrain,Site,Site,0.);
        F->Links->TransferLot(Site);
        auto* PC=W->GetFirstPlayerController();
        auto* Player=PC?Cast<ACharacter>(PC->GetPawn()):nullptr;
        if(!TestNotNull(TEXT("carrier"),Player)) return false;
        auto* Move=Player->GetCharacterMovement();
        const float EmptyMass=Move->Mass,Accel=Move->MaxAcceleration,Jump=Move->JumpZVelocity;
        F->Links->SyncCarrier(Player);
        F->Links->SyncCarrier(Player);
        if(!TestTrue(TEXT("load counted once"),Move->Mass==float(double(EmptyMass)+Dust) &&
            Move->MaxAcceleration<Accel && Move->JumpZVelocity<Jump)) return false;
        if(!TestTrue(TEXT("withdraw once"),F->Links->CargoKg()==Dust &&
            !F->Links->WarehouseOf(Stock) && F->Links->FindLot(Stock))) return false;
        F->Links->SaveRegions(*Snapshot);
        Bytes.Reset();
        if(!UGameplayStatics::SaveGameToMemory(Snapshot,Bytes)) return false;
        auto* Transit=Cast<UTerraSystemsSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
        if(!Transit || !F->Links->RestoreRegions(*Transit,*Terrain)) return false;
        if(!TestTrue(TEXT("cargo restored off warehouse"),F->Links->CargoKg()==Dust &&
            !F->Links->WarehouseOf(Stock))) return false;
        FVector DustAt;
        TestTrue(TEXT("saved dust follows carrier"), F->Links->LocateDust(0,Player,DustAt) &&
            DustAt.Equals(Player->GetActorLocation()));
        const FIntPoint Origin=*F->Links->FindLot(Stock);
        const FIntPoint Target=Origin==FIntPoint::ZeroValue?FIntPoint(-1,0):FIntPoint::ZeroValue;
        const FVector Destination((Target.X+.5)*3200.,(Target.Y+.5)*3200.,0.);
        F->Links->TrackRegions(*Terrain,Destination,Site,0.);
        const int64 BeforeDrop=F->Links->LastCargoEvent;
        F->Links->TransferLot(Destination);
        F->Links->TransferLotOnce(Destination,BeforeDrop+1);
        if(!TestTrue(TEXT("replay does not pick up a just delivered lot"),
            F->Links->LastCargoEvent==BeforeDrop+1 && F->Links->CargoKg()==0.)) return false;
        AddInfo(FString::Printf(TEXT("WORLD_TEST cargo seq=%lld dry_kg=%.9g loaded_kg=%.9g lot_kg=%.9g"),
            F->Links->LastCargoEvent,EmptyMass,Move->Mass,Dust));
        F->Links->SyncCarrier(Player);
        TestTrue(TEXT("delivery releases load"),Move->Mass==EmptyMass &&
            Move->MaxAcceleration==Accel && Move->JumpZVelocity==Jump);
        TestTrue(TEXT("dust stays at delivery point"), F->Links->LocateDust(0,Player,DustAt) &&
            DustAt.Equals(Destination));
        const auto* Arrived=F->Links->WarehouseOf(Stock);
        if(!TestTrue(TEXT("one delivery at destination"),Arrived && *Arrived==Target &&
            F->Links->CargoKg()==0. && *F->Links->FindLot(Stock)==Origin &&
            F->Links->Cuts[0].DustKg==Dust)) return false;
        Transit->Transfers.FindChecked(Stock).ChangedS=Transit->ClockSeconds+60.;
        TestFalse(TEXT("reject future custody"),F->Links->RestoreRegions(*Transit,*Terrain));
        ++Loaded->TerrainSeed;
        TestFalse(TEXT("reject wrong seed"),Copy.RestoreRegions(*Loaded,*Terrain));
        AddInfo(FString(TEXT("WORLD_TEST region "))+Copy.StockText());
        TestTrue(TEXT("no regeneration"),Z->IsBodyDestroyed(Id,TEXT("TT3_Granite")) &&
            Find(TEXT("TT3_Granite.c1.s0")) && Find(TEXT("TT3_Granite.c1.s1")));
    }
    int32 LiveActors=0;
    for(TActorIterator<AActor> It(W);It;++It) ++LiveActors;
    AddInfo(FString::Printf(TEXT("FRAME_SAMPLE stage=%d actors=%d GT=%.4f RT=%.4f GPU=%.4f MiB=%.2f"),
        Stage,LiveActors,FPlatformTime::ToMilliseconds(GGameThreadTime),FPlatformTime::ToMilliseconds(GRenderThreadTime),
        FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()),double(FPlatformMemory::GetStats().UsedPhysical)/1048576.));
    if(Stage==1)
    {
        // Exercise the real world and Niagara components with a deterministic
        // overload trace. Restore telemetry state after the presentation probe.
        auto& Links=*F->Links;
        using FWindow=FTerraSystemLinks::FFxWindow;
        TGuardValue<FWindow> Window(Links.FxWindow,FWindow{});
        TGuardValue<int32> Level(Links.VisualPressure,0),Slow(Links.SlowFrames,0);
        TGuardValue<double> Last(Links.LastMetricS,-1.),Calm(Links.CalmSince,-1.),
            Credit(Links.DustCredit,4.),At(Links.DustClockS,-1.);
        const auto* Governor=W->GetSubsystem<USimLoadGovernorSubsystem>();
        if(!Governor) return false;
        const int32 PhysicalLevel=Governor->GetLevel();
        auto* Spray=NewObject<URuneWaterSplashPresenter>(Fluid);
        auto* DustSystem=LoadObject<UNiagaraSystem>(nullptr,
            TEXT("/Niagara/DefaultAssets/Templates/Systems/DirectionalBurstLightweight.DirectionalBurstLightweight"));
        if(!TestTrue(TEXT("real D3D12 dust and splash systems"),FApp::CanEverRender() &&
           DustSystem && Spray && Spray->LoadSplashSystem())) return false;
        ArsContracts::FArsSarShadowAdapter Fixture;
        FString Why;
        if(!Fixture.Initialize(ArsContracts::FSarCaps(),Links.Binding,Why)) return false;
        ArsContracts::FSarSample Signal;
        Signal.bGpuAvailable=Signal.bMemoryAvailable=Signal.bCpuAvailable=Signal.bValid=true;
        Signal.GpuMs=45.; Signal.MemoryMb=1024.; Signal.CpuMs=3.; Signal.Epoch=Links.Binding;
        for(int32 I=0;I<4;++I)
        {
            Signal.SampleId=FString::Printf(TEXT("vfx-%d"),I);
            Signal.TimestampS=10.+.5*I;
            const auto Result=Fixture.SubmitSample(Signal,Signal.TimestampS,Why);
            Links.ObserveVisualLoad(Signal,Result==ArsContracts::ESarSampleResult::Accepted);
        }
        if(!TestTrue(TEXT("accepted SAR metrics throttle presentation only"),
            Links.VisualPressure==2 && !Fixture.IsDefaultActivationEnabled())) return false;
        FVector Eye;
        FRotator Facing;
        W->GetFirstPlayerController()->GetPlayerViewPoint(Eye,Facing);
        const FVector Site=Eye+Facing.Vector()*350.;
        const uint64 BeforeFx=Liquid.HashState();
        const double Kg=LakeKg();
        for(int32 I=0;I<7;++I)
            Spray->SpawnSplash(W,Site+FVector(0,0,(I-3)*55.),4.f);
        SliceDust::Burst(W,Site,-Facing.Vector(),.01);
        const auto& WindowStats=Links.FxWindow;
        AddInfo(FString::Printf(TEXT("WORLD_TEST Niagara injectedGPU_ms=45 pressure=%d spray=%lld dust=%lld rejected=%lld instances=%d"),
            Links.VisualPressure,WindowStats.SplashStarts,WindowStats.DustStarts,
            WindowStats.Rejected,Spray->GetPhysicalSpawnCount()));
        if(!TestTrue(TEXT("five real splash starts, reserved cut and no simulation writes"),
            WindowStats.SplashStarts==5 && WindowStats.DustStarts==1 && WindowStats.Rejected==2 &&
            Spray->GetPhysicalSpawnCount()==5 && Kg==LakeKg() && BeforeFx==Liquid.HashState() &&
            Governor->GetLevel()==PhysicalLevel)) return false;
        Spray->AdvanceSplashes(.25f);
        if(!TestEqual(TEXT("splash pool returned"),Spray->GetActiveEmitterCount(),0)) return false;
        FWindow Bounds;
        if(!Bounds.Admit(1.,2,true)) return false;
        for(int32 I=0;I<5;++I) if(!Bounds.Admit(1.,2,false)) return false;
        if(!TestTrue(TEXT("shared 125ms window expires, handles time reset and stale measurements"),
           !Bounds.Admit(1.124,2,false) && Bounds.Admit(1.125,2,false) && Bounds.Admit(.1,2,true))) return false;
        TGuardValue<double> TestClock(Links.Seconds,15.);
        Links.ObserveVisualLoad(Signal,false);
        if(!TestEqual(TEXT("stale telemetry cannot hold VFX down"),Links.VisualPressure,0)) return false;
    }
    if(Stage==4)
    {
        // The recovered revision is isolated. Wake the real sample and wait
        // for its Chaos contact, rather than inventing a network edge.
        AActor* Slab=nullptr;
        AActor* Electrode=nullptr;
        for(TActorIterator<AActor> It(W);It;++It)
        {
            if(It->ActorHasTag(TEXT("PlayableCopper"))) Slab=*It;
            if(It->ActorHasTag(TEXT("TerraGroundElectrode"))) Electrode=*It;
        }
        auto* Root=Slab?Cast<UPrimitiveComponent>(Slab->GetRootComponent()):nullptr;
        if(!TestTrue(TEXT("station conductors available"),Root && Electrode)) return false;
        Root->WakeAllRigidBodies();
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
            [this,Cu=TWeakObjectPtr<AActor>(Slab),Fe=TWeakObjectPtr<AActor>(Electrode),
             Until=FPlatformTime::Seconds()+5.]()
        {
            if(!Cu.IsValid() || !Fe.IsValid()) { AddError(TEXT("lost station contact")); return true; }
            UWorld* Scene=Cu->GetWorld();
            auto* Frame=FTerraWorldFrame::Get(Scene);
            auto* Contacts=Scene->GetSubsystem<UThermalPropagationSubsystem>();
            auto* Net=Scene->GetSubsystem<UEMNetworkSubsystem>();
            auto* Top=Cu->FindComponentByClass<UMaterialStateComponent>();
            auto* Pad=Fe->FindComponentByClass<UMaterialStateComponent>();
            if(!Frame || !Frame->CanSimulate() || !Net || !Contacts || !Top || !Pad)
            { AddError(TEXT("lost station owners")); return true; }
            Contacts->RefreshElectricalContacts();
            double Area=0.;
            for(const auto& View:Contacts->GetContactEdges())
                if((View.A==Top && View.B==Pad) || (View.B==Top && View.A==Pad)) Area=View.AreaM2;
            if(!(Area>0.))
            {
                if(FPlatformTime::Seconds()<Until) return false;
                AddError(FString::Printf(TEXT("station pair not registered: bodies=%d gap_cm=%.5f"),
                    Contacts->GetRegisteredBodyCount(),FVector::Dist(Cu->GetActorLocation(),Fe->GetActorLocation())));
                return true;
            }
            auto& L=*Frame->Links;
            const FVector A=Cu->GetActorLocation(),B=Fe->GetActorLocation();
            const FVector Point=(A+B)*.5+FVector(100,0,0);
            const double Gap=FVector::Dist(A,B)*.01;
            const double R=Gap*(1./Top->Profile.GetEffectiveConductivity()+
                1./Pad->Profile.GetEffectiveConductivity())/(2.*Area);
            const float RH=Net->GetAmbientHumidity();
            const float SourceA=10.f;
            const double DryOhm=R/(.1+.9*RH);
            auto Pulse=[&](float Seconds)
            {
                if(!Net->RestoreInjection(Cu.Get(),SourceA,Seconds,0.f)) return false;
                Net->StepNetwork(.1f);
                return true;
            };
            const float Heat0=Net->GetBodyJouleEnergyJ(Cu.Get());
            const float Sink0=Net->GetBodyJouleEnergyJ(Fe.Get());
            if(!Pulse(.1f)) { AddError(TEXT("pulse rejected")); return true; }
            const double DryV=Net->GetNodePotential(Cu.Get()),DryJ=Net->GetLastTickJouleEnergyJ();
            const double ExpectedJ=DryOhm*SourceA*SourceA*.1;
            const FVector Full=Net->SampleMagneticTesla(Point,nullptr);
            const FVector ExpectedB=UEMNetworkSubsystem::SegmentTesla(A*.01,B*.01,Point*.01,SourceA,Area);
            AddInfo(FString::Printf(TEXT("WORLD_TEST dry RH=%.6g area=%.9g R=%.9g V=%.9g J=%.9g predicted_J=%.9g B_T=%.9g"),
                RH,Area,R,DryV,DryJ,ExpectedJ,Full.Size()));
            if(!TestTrue(TEXT("two half resistances, heat to both bodies, no self-field"),
                R>0. && FMath::IsFinite(R) && RH==.25f && DryJ>0. &&
                FMath::Abs(DryV/(SourceA*DryOhm)-1.)<2.e-5 && FMath::Abs(DryJ/ExpectedJ-1.)<2.e-5 &&
                FMath::Abs((Net->GetBodyJouleEnergyJ(Cu.Get())-Heat0)/ExpectedJ-.5)<2.e-5 &&
                FMath::Abs((Net->GetBodyJouleEnergyJ(Fe.Get())-Sink0)/ExpectedJ-.5)<2.e-5 &&
                Full.Size()>0. && (Full-ExpectedB).Size()<Full.Size()*2.e-5 &&
                Net->SampleMagneticTesla(Point,Cu.Get()).IsZero())) return true;

            // Add a controlled vapor distribution only within this measurement.
            // There is no new water owner and no write to a live save slot.
            const FName PlumeId(TEXT("ProbeStationVapor"));
            if(L.VaporFields.Contains(PlumeId)) { AddError(TEXT("unexpected probe owner")); return true; }
            FTerraBasinVapor Steam;
            if(!TerraSteam::Advance(Steam,A,1.,400.,0.)) { AddError(TEXT("vapor setup")); return true; }
            L.VaporFields.Add(PlumeId,MoveTemp(Steam));
            L.IndexVaporFields();
            ON_SCOPE_EXIT { L.VaporFields.Remove(PlumeId); L.IndexVaporFields(); };
            const float Wet=L.LocalHumidity(A,Top->AmbientTemperatureK,RH);
            if(!Pulse(.025f)) { AddError(TEXT("short pulse rejected")); return true; }
            const double WetV=Net->GetNodePotential(Cu.Get()),WetJ=Net->GetLastTickJouleEnergyJ();
            const FVector Short=Net->SampleMagneticTesla(Point,nullptr);
            AddInfo(FString::Printf(TEXT("WORLD_TEST humid RH=%.6g V=%.9g J=%.9g B_T=%.9g B_ratio=%.9g"),
                Wet,WetV,WetJ,Short.Size(),Short.Size()/Full.Size()));
            TestTrue(TEXT("local vapor lowers contact resistance, field and heat integrate pulse duration separately"),
                Wet==1.f && L.LocalHumidity(A+FVector(2000,0,0),Top->AmbientTemperatureK,RH)==RH &&
                WetV<DryV && FMath::Abs(WetV/(SourceA*R)-1.)<2.e-5 &&
                FMath::Abs(WetJ/(R*SourceA*SourceA*.025)-1.)<2.e-5 &&
                (Short-.25*Full).Size()<Full.Size()*2.e-5);
            Net->StepNetwork(.1f);
            TestTrue(TEXT("expired source cannot replay field or heat"),
                Net->SampleMagneticTesla(Point,nullptr).IsZero() && Net->GetLastTickJouleEnergyJ()==0.f);
            // Heat the real iron plate to just below its activation threshold.
            // Only the electrical pulse crosses it. Both endpoints sit in
            // the same temporary steam cell. Clear it before the world save.
            auto* Reactions=Scene->GetSubsystem<UMaterialContactReactions>();
            if(!TestTrue(TEXT("reactive iron plate"),Reactions && Pad->Profile.bCanOxidize &&
               Pad->Profile.GetEffectiveConductivity()>0.f)) return true;
            const auto SetTemperature=[](UMaterialStateComponent* M,float K)
            {
                M->ExchangeHeatJ(double(M->GetMassKg())*M->Profile.EnthalpyJPerKgAtTemperature(K)-
                    M->Profile.InternalEnergy_J-M->JouleCarryJ);
            };
            const float StartK=Pad->Profile.Temperature_K;
            const float StartCuK=Top->Profile.Temperature_K;
            SetTemperature(Pad,ChemTuning::MetalOxidationTemperatureK-1.f);
            const float PreK=Pad->Profile.Temperature_K;
            const double OldSigma=Pad->Profile.GetEffectiveConductivity();
            const float OldOx=Pad->Profile.OxidationLevel;
            const double HeatNeed=Pad->GetMassKg()*Pad->Profile.GetSpecificHeatForPhase(EMaterialPhase::Solid)*4.;
            const float Amps=float(FMath::Sqrt(2.*HeatNeed/(R*.1)));
            if(!Net->RestoreInjection(Cu.Get(),Amps,.1f,0.f)) { AddError(TEXT("chem pulse"));return true; }
            Net->StepNetwork(.1f);
            const double HighK=Pad->Profile.Temperature_K;
            if(!TestTrue(TEXT("Joule energy crosses oxidation threshold"),PreK<600. && HighK>600. &&
                Net->GetLastTickJouleEnergyJ()>0.)) return true;
            auto& Blank=L.VaporFields.FindChecked(PlumeId);
            if(!TerraSteam::Advance(Blank,A,6.,400.,0.)) { AddError(TEXT("steam displacement"));return true; }
            L.IndexVaporFields();
            Reactions->ProcessContacts();
            if(!TestTrue(TEXT("steam displaces air locally and prevents oxidation"),
                L.LocalAirFraction(B)==0.f && L.LocalAirFraction(B+FVector(2000,0,0))==1.f &&
                Pad->Profile.OxidationLevel==OldOx)) return true;
            L.VaporFields.Remove(PlumeId);
            L.IndexVaporFields();
            Reactions->ProcessContacts();
            const double NewSigma=Pad->Profile.GetEffectiveConductivity();
            AddInfo(FString::Printf(TEXT("WORLD_TEST chemistry preK=%.6f hotK=%.6f oxidation=%.9g before=%.9g after=%.9g"),
                PreK,HighK,Pad->Profile.OxidationLevel,OldSigma,NewSigma));
            if(!TestTrue(TEXT("air restores reaction and modifies conductivity"),
                Pad->Profile.OxidationLevel>OldOx && NewSigma>0. && NewSigma<OldSigma)) return true;
            SetTemperature(Pad,StartK);
            SetTemperature(Top,StartCuK);
            if(!Pulse(.1f) || !TestTrue(TEXT("cool corroded contact now drops more volts"),
                Net->GetNodePotential(Cu.Get())>DryV)) return true;
            auto* Water=URuneShallowWaterSubsystem::Get(Scene);
            auto* Clock=Water?Water->ReservoirClock.Get():nullptr;
            auto* Lake=Clock?Cast<AStTerrainLakeVolume>(Clock->GetOwner()):nullptr;
            if(!Lake) { AddError(TEXT("chem save lake"));return true; }
            auto& Core=Water->SphCore();
            const auto Center=Core.GetVolume().Bounds.GetCenter();
            const FVector LocalHit(Center.X,Center.Y,Core.GetVolume().SurfaceZCm);
            if(!TestTrue(TEXT("reserve local ice before persistence"),
                Lake->ApplyLocalThermalRune(ERuneId::Isa,LocalHit,FVector::DownVector,1.f) &&
                Lake->GetLocalIceMassKg()>0.)) return true;
            TActorIterator<APlayableLabDirector> Lab(Scene);
            if(!TestTrue(TEXT("commit chemistry and ice in recovered world"),
                Lab && Lab->SaveJournalForPlayer() && Frame->Revision()==2)) return true;
            AddInfo(FString::Printf(TEXT("WORLD_TEST chemistry_commit ice=%.9g sigma=%.9g"),
                Lake->GetLocalIceMassKg(),NewSigma));
            return true;
        }));
    }
    AddInfo(FString::Printf(TEXT("WORLD_TEST stage=%d revision=%lld K=%.6f mass=%.6f E=%.9g"),Stage,F->Revision(),M->Profile.Temperature_K,M->GetMassKg(),M->Profile.InternalEnergy_J));
    return true;
}
#endif
