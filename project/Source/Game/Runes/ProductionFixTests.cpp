// Owner playtest production fixes (3 bugs): tests green on fixtures but the REAL
// CastAtCursor path showed old behavior. These pin the production chain end-to-end
// (possessed pawn + aim + line trace + payment), mirroring ReworkProductionFire /
// PlaytestFixAim:
//   BUG 1 debris: a fracture cast breaks a visible mesh prop into parts of ITSELF
//     (GC source-mesh fragments primary, voxel source-mesh cells fallback) that
//     inherit the target's live temperature — not generic cubes at nominal T.
//   BUG 2 gravity: a Gebo cast near simulating stones spawns a well that actually
//     pulls the neighbour stone toward its centre (position delta toward centre).
//   BUG 3 temperature: a real Fehu cast ignites one flammable prop and the heat
//     spreads to a neighbour (bIsBurning + its OWN fire VFX), cast heat feeding
//     the enthalpy model that propagation/reactions read.
// Unity discipline (AGENTS §3): ProdFix* prefix on every file-local helper/class,
// no file-scope using-directives, qualified enums.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Levels/PlayRoomGameMode.h"
#include "Levels/TestRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneVoxelBlock.h"
#include "Runes/GravityWellActor.h"
#include "Materials/FractureGC.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Materials/MaterialContactReactions.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Physics/ChemTuning.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "GeometryCollection/GeometryCollection.h"
#include "PhysicsProxy/GeometryCollectionPhysicsProxy.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

namespace
{
    // Pump the world AND the Chaos solver (proven Rework4StepPhysics idiom):
    // World->Tick alone does not advance the solver in a transient world; actor
    // ticks, world timers (GC crumble, reactions/propagation) and physics all run.
    void ProdFixStepPhysics(UWorld* World, float Seconds)
    {
        constexpr float Dt = 1.f / 30.f;
        const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
        FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
        const FVector Gravity(0.f, 0.f, -981.f);
        for (int32 i = 0; i < Steps; ++i)
        {
            World->Tick(ELevelTick::LEVELTICK_All, Dt);
            if (Scene)
            {
                Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
                Scene->StartFrame();
                Scene->WaitPhysScenes();
                Scene->EndFrame();
            }
        }
        if (Scene) { Scene->WaitSolverTasks(); }
    }

    // Possess a pawn at PawnLoc aimed at Target (PlaytestFixAim idiom, movable
    // spawn point so the trace line to far props stays clear).
    bool ProdFixPossessAim(UWorld* World, AActor* Target, const FVector& PawnLoc, float ResonanceStart,
        URuneCasterComponent*& OutCaster, URuneLoadoutComponent*& OutLoadout, UResonanceComponent*& OutResonance)
    {
        OutCaster = nullptr; OutLoadout = nullptr; OutResonance = nullptr;
        if (!World || !Target) { return false; }
        ATestRoomPlayerCharacter* Pawn = World->SpawnActor<ATestRoomPlayerCharacter>(PawnLoc, FRotator::ZeroRotator);
        APlayerController* PC = World->SpawnActor<APlayerController>();
        if (!Pawn || !PC) { return false; }
        PC->Possess(Pawn);
        if (USpringArmComponent* Boom = Pawn->FindComponentByClass<USpringArmComponent>()) { Boom->TargetArmLength = 0.f; }
        FVector ViewLoc; FRotator ViewRot;
        PC->GetPlayerViewPoint(ViewLoc, ViewRot);
        const FRotator Aim = (Target->GetActorLocation() - ViewLoc).GetSafeNormal().Rotation();
        PC->SetControlRotation(Aim);
        Pawn->SetActorRotation(Aim);
        if (PC->PlayerCameraManager) { PC->PlayerCameraManager->UpdateCamera(0.f); }
        Pawn->DispatchBeginPlay();
        OutLoadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
        OutCaster = Pawn->FindComponentByClass<URuneCasterComponent>();
        OutResonance = Pawn->FindComponentByClass<UResonanceComponent>();
        if (!OutLoadout || !OutCaster || !OutResonance) { return false; }
        OutResonance->DebugSetStateForTesting(ResonanceStart, 0.f);
        return true;
    }

    AActor* ProdFixFindProp(APlayRoomGameMode* GM, const TCHAR* Tag, bool bRequireSimulating = false)
    {
        if (!GM) { return nullptr; }
        for (AActor* Prop : GM->GetProps())
        {
            if (!Prop || !Prop->Tags.Contains(FName(Tag))) { continue; }
            if (bRequireSimulating)
            {
                UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Prop->GetRootComponent());
                if (!Root || !Root->IsSimulatingPhysics()) { continue; }
            }
            return Prop;
        }
        return nullptr;
    }

    // Broken-piece count (RuneGcTest::CountDynamicLeaves idiom): leaf transforms
    // whose particle became dynamic after the crumble released them.
    int32 ProdFixCountDynamicLeaves(UGeometryCollectionComponent* Comp)
    {
        FGeometryCollectionPhysicsProxy* Proxy = Comp ? Comp->GetPhysicsProxy() : nullptr;
        const UGeometryCollection* Rest = Comp ? Comp->GetRestCollection() : nullptr;
        if (!Proxy || !Rest) { return 0; }
        const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = Rest->GetGeometryCollection();
        if (!Coll.IsValid()) { return 0; }
        const FGeometryCollection* C = Coll.Get();
        int32 Count = 0;
        for (int32 Index = 0; Index < C->Parent.Num(); ++Index)
        {
            if (C->Children[Index].Num() == 0 && C->TransformToGeometryIndex[Index] != INDEX_NONE)
            {
                FGeometryCollectionPhysicsProxy::FClusterHandle* Handle = Proxy->GetParticle_Internal(Index);
                if (Handle && Handle->IsDynamic()) { ++Count; }
            }
        }
        return Count;
    }

    FRune ProdFixRune(ERuneId Id)
    {
        FRune R; R.Id = Id; R.Magnitude = 1.f;
        return R;
    }
}

// BUG 1: real fracture cast on a visible stone prop -> fragments of the SOURCE
// mesh (GC primary / voxel fallback) carrying the target's material and LIVE
// temperature (pre-heated above nominal so inheritance cannot pass by accident).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProdFixDebrisSourcePartsTest,
    "Game.Levels.ProductionDebrisSourceParts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FProdFixDebrisSourcePartsTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("ProdFixDebris"));
    APlayRoomGameMode* GM = World.Get()->SpawnActor<APlayRoomGameMode>();
    if (!TestNotNull(TEXT("game mode"), GM)) { return false; }
    GM->BuildPlayRoom();
    if (!TestTrue(TEXT("room built"), GM->IsRoomBuilt())) { return false; }
    GM->StartPlay();

    AActor* Stone = ProdFixFindProp(GM, TEXT("Prop_Stone"));
    if (!TestNotNull(TEXT("stone mesh prop present"), Stone)) { return false; }
    UStaticMeshComponent* StoneMesh = Stone->FindComponentByClass<UStaticMeshComponent>();
    URunePhysicsComponent* StonePhys = Stone->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("stone static mesh"), StoneMesh) || !TestNotNull(TEXT("stone rune physics"), StonePhys))
    {
        return false;
    }
    UStaticMesh* SourceMesh = StoneMesh->GetStaticMesh();
    UMaterialInterface* SourceMaterial = StoneMesh->GetMaterial(0);
    if (!TestNotNull(TEXT("stone source mesh loaded"), SourceMesh)) { return false; }

    URuneCasterComponent* Caster; URuneLoadoutComponent* Loadout; UResonanceComponent* Resonance;
    if (!TestTrue(TEXT("aim setup"), ProdFixPossessAim(World.Get(), Stone,
        Stone->GetActorLocation() + FVector(500.f, 0.f, 150.f), 500.f, Caster, Loadout, Resonance)))
    {
        return false;
    }

    // Pre-heat through the SAME production cursor path so the fracture inherits a
    // temperature clearly above the nominal 293 K (solo Fehu never fractures).
    // Bound mirrors the verified DebrisInheritsTargetState (>300 K within 20 casts).
    for (int32 i = 0; i < 24 && StonePhys->GetTemperature() <= 300.f; ++i)
    {
        Loadout->DebugSetPendingChainForTesting({ ProdFixRune(ERuneId::Fehu) });
        Caster->CastAtCursor();
    }
    if (!TestTrue(TEXT("production Fehu casts pre-heat the stone above 300 K"),
        StonePhys->GetTemperature() > 300.f))
    {
        return false;
    }
    // Inheritance snapshot: ApplyThermalShock runs BEFORE the same cast's heat
    // application, so the fragments inherit exactly this pre-cast temperature.
    const float FractureT = StonePhys->GetTemperature();

    // The guaranteed fracture chain (Fehu+Isa+Fehu @1.0 => shock ~300 > stone 50).
    Loadout->DebugSetPendingChainForTesting({ ProdFixRune(ERuneId::Fehu), ProdFixRune(ERuneId::Isa), ProdFixRune(ERuneId::Fehu) });
    const bool bAccepted = Caster->CastAtCursor();
    TestTrue(TEXT("fracture cast accepted"), bAccepted);
    TestTrue(TEXT("fractured stone is hidden"), Stone->IsHidden());

    // Locate the fragments: GC component actor (primary) or voxel debris carrier.
    UGeometryCollectionComponent* GcComp = nullptr;
    AActor* GcActor = nullptr;
    for (TActorIterator<AActor> It(World.Get()); It; ++It)
    {
        if (UGeometryCollectionComponent* Comp = It->FindComponentByClass<UGeometryCollectionComponent>())
        {
            GcComp = Comp; GcActor = *It; break;
        }
    }
    ARuneVoxelBlock* VoxelDebris = nullptr;
    for (TActorIterator<ARuneVoxelBlock> It(World.Get()); It; ++It) { VoxelDebris = *It; break; }
    if (!TestTrue(TEXT("fracture produced source fragments (GC or voxel)"), GcComp != nullptr || VoxelDebris != nullptr))
    {
        return false;
    }

    if (GcComp)
    {
        UE_LOG(LogTemp, Display, TEXT("PRODFIX-DEBRIS GC path fragment=%s"), *GetNameSafe(GcActor));
        TestEqual(TEXT("GC fragments carry the target's material"), GcComp->GetMaterial(0), SourceMaterial);
        URunePhysicsComponent* FragPhys = GcActor ? GcActor->FindComponentByClass<URunePhysicsComponent>() : nullptr;
        if (TestNotNull(TEXT("GC fragment carries rune physics"), FragPhys))
        {
            TestTrue(TEXT("GC fragment inherits the target's LIVE temperature (not nominal 293)"),
                FMath::IsNearlyEqual(FragPhys->GetTemperature(), FractureT, 0.5f) && FragPhys->GetTemperature() > 299.f);
        }
        UMaterialStateComponent* FragMat = GcActor ? GcActor->FindComponentByClass<UMaterialStateComponent>() : nullptr;
        TestNotNull(TEXT("GC fragment carries the copied material state (T/Phase/enthalpy)"), FragMat);
        // The production crumble timer fires during the pump; the pieces release.
        ProdFixStepPhysics(World.Get(), 1.5f);
        TestTrue(TEXT("GC root broke into its pieces (IsRootBroken)"), GcComp->IsRootBroken());
        TestTrue(TEXT("source-mesh pieces released (dynamic leaves)"), ProdFixCountDynamicLeaves(GcComp) > 0);
    }
    else
    {
        UE_LOG(LogTemp, Display, TEXT("PRODFIX-DEBRIS voxel fallback (mesh refused the runtime GC cut)"));
        TestEqual(TEXT("voxel debris cells use the stone's OWN mesh (not generic cube)"),
            VoxelDebris->GetDebrisCellMesh(0), SourceMesh);
        URunePhysicsComponent* DebrisPhys = VoxelDebris->GetDebrisPhysics();
        if (TestNotNull(TEXT("voxel debris physics"), DebrisPhys))
        {
            TestTrue(TEXT("voxel debris inherits the target's LIVE temperature"),
                FMath::IsNearlyEqual(DebrisPhys->GetTemperature(), FractureT, 0.5f) && DebrisPhys->GetTemperature() > 299.f);
        }
    }
    return true;
}

// BUG 2: real Gebo cast at a simulating stone -> the spawned well pulls a
// NEIGHBOUR simulating stone toward its centre (the neighbour is not the cast
// target, so the motion isolates the well pull from the gravity status).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProdFixGravityPullsTest,
    "Game.Levels.ProductionGravityPulls",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FProdFixGravityPullsTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("ProdFixGravity"));
    APlayRoomGameMode* GM = World.Get()->SpawnActor<APlayRoomGameMode>();
    if (!TestNotNull(TEXT("game mode"), GM)) { return false; }
    GM->BuildPlayRoom();
    if (!TestTrue(TEXT("room built"), GM->IsRoomBuilt())) { return false; }
    GM->StartPlay();

    // First two simulating stones: (-2200,1200) and (-2800,1800), ~850 uu apart —
    // both inside the Gebo well reach (4000 uu) when the well lands on the first.
    AActor* Target = ProdFixFindProp(GM, TEXT("Prop_Stone"), true);
    AActor* Neighbor = nullptr;
    if (Target)
    {
        for (AActor* Prop : GM->GetProps())
        {
            if (!Prop || Prop == Target || !Prop->Tags.Contains(FName(TEXT("Prop_Stone")))) { continue; }
            UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Prop->GetRootComponent());
            if (Root && Root->IsSimulatingPhysics()
                && FVector::Dist(Prop->GetActorLocation(), Target->GetActorLocation()) < 3500.f)
            {
                Neighbor = Prop; break;
            }
        }
    }
    if (!TestNotNull(TEXT("simulating stone target"), Target) || !TestNotNull(TEXT("nearby simulating neighbour stone"), Neighbor))
    {
        return false;
    }

    URuneCasterComponent* Caster; URuneLoadoutComponent* Loadout; UResonanceComponent* Resonance;
    if (!TestTrue(TEXT("aim setup"), ProdFixPossessAim(World.Get(), Target,
        Target->GetActorLocation() + FVector(500.f, 0.f, 150.f), 50.f, Caster, Loadout, Resonance)))
    {
        return false;
    }
    Loadout->DebugSetPendingChainForTesting({ ProdFixRune(ERuneId::Gebo) });
    TestTrue(TEXT("Gebo cast accepted"), Caster->CastAtCursor());

    AGravityWellActor* Well = nullptr;
    for (TActorIterator<AGravityWellActor> It(World.Get()); It; ++It) { Well = *It; break; }
    if (!TestNotNull(TEXT("Gebo cast spawned a gravity well"), Well)) { return false; }
    const FVector Center = Well->GetActorLocation();
    const float Before = FVector::Dist(Neighbor->GetActorLocation(), Center);
    if (!TestTrue(TEXT("neighbour stone inside the well pull reach"), Before < 4000.f)) { return false; }

    ProdFixStepPhysics(World.Get(), 1.5f);
    const float After = FVector::Dist(Neighbor->GetActorLocation(), Center);
    UE_LOG(LogTemp, Display, TEXT("PRODFIX-GRAVITY center=%s before=%.1f after=%.1f"),
        *Center.ToString(), Before, After);
    TestTrue(TEXT("well pulls the neighbour stone toward its centre (distance shrinks)"),
        After < Before - 10.f);
    return true;
}

// BUG 3: real Fehu cast ignites the wood crate; the heat spreads to the neighbour
// log (bIsBurning) which manifests its OWN fire VFX. Cast heat feeds the enthalpy
// model (ApplyCast -> ApplyHeat) that propagation/reactions read.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProdFixFireSpreadsTest,
    "Game.Levels.ProductionFireSpreads",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FProdFixFireSpreadsTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("ProdFixFire"));
    APlayRoomGameMode* GM = World.Get()->SpawnActor<APlayRoomGameMode>();
    if (!TestNotNull(TEXT("game mode"), GM)) { return false; }
    GM->BuildPlayRoom();
    if (!TestTrue(TEXT("room built"), GM->IsRoomBuilt())) { return false; }
    GM->StartPlay();

    AActor* Crate = ProdFixFindProp(GM, TEXT("Prop_WoodCrate"));
    AActor* Log = ProdFixFindProp(GM, TEXT("Prop_Log"));
    if (!TestNotNull(TEXT("wood crate present"), Crate) || !TestNotNull(TEXT("log neighbour present"), Log))
    {
        return false;
    }
    UMaterialStateComponent* CrateMat = Crate->FindComponentByClass<UMaterialStateComponent>();
    UMaterialStateComponent* LogMat = Log->FindComponentByClass<UMaterialStateComponent>();
    UMaterialStatePresentationComponent* CratePres = Crate->FindComponentByClass<UMaterialStatePresentationComponent>();
    UMaterialStatePresentationComponent* LogPres = Log->FindComponentByClass<UMaterialStatePresentationComponent>();
    if (!TestNotNull(TEXT("crate material"), CrateMat) || !TestNotNull(TEXT("log material"), LogMat)
        || !TestNotNull(TEXT("crate presentation"), CratePres) || !TestNotNull(TEXT("log presentation"), LogPres))
    {
        return false;
    }
    TestTrue(TEXT("crate and log are flammable wood"), CrateMat->Profile.bIsFlammable && LogMat->Profile.bIsFlammable);
    TestTrue(TEXT("log within fire-spread reach of the crate"),
        FVector::Dist(Crate->GetActorLocation(), Log->GetActorLocation()) < 3000.f);

    URuneCasterComponent* Caster; URuneLoadoutComponent* Loadout; UResonanceComponent* Resonance;
    if (!TestTrue(TEXT("aim setup"), ProdFixPossessAim(World.Get(), Crate,
        FVector(150.f, 0.f, 80.f), 50.f, Caster, Loadout, Resonance)))
    {
        return false;
    }
    UMaterialContactReactions* Reactions = World.Get()->GetSubsystem<UMaterialContactReactions>();
    UThermalPropagationSubsystem* Thermal = World.Get()->GetSubsystem<UThermalPropagationSubsystem>();
    if (!TestNotNull(TEXT("contact reactions"), Reactions) || !TestNotNull(TEXT("thermal propagation"), Thermal))
    {
        return false;
    }

    const float CrateT0 = CrateMat->Profile.Temperature_K;
    bool bCrateIgnited = false;
    int32 Accepted = 0;
    for (int32 i = 0; i < 8 && !bCrateIgnited; ++i)
    {
        Loadout->DebugSetPendingChainForTesting({ ProdFixRune(ERuneId::Fehu) });
        if (Caster->CastAtCursor()) { ++Accepted; }
        Reactions->ProcessContacts();
        bCrateIgnited = CrateMat->bIsBurning;
    }
    TestTrue(TEXT("production cursor casts accepted"), Accepted > 0);
    TestTrue(TEXT("production Fehu casts ignite the crate"), bCrateIgnited);
    TestTrue(TEXT("cast heat fed the enthalpy model (crate T rose)"), CrateMat->Profile.Temperature_K > CrateT0);
    CratePres->RefreshState();
    TestTrue(TEXT("ignited crate shows its own fire VFX"), CratePres->IsBurningEffectActive());

    // Spread: pump the production chain (physics feeds contacts, PropagateHeat
    // conducts, ProcessContacts ignites + radius-spreads). The log is ~190 uu
    // from the crate — no contact edge, so the burning crate's spread heat must
    // carry it across ignition.
    bool bNeighborIgnited = false;
    for (int32 Tick = 0; Tick < 16 && !bNeighborIgnited; ++Tick)
    {
        ProdFixStepPhysics(World.Get(), 0.25f);
        Thermal->PropagateHeat();
        Reactions->ProcessContacts();
        bNeighborIgnited = LogMat->bIsBurning;
    }
    UE_LOG(LogTemp, Display, TEXT("PRODFIX-FIRE crateT=%.1f logT=%.1f logBurning=%d"),
        CrateMat->Profile.Temperature_K, LogMat->Profile.Temperature_K, LogMat->bIsBurning ? 1 : 0);
    TestTrue(TEXT("fire spreads from the cast-ignited crate to the neighbour log"), bNeighborIgnited);
    TestTrue(TEXT("neighbour reached the real ignition threshold"),
        LogMat->Profile.Temperature_K >= ChemTuning::WoodIgnitionTemperatureK);
    LogPres->RefreshState();
    TestTrue(TEXT("spread-ignited neighbour shows its OWN fire VFX"), LogPres->IsBurningEffectActive());
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS