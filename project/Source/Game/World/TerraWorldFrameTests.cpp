#include "Misc/AutomationTest.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraWholeWorldTest,"Game.Central.WholeWorld",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FTerraWholeWorldTest::RunTest(const FString&)
{
    int32 Stage=0;
    if(!FParse::Value(FCommandLine::Get(),TEXT("TerraFrameProbe="),Stage) || Stage<1 || Stage>4 ||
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
    const int64 Expected=Stage==4 ? 1 : Stage-1;
    if(!TestTrue(TEXT("one generation"),F->Valid() && F->Revision()==Expected)) return false;
    auto Find=[W](FName Key)->AActor*
    {
        for(TActorIterator<AActor> It(W);It;++It)
            if(!It->IsHidden() && ZoneBodyPersistence::FindBodyId(*It)==Key) return *It;
        return nullptr;
    };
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
        const double BeforeS=Drive.Elapsed;
        F->Links->AdvanceLabHeat(W,.01);
        if(!TestTrue(TEXT("C/E power interruption and restart without replay"),
            !F->Links->bDriveFault && Drive.Elapsed>BeforeS && Drive.Heat==10000. && TerraDrive::Valid(Drive))) return false;
    }
    AddInfo(FString::Printf(TEXT("DRIVE stage=%d cost_ms=%.4f heat=%.8g vapor=%.9g work=%.9g K=%.6f Pa=%.6f"),
        Stage,(FPlatformTime::Seconds()-ProbeStart)*1000.,Drive.Heat,Drive.Vapor,Drive.Work,Drive.Kelvin,TerraDrive::Pressure(Drive)));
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
            Reload.TransferLot(Site);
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
        F->Links->TransferLot(Destination);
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
    AddInfo(FString::Printf(TEXT("WORLD_TEST stage=%d revision=%lld K=%.6f mass=%.6f E=%.9g"),Stage,F->Revision(),M->Profile.Temperature_K,M->GetMassKg(),M->Profile.InternalEnergy_J));
    return true;
}
#endif
