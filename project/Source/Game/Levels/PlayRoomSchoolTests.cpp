// LOG-44 F2: Death/Space/Chaos schools manifest as cast outcomes on real targets.
// Fixture idiom from PlayRoomTests.cpp: unique transient world with physics scene
// and BeginPlay, rooted actors, production cast path CastChainAtActorDetailed.

#include "Misc/AutomationTest.h"

#include "PlayRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/HealthComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
    // Unity-blob: file-prefixed helper names (PlayRoomSchool2*).
    APlayRoomGameMode* PlayRoomSchool2BuildInWorld(UWorld* World)
    {
        if (!World)
        {
            return nullptr;
        }
        APlayRoomGameMode* GameMode = World->SpawnActor<APlayRoomGameMode>();
        if (GameMode)
        {
            GameMode->bSpawnMonsters = true;
            GameMode->BuildPlayRoom();
        }
        return GameMode;
    }

    AActor* PlayRoomSchool2SpawnSimProp(UWorld* World, const FVector& Location)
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomSchool2DeathTest,
    "Game.Levels.SchoolDeathNecrosis",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomSchool2DeathTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlayRoomSchool2Death"));
    APlayRoomGameMode* GameMode = PlayRoomSchool2BuildInWorld(World.Get());
    if (!TestNotNull(TEXT("game mode"), GameMode) || !TestTrue(TEXT("room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    AActor* Devourer = GameMode->GetDevourer();
    if (!TestNotNull(TEXT("Devourer spawned"), Devourer))
    {
        return false;
    }
    URunePhysicsComponent* Physics = Devourer->FindComponentByClass<URunePhysicsComponent>();
    UHealthComponent* Health = Devourer->FindComponentByClass<UHealthComponent>();
    if (!TestNotNull(TEXT("Devourer has rune physics"), Physics) ||
        !TestNotNull(TEXT("Devourer has health"), Health))
    {
        return false;
    }

    // The transient fixture world does not dispatch BeginPlay (worldBegun=0), so
    // runtime-registered components never initialized (Health defaults to 0).
    // Dispatch BeginPlay on the monster so Health=MaxHealth, as in real PIE.
    if (!Devourer->HasActorBegunPlay())
    {
        Devourer->DispatchBeginPlay();
    }
    const float Before = Health->GetHealth();
    TestTrue(TEXT("Devourer starts at max health"), FMath::IsNearlyEqual(Before, Health->MaxHealth, 0.01f));
    FRune R; R.Id = ERuneId::Thanatos; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Devourer->GetActorLocation();
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Devourer, {R}, Ctx);
    TestTrue(TEXT("Thanatos applies necrosis (Death school)"), Outcome.bDeathApplied);
    TestTrue(TEXT("Thanatos reduces health"), Health->GetHealth() < Before - KINDA_SMALL_NUMBER);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomSchool2SpaceTest,
    "Game.Levels.SchoolSpaceBlink",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomSchool2SpaceTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlayRoomSchool2Space"));
    AActor* Prop = PlayRoomSchool2SpawnSimProp(World.Get(), FVector(0, 0, 200));
    if (!TestNotNull(TEXT("simulating prop spawned"), Prop))
    {
        return false;
    }
    if (!TestNotNull(TEXT("prop has rune physics"), Prop->FindComponentByClass<URunePhysicsComponent>()))
    {
        return false;
    }

    const FVector Before = Prop->GetActorLocation();
    FRune R; R.Id = ERuneId::Aether; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(1, 0, 0); Ctx.HitPosition = Before;
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Prop, {R}, Ctx);
    TestTrue(TEXT("Aether applies blink (Space school)"), Outcome.bSpaceApplied);
    const FVector Delta = Prop->GetActorLocation() - Before;
    TestTrue(TEXT("blink moves the prop (>50 cm)"), Delta.Size() > 50.0f);
    TestTrue(TEXT("blink follows cast direction"),
        FVector::DotProduct(Delta.GetSafeNormal(), FVector(1, 0, 0)) > 0.9f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomSchool2ChaosTest,
    "Game.Levels.SchoolChaosUnstable",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomSchool2ChaosTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlayRoomSchool2Chaos"));
    AActor* Prop = PlayRoomSchool2SpawnSimProp(World.Get(), FVector(0, 0, 200));
    if (!TestNotNull(TEXT("simulating prop spawned"), Prop))
    {
        return false;
    }
    if (!TestNotNull(TEXT("prop has rune physics"), Prop->FindComponentByClass<URunePhysicsComponent>()))
    {
        return false;
    }

    FRune R; R.Id = ERuneId::Chaos; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Prop->GetActorLocation();
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Prop, {R}, Ctx);
    TestTrue(TEXT("Chaos applies unstable effect (Chaos school)"), Outcome.bChaosApplied);
    return true;
}