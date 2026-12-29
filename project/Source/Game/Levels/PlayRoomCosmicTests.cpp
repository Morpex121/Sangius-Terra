// LOG-44 F3: high runes (TheOne/Chaos/Cosmos) trigger cosmic phases directly
// from a cast; the gravity-well presentation follows the granted gravity status.
// Fixture idiom from PlayRoomSchoolTests.cpp: unique transient world, sim prop,
// production cast path CastChainAtActorDetailed. No BeginPlay needed: ApplyCast
// and GetStellarState are synchronous; RefreshState drives the presentation.

#include "Misc/AutomationTest.h"

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneCosmicPresentationComponent.h"
#include "Physics/StellarPhysics.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
    // Unity-blob: file-prefixed helper name (RuneCosmic3*).
    AActor* RuneCosmic3SpawnSimProp(UWorld* World, const FVector& Location)
    {
        if (!World)
        {
            return nullptr;
        }
        UStaticMesh* Cube = Cast<UStaticMesh>(StaticLoadObject(
            UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        if (!Cube)
        {
            return nullptr;
        }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Actor)
        {
            return nullptr;
        }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(Mesh);
        Mesh->SetStaticMesh(Cube);
        Mesh->RegisterComponent();
        Mesh->SetSimulatePhysics(true);
        Mesh->SetEnableGravity(false);
        Actor->SetActorLocation(Location);
        URunePhysicsComponent::AddToActor(Actor, EMaterialType::Stone, 0.5f);
        return Actor;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomCosmic3TheOneTest,
    "Game.Levels.CosmicTheOneStar",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomCosmic3TheOneTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("RuneCosmic3TheOne"));
    AActor* Prop = RuneCosmic3SpawnSimProp(World.Get(), FVector(0, 0, 200));
    if (!TestNotNull(TEXT("simulating prop spawned"), Prop))
    {
        return false;
    }
    URunePhysicsComponent* Physics = Prop->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("prop has rune physics"), Physics))
    {
        return false;
    }
    FRune R; R.Id = ERuneId::TheOne; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Prop->GetActorLocation();
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Prop, {R}, Ctx);
    TestTrue(TEXT("TheOne cast produces an effect"), Outcome.AnyEffect());
    TestTrue(TEXT("TheOne triggers the Star cosmic phase"),
        Physics->GetStellarState().CosmicPhase == ECosmicState::Star);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomCosmic3ChaosTest,
    "Game.Levels.CosmicChaosSupernova",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomCosmic3ChaosTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("RuneCosmic3Chaos"));
    AActor* Prop = RuneCosmic3SpawnSimProp(World.Get(), FVector(0, 0, 200));
    if (!TestNotNull(TEXT("simulating prop spawned"), Prop))
    {
        return false;
    }
    URunePhysicsComponent* Physics = Prop->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("prop has rune physics"), Physics))
    {
        return false;
    }
    FRune R; R.Id = ERuneId::Chaos; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Prop->GetActorLocation();
    URuneMatrix::CastChainAtActorDetailed(Prop, {R}, Ctx);
    TestTrue(TEXT("Chaos triggers the Supernova cosmic phase"),
        Physics->GetStellarState().CosmicPhase == ECosmicState::Supernova);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomCosmic3CosmosTest,
    "Game.Levels.CosmicCosmosBlackHole",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomCosmic3CosmosTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("RuneCosmic3Cosmos"));
    AActor* Prop = RuneCosmic3SpawnSimProp(World.Get(), FVector(0, 0, 200));
    if (!TestNotNull(TEXT("simulating prop spawned"), Prop))
    {
        return false;
    }
    URunePhysicsComponent* Physics = Prop->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("prop has rune physics"), Physics))
    {
        return false;
    }
    FRune R; R.Id = ERuneId::Cosmos; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Prop->GetActorLocation();
    URuneMatrix::CastChainAtActorDetailed(Prop, {R}, Ctx);
    TestTrue(TEXT("Cosmos triggers the BlackHole cosmic phase"),
        Physics->GetStellarState().CosmicPhase == ECosmicState::BlackHole);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomCosmic3GravityWellTest,
    "Game.Levels.CosmicGravityWell",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomCosmic3GravityWellTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("RuneCosmic3GravityWell"));
    AActor* Prop = RuneCosmic3SpawnSimProp(World.Get(), FVector(0, 0, 200));
    if (!TestNotNull(TEXT("simulating prop spawned"), Prop))
    {
        return false;
    }
    URunePhysicsComponent* Physics = Prop->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("prop has rune physics"), Physics))
    {
        return false;
    }
    URuneCosmicPresentationComponent* Present = NewObject<URuneCosmicPresentationComponent>(Prop);
    Prop->AddInstanceComponent(Present);
    Present->RegisterComponent();

    FRune R; R.Id = ERuneId::Gebo; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Prop->GetActorLocation();
    URuneMatrix::CastChainAtActorDetailed(Prop, {R}, Ctx);
    TestTrue(TEXT("Gebo grants a gravity status"), !FMath::IsNearlyZero(Physics->GetGravityDelta()));
    Present->RefreshState();
    TestTrue(TEXT("gravity-well presentation is active"), Present->IsGravityWellActive());
    return true;
}
