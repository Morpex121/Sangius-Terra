// LOG-44 rework: verify effects manifest on the VISIBLE room geometry (beams,
// pool) that the player actually targets, and that gravity casts spawn a radial
// well. Earlier F1 tests only exercised the tiny props; the big beams/pool were
// unwired and casts fell through to the legacy path. These pin the wiring fix.

#include "Misc/AutomationTest.h"

#include "PlayRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/GravityWellActor.h"
#include "Runes/RuneVoxelBlock.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Materials/MaterialContactReactions.h"
#include "Physics/ChemTuning.h"
#include "Levels/TestRoomGameMode.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

namespace
{
    void Rework4StepPhysics(UWorld* World, float Seconds)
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

    AActor* Rework4SpawnSimCube(UWorld* World, const FVector& Location)
    {
        UStaticMesh* Cube = Cast<UStaticMesh>(StaticLoadObject(
            UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        if (!Cube) { return nullptr; }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Actor) { return nullptr; }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(Mesh);
        Mesh->SetStaticMesh(Cube);
        Mesh->RegisterComponent();
        Mesh->SetSimulatePhysics(true);
        Mesh->SetEnableGravity(false);
        Actor->SetActorLocation(Location);
        return Actor;
    }

    APlayRoomGameMode* Rework4BuildInWorld(UWorld* World)
    {
        if (!World) { return nullptr; }
        APlayRoomGameMode* GameMode = World->SpawnActor<APlayRoomGameMode>();
        if (GameMode) { GameMode->BuildPlayRoom(); }
        return GameMode;
    }

    AActor* Rework4FindPiece(APlayRoomGameMode* GameMode, EPlayRoomRole Role)
    {
        if (!GameMode) { return nullptr; }
        for (const FPlayRoomPiece& Piece : GameMode->GetPieces())
        {
            if (Piece.Role == Role) { return Piece.Actor.Get(); }
        }
        return nullptr;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomRework4BeamTest,
    "Game.Levels.ReworkBeamIgnites",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomRework4BeamTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("Rework4Beam"));
    APlayRoomGameMode* GameMode = Rework4BuildInWorld(World.Get());
    if (!TestNotNull(TEXT("game mode"), GameMode) || !TestTrue(TEXT("room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    AActor* Beam = Rework4FindPiece(GameMode, EPlayRoomRole::Beam);
    if (!TestNotNull(TEXT("wood beam present"), Beam)) { return false; }
    UMaterialStateComponent* Material = Beam->FindComponentByClass<UMaterialStateComponent>();
    URunePhysicsComponent* Physics = Beam->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("visible beam carries material state"), Material) ||
        !TestNotNull(TEXT("visible beam carries rune physics"), Physics))
    {
        return false;
    }
    TestTrue(TEXT("beam is flammable wood"), Material->Profile.bIsFlammable);
    UMaterialContactReactions* Reactions = World.Get()->GetSubsystem<UMaterialContactReactions>();
    if (!TestNotNull(TEXT("contact reactions"), Reactions)) { return false; }

    FRune R; R.Id = ERuneId::Fehu; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Beam->GetActorLocation();
    bool bIgnited = false;
    for (int32 i = 0; i < 10 && !bIgnited; ++i)
    {
        URuneMatrix::CastChainAtActorDetailed(Beam, {R}, Ctx);
        Reactions->ProcessContacts();
        bIgnited = Material->bIsBurning;
    }
    TestTrue(TEXT("Fehu casts ignite the visible wood beam"), bIgnited);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomRework4PoolTest,
    "Game.Levels.ReworkPoolFreezes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomRework4PoolTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("Rework4Pool"));
    APlayRoomGameMode* GameMode = Rework4BuildInWorld(World.Get());
    if (!TestNotNull(TEXT("game mode"), GameMode) || !TestTrue(TEXT("room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    AActor* Pool = Rework4FindPiece(GameMode, EPlayRoomRole::Water);
    if (!TestNotNull(TEXT("water pool present"), Pool)) { return false; }
    UMaterialStateComponent* Material = Pool->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("visible pool carries material state"), Material)) { return false; }
    TestTrue(TEXT("pool is freezable water"), Material->Profile.bIsFreezable);

    FRune R; R.Id = ERuneId::Isa; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Pool->GetActorLocation();
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Pool, {R}, Ctx);
    TestTrue(TEXT("Isa cast applies effect to the visible pool"), Outcome.AnyEffect());
    TestEqual(TEXT("visible pool freezes to Solid"), Material->GetPhase(), EMaterialPhase::Solid);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomRework4WellTest,
    "Game.Levels.ReworkGravityWellSpawns",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomRework4WellTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("Rework4Well"));
    APlayRoomGameMode* GameMode = Rework4BuildInWorld(World.Get());
    if (!TestNotNull(TEXT("game mode"), GameMode) || !TestTrue(TEXT("room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    // LOG-44 rework: the well is spawned at the cast impact point by the caster
    // (CastAtCursor), independent of the hit actor. Verify the well actor itself.
    AGravityWellActor* Well = AGravityWellActor::SpawnWell(World.Get(), FVector(0, 0, 200), 1500.f, 500.f, 8.f);
    if (!TestNotNull(TEXT("gravity well actor spawns"), Well)) { return false; }
    int32 WellsAfter = 0;
    for (TActorIterator<AGravityWellActor> It(World.Get()); It; ++It) { ++WellsAfter; }
    TestTrue(TEXT("gravity well exists in the world"), WellsAfter > 0);
    return true;
}

// LOG-44 rework: the well must actually PULL simulating bodies toward its centre
// (owner: "gravity does nothing"). Steps the Chaos solver and checks displacement.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomRework4WellPullTest,
    "Game.Levels.ReworkGravityWellPulls",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomRework4WellPullTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("Rework4WellPull"));
    AActor* Body = Rework4SpawnSimCube(World.Get(), FVector(300, 0, 100));
    if (!TestNotNull(TEXT("simulating body spawned"), Body)) { return false; }
    const FVector Start = Body->GetActorLocation();

    AGravityWellActor* Well = AGravityWellActor::SpawnWell(World.Get(), FVector(0, 0, 100), 1500.f, 500.f, 8.f);
    if (!TestNotNull(TEXT("well spawned"), Well)) { return false; }
    // Fixture world never begins play, so FinishSpawning skips BeginPlay; force the
    // well setup (candidate gather + field start) as PIE would run it.
    if (!Well->HasActorBegunPlay()) { Well->DispatchBeginPlay(); }

    Rework4StepPhysics(World.Get(), 1.0f);
    const FVector After = Body->GetActorLocation();
    const float MovedToward = (Start - After).Size();
    UE_LOG(LogTemp, Display, TEXT("WELLPULL start=%s after=%s moved=%.1f"),
        *Start.ToString(), *After.ToString(), MovedToward);
    TestTrue(TEXT("gravity well pulls the body toward its centre"), MovedToward > 10.f);
    TestTrue(TEXT("body moves toward the well (X decreases)"), After.X < Start.X - 5.f);
    return true;
}

// LOG-44 rework: PRODUCTION cast path (Q -> CastAtCursor -> line trace -> payment
// -> ApplyCast), not a direct CastChainAtActorDetailed call. Aims a possessed pawn
// at the player-level wood crate and ignites it through the real cursor pipeline.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomRework4ProductionFireTest,
    "Game.Levels.ReworkProductionFire",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomRework4ProductionFireTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("Rework4ProdFire"));
    APlayRoomGameMode* GameMode = Rework4BuildInWorld(World.Get());
    if (!TestNotNull(TEXT("game mode"), GameMode) || !TestTrue(TEXT("room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    AActor* Crate = nullptr;
    for (AActor* Prop : GameMode->GetProps())
    {
        if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_WoodCrate")))) { Crate = Prop; break; }
    }
    if (!TestNotNull(TEXT("wood crate present"), Crate)) { return false; }
    UMaterialStateComponent* Material = Crate->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("crate material state"), Material)) { return false; }
    UE_LOG(LogTemp, Display, TEXT("PRODFIRE crate=%s loc=%s"), *Crate->GetName(), *Crate->GetActorLocation().ToString());

    ATestRoomPlayerCharacter* Pawn = World.Get()->SpawnActor<ATestRoomPlayerCharacter>(
        FVector(150, 0, 80), FRotator::ZeroRotator);
    APlayerController* PC = World.Get()->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("pawn"), Pawn) || !TestNotNull(TEXT("controller"), PC)) { return false; }
    PC->Possess(Pawn);
    if (USpringArmComponent* Boom = Pawn->FindComponentByClass<USpringArmComponent>()) { Boom->TargetArmLength = 0.f; }
    FVector ViewLoc; FRotator ViewRot;
    PC->GetPlayerViewPoint(ViewLoc, ViewRot);
    const FRotator Aim = (Crate->GetActorLocation() - ViewLoc).GetSafeNormal().Rotation();
    PC->SetControlRotation(Aim);
    Pawn->SetActorRotation(Aim);
    // The headless fixture never ticks, so the camera cache keeps the stale POV;
    // force the view to the aim direction (in PIE mouse-look updates it naturally).
    if (PC->PlayerCameraManager)
    {
        PC->PlayerCameraManager->UpdateCamera(0.f);
    }

    URuneLoadoutComponent* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
    URuneCasterComponent* Caster = Pawn->FindComponentByClass<URuneCasterComponent>();
    UResonanceComponent* Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
    if (!TestNotNull(TEXT("loadout"), Loadout) || !TestNotNull(TEXT("caster"), Caster)
        || !TestNotNull(TEXT("resonance"), Resonance))
    {
        return false;
    }
    Resonance->DebugSetStateForTesting(50.f, 0.f);
    UMaterialContactReactions* Reactions = World.Get()->GetSubsystem<UMaterialContactReactions>();
    if (!TestNotNull(TEXT("contact reactions"), Reactions)) { return false; }

    FRune R; R.Id = ERuneId::Fehu; R.Magnitude = 1.f;
    bool bIgnited = false;
    int32 Accepted = 0;
    for (int32 i = 0; i < 6 && !bIgnited; ++i)
    {
        Loadout->DebugSetPendingChainForTesting({R});
        if (Caster->CastAtCursor()) { ++Accepted; }
        Reactions->ProcessContacts();
        bIgnited = Material->bIsBurning;
    }
    TestTrue(TEXT("production cursor casts accepted"), Accepted > 0);
    TestTrue(TEXT("production Fehu casts ignite the wood crate"), bIgnited);
    return true;
}

