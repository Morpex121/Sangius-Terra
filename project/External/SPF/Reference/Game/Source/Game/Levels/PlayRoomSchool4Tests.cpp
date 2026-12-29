// LOG-44 F4: Time/Memory/Nature/Blood schools manifest as cast outcomes on real targets.
// Fixture idiom from PlayRoomSchoolTests.cpp: unique transient world, sim props and
// health actors, production cast path CastChainAtActorDetailed. Health actors dispatch
// BeginPlay explicitly (the fixture world does not auto-init runtime components).

#include "Misc/AutomationTest.h"

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/HealthComponent.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
    // Unity-blob: file-prefixed helper names (RuneSchool4*).
    AActor* RuneSchool4SpawnSimProp(UWorld* World, const FVector& Location)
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

    // Spawns at full health (BeginPlay sets Health=MaxHealth); tests that need a
    // wounded body apply damage themselves so full-health targets stay untouched.
    AActor* RuneSchool4SpawnHealthActor(UWorld* World, const FVector& Location)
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
        UHealthComponent* Health = NewObject<UHealthComponent>(Actor);
        Health->MaxHealth = 100.0f;
        Actor->AddInstanceComponent(Health);
        Health->RegisterComponent();
        URunePhysicsComponent::AddToActor(Actor, EMaterialType::Flesh, 0.5f);
        if (!Actor->HasActorBegunPlay())
        {
            Actor->DispatchBeginPlay();
        }
        return Actor;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomSchool4TimeTest,
    "Game.Levels.SchoolTimeDilation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomSchool4TimeTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("RuneSchool4Time"));
    AActor* Prop = RuneSchool4SpawnSimProp(World.Get(), FVector(0, 0, 200));
    if (!TestNotNull(TEXT("simulating prop spawned"), Prop))
    {
        return false;
    }
    if (!TestNotNull(TEXT("prop has rune physics"), Prop->FindComponentByClass<URunePhysicsComponent>()))
    {
        return false;
    }
    FRune R; R.Id = ERuneId::Chronos; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Prop->GetActorLocation();
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Prop, {R}, Ctx);
    TestTrue(TEXT("Chronos applies time dilation (Time school)"), Outcome.bTimeApplied);
    TestTrue(TEXT("Chronos speeds the prop up to 1.5x"),
        FMath::IsNearlyEqual(Prop->CustomTimeDilation, 1.5f, 0.01f));

    AActor* SlowProp = RuneSchool4SpawnSimProp(World.Get(), FVector(300, 0, 200));
    if (!TestNotNull(TEXT("second simulating prop spawned"), SlowProp))
    {
        return false;
    }
    FRune SlowRune; SlowRune.Id = ERuneId::Kairos; SlowRune.Magnitude = 1.f;
    FRuneCastContext SlowCtx; SlowCtx.CastDirection = FVector(0, 1, 0); SlowCtx.HitPosition = SlowProp->GetActorLocation();
    const FRuneCastOutcome SlowOutcome = URuneMatrix::CastChainAtActorDetailed(SlowProp, {SlowRune}, SlowCtx);
    TestTrue(TEXT("Kairos applies time dilation (Time school)"), SlowOutcome.bTimeApplied);
    TestTrue(TEXT("Kairos slows the prop to 0.75x"),
        FMath::IsNearlyEqual(SlowProp->CustomTimeDilation, 0.75f, 0.01f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomSchool4MemoryTest,
    "Game.Levels.SchoolMemoryEcho",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomSchool4MemoryTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("RuneSchool4Memory"));
    AActor* Prop = RuneSchool4SpawnSimProp(World.Get(), FVector(0, 0, 200));
    if (!TestNotNull(TEXT("simulating prop spawned"), Prop))
    {
        return false;
    }
    URunePhysicsComponent* Physics = Prop->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("prop has rune physics"), Physics))
    {
        return false;
    }
    FRune R; R.Id = ERuneId::Eye; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Prop->GetActorLocation();
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Prop, {R}, Ctx);
    TestTrue(TEXT("Eye records a memory echo (Memory school)"), Outcome.bMemoryApplied);
    TestTrue(TEXT("memory echo level is positive"), Physics->GetMemoryEchoLevel() > 0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomSchool4NatureTest,
    "Game.Levels.SchoolNatureRegen",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomSchool4NatureTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("RuneSchool4Nature"));
    AActor* Actor = RuneSchool4SpawnHealthActor(World.Get(), FVector(0, 0, 200));
    if (!TestNotNull(TEXT("health actor spawned"), Actor))
    {
        return false;
    }
    URunePhysicsComponent* Physics = Actor->FindComponentByClass<URunePhysicsComponent>();
    UHealthComponent* Health = Actor->FindComponentByClass<UHealthComponent>();
    if (!TestNotNull(TEXT("actor has rune physics"), Physics) ||
        !TestNotNull(TEXT("actor has health"), Health))
    {
        return false;
    }
    Health->ApplyDamage(50.f);
    TestTrue(TEXT("actor starts wounded at 50 HP"), FMath::IsNearlyEqual(Health->GetHealth(), 50.f, 0.01f));

    FRune R; R.Id = ERuneId::Berkana; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Actor->GetActorLocation();
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Actor, {R}, Ctx);
    TestTrue(TEXT("Berkana grants regen (Nature school)"), Outcome.bNatureApplied);
    TestTrue(TEXT("regen status is running"), Physics->GetRegenTimeRemaining() > 0.f);

    const float AfterCast = Health->GetHealth();
    Physics->TickFixedStep(1.0f, nullptr);
    TestTrue(TEXT("regen healed the actor above 50 HP"), Health->GetHealth() > 50.f);
    TestTrue(TEXT("regen tick heals beyond the immediate cast heal"),
        Health->GetHealth() > AfterCast + KINDA_SMALL_NUMBER);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomSchool4BloodTest,
    "Game.Levels.SchoolBloodLifesteal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomSchool4BloodTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("RuneSchool4Blood"));
    AActor* Caster = RuneSchool4SpawnHealthActor(World.Get(), FVector(-200, 0, 200));
    AActor* Target = RuneSchool4SpawnHealthActor(World.Get(), FVector(200, 0, 200));
    if (!TestNotNull(TEXT("caster spawned"), Caster) || !TestNotNull(TEXT("target spawned"), Target))
    {
        return false;
    }
    UHealthComponent* CasterHealth = Caster->FindComponentByClass<UHealthComponent>();
    UHealthComponent* TargetHealth = Target->FindComponentByClass<UHealthComponent>();
    if (!TestNotNull(TEXT("caster has health"), CasterHealth) ||
        !TestNotNull(TEXT("target has health"), TargetHealth))
    {
        return false;
    }
    CasterHealth->ApplyDamage(50.f);
    TestTrue(TEXT("caster starts wounded at 50 HP"), FMath::IsNearlyEqual(CasterHealth->GetHealth(), 50.f, 0.01f));
    TestTrue(TEXT("target starts at full health"), FMath::IsNearlyEqual(TargetHealth->GetHealth(), 100.f, 0.01f));

    FRune R; R.Id = ERuneId::Thanatos; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(1, 0, 0); Ctx.HitPosition = Target->GetActorLocation();
    Ctx.CasterActor = Caster;
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Target, {R}, Ctx);
    TestTrue(TEXT("Thanatos applies necrosis (Death school)"), Outcome.bDeathApplied);
    TestTrue(TEXT("target health reduced by necrosis"), TargetHealth->GetHealth() < 100.f - KINDA_SMALL_NUMBER);
    TestTrue(TEXT("Blood lifesteal applied"), Outcome.bBloodApplied);
    TestTrue(TEXT("caster healed by lifesteal"), CasterHealth->GetHealth() > 50.f + KINDA_SMALL_NUMBER);
    return true;
}