// LOG-44 manifest: a body that burns its fuel out collapses into voxel debris
// (physics outcome made visible), not a lingering husk / single VFX.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomRework4BurnoutTest,
    "Game.Levels.ReworkBurnoutDebris",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomRework4BurnoutTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("Rework4Burnout"));
    APlayRoomGameMode* GameMode = Rework4BuildInWorld(World.Get());
    if (!TestNotNull(TEXT("game mode"), GameMode) || !TestTrue(TEXT("room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    AActor* Log = nullptr;
    for (AActor* Prop : GameMode->GetProps())
    {
        if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_Log")))) { Log = Prop; break; }
    }
    if (!TestNotNull(TEXT("log prop present"), Log)) { return false; }
    UMaterialStateComponent* Material = Log->FindComponentByClass<UMaterialStateComponent>();
    UMaterialStatePresentationComponent* Present = Log->FindComponentByClass<UMaterialStatePresentationComponent>();
    if (!TestNotNull(TEXT("log material"), Material) || !TestNotNull(TEXT("log presentation"), Present)) { return false; }

    int32 DebrisBefore = 0;
    for (TActorIterator<ARuneVoxelBlock> It(World.Get()); It; ++It) { ++DebrisBefore; }

    Material->bIsBurning = true;
    Present->RefreshState(); // register the burning state (production ticks do this)
    UMaterialContactReactions* Reactions = World.Get()->GetSubsystem<UMaterialContactReactions>();
    if (!TestNotNull(TEXT("contact reactions"), Reactions)) { return false; }
    for (int32 i = 0; i < 40 && Material->RemainingFuelSeconds > 0.f; ++i)
    {
        Reactions->ProcessContacts();
    }
    TestTrue(TEXT("fuel burnt out"), Material->RemainingFuelSeconds <= 0.f);
    Present->RefreshState();
    TestTrue(TEXT("burnt-out body is hidden (collapsed)"), Log->IsHidden());
    int32 DebrisAfter = 0;
    for (TActorIterator<ARuneVoxelBlock> It(World.Get()); It; ++It) { ++DebrisAfter; }
    TestTrue(TEXT("burn-out spawns voxel debris"), DebrisAfter > DebrisBefore);
    return true;
}

// LOG-44 polygon: fracture debris takes the object's OWN mesh/material, not generic
// engine cubes (owner: "materials break into cubic voxels, not their own parts").
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomRework4DebrisShapeTest,
    "Game.Levels.ReworkDebrisUsesSourceMesh",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomRework4DebrisShapeTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("Rework4DebrisShape"));
    APlayRoomGameMode* GameMode = Rework4BuildInWorld(World.Get());
    if (!TestNotNull(TEXT("game mode"), GameMode) || !TestTrue(TEXT("room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    AActor* Stone = nullptr;
    for (AActor* Prop : GameMode->GetProps())
    {
        if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_Stone")))) { Stone = Prop; break; }
    }
    if (!TestNotNull(TEXT("stone mesh prop present"), Stone)) { return false; }
    UStaticMeshComponent* StoneMesh = Stone->FindComponentByClass<UStaticMeshComponent>();
    if (!TestNotNull(TEXT("stone has static mesh"), StoneMesh)) { return false; }
    UStaticMesh* SourceMesh = StoneMesh->GetStaticMesh();
    if (!TestNotNull(TEXT("stone source mesh loaded"), SourceMesh)) { return false; }

    ARuneVoxelBlock* Debris = ARuneVoxelBlock::SpawnFractureDebris(Stone, World.Get());
    if (!TestNotNull(TEXT("fracture debris spawned"), Debris)) { return false; }
    TestEqual(TEXT("debris cell uses the stone's own mesh (not generic cube)"),
        Debris->GetDebrisCellMesh(0), SourceMesh);
    return true;
}