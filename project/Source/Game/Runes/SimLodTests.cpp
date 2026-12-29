// Sim-LOD gate: distance tiers from the player pawn (WorldRules tunable).
// NEAR full sim each step; MEDIUM forces each step but coarse thermal at
// SimLodMediumTickSeconds; FAR statistical once per game hour (GameTimeSubsystem),
// near-zero per-frame cost; wake-on-approach promotes immediately; NEAR+MEDIUM
// count against ActiveBodyBudget (200), FAR does not.
// Unity discipline: SimLod* prefix, qualified enums, no file-scope using.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "World/WorldRulesData.h"
#include "World/GameTimeSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Components/SceneComponent.h"

namespace SimLod
{
    using ETier = URunePhysicsComponent::ESimLodTier;

    bool BeginPlay(UWorld* World)
    {
        if (!World || !World->GetWorldSettings()) { return false; }
        if (!World->HasBegunPlay()) { World->GetWorldSettings()->NotifyBeginPlay(); }
        return World->HasBegunPlay();
    }

    URunePhysicsComponent* SpawnBody(UWorld* World, const FVector& Location)
    {
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Actor) { return nullptr; }
        // A bare AActor has no root: SetActorLocation would be a no-op and every
        // body would sit at the origin (all NEAR). Give it a scene root.
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        Actor->SetActorLocation(Location);
        return URunePhysicsComponent::AddToActor(Actor, EMaterialType::Stone, 0.f);
    }

    void Step(UWorld* World, float Seconds)
    {
        // Chunked like the fixture pumps: a single large Coordinator->Tick is
        // capped at MaxStepsPerTick and would starve the medium accumulator.
        constexpr float Dt = 1.f / 30.f;
        const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
        URunePhysicsWorldSubsystem* Coord = World->GetSubsystem<URunePhysicsWorldSubsystem>();
        if (!Coord) { return; }
        for (int32 i = 0; i < Steps; ++i) { Coord->Tick(Dt); }
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLodTiersTest,
    "Game.Runes.SimLodTiers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLodTiersTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("SimLodTiers"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLod::BeginPlay(W))) { return false; }

    // (1) NEAR: full sim every step (hot body cools immediately).
    URunePhysicsComponent* Near = SimLod::SpawnBody(W, FVector(0.f, 0.f, 50.f));
    if (!TestNotNull(TEXT("near body"), Near)) { return false; }
    Near->ApplyContactHeatDelta(40.f);
    const float NearT0 = Near->GetTemperature();
    SimLod::Step(W, 0.1f);
    TestEqual(TEXT("near body tier is Near"), (int32)Near->GetSimLodTier(), (int32)SimLod::ETier::Near);
    TestTrue(TEXT("near full sim advances thermal within 0.1 s"), Near->GetTemperature() < NearT0);

    // (2) MEDIUM: coarse thermal — no advance before 0.5 s, one advance after.
    URunePhysicsComponent* Med = SimLod::SpawnBody(W, FVector(8000.f, 0.f, 50.f));
    if (!TestNotNull(TEXT("medium body"), Med)) { return false; }
    Med->ApplyContactHeatDelta(40.f);
    const float MedT0 = Med->GetTemperature();
    SimLod::Step(W, 0.2f);
    TestEqual(TEXT("medium body tier is Medium"), (int32)Med->GetSimLodTier(), (int32)SimLod::ETier::Medium);
    TestEqual(TEXT("medium thermal NOT advanced before 0.5 s"), Med->GetTemperature(), MedT0, 1e-4f);
    SimLod::Step(W, 0.4f);
    TestTrue(TEXT("medium thermal advanced once past 0.5 s"), Med->GetTemperature() < MedT0);

    // (3) FAR: statistical — no per-frame advance; one tick per game hour.
    URunePhysicsComponent* Far = SimLod::SpawnBody(W, FVector(20000.f, 0.f, 50.f));
    if (!TestNotNull(TEXT("far body"), Far)) { return false; }
    Far->ApplyContactHeatDelta(40.f);
    const float FarT0 = Far->GetTemperature();
    SimLod::Step(W, 1.0f);
    TestEqual(TEXT("far body tier is Far"), (int32)Far->GetSimLodTier(), (int32)SimLod::ETier::Far);
    TestEqual(TEXT("far no per-frame thermal advance"), Far->GetTemperature(), FarT0, 1e-4f);
    TestEqual(TEXT("far no tick before a game hour"), Far->GetFarTickCount(), 0);
    if (UGameTimeSubsystem* Time = W->GetSubsystem<UGameTimeSubsystem>())
    {
        Time->AdvanceGameTime(3600.f);
    }
    SimLod::Step(W, 0.1f);
    TestTrue(TEXT("far ticked once after a game hour"), Far->GetFarTickCount() >= 1);
    TestTrue(TEXT("far statistical relax toward ambient"), Far->GetTemperature() < FarT0);

    // (4) Wake-on-approach: far -> near promotes immediately; back demotes.
    Far->GetOwner()->SetActorLocation(FVector(1000.f, 0.f, 50.f));
    SimLod::Step(W, 0.1f);
    TestEqual(TEXT("wake-on-approach promotes to Near"), (int32)Far->GetSimLodTier(), (int32)SimLod::ETier::Near);
    Far->GetOwner()->SetActorLocation(FVector(20000.f, 0.f, 50.f));
    SimLod::Step(W, 0.1f);
    TestEqual(TEXT("moving away demotes to Far"), (int32)Far->GetSimLodTier(), (int32)SimLod::ETier::Far);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLodBudgetTest,
    "Game.Runes.SimLodBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLodBudgetTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("SimLodBudget"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLod::BeginPlay(W))) { return false; }
    URunePhysicsWorldSubsystem* Coord = W->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!TestNotNull(TEXT("coordinator"), Coord)) { return false; }

    // 201 near bodies: budget caps full sim at 200, the excess demotes to Far.
    TArray<URunePhysicsComponent*> Bodies;
    for (int32 i = 0; i < WorldRules::ActiveBodyBudget + 1; ++i)
    {
        const FVector Loc((i % 20) * 100.f, (i / 20) * 100.f, 50.f);
        if (URunePhysicsComponent* B = SimLod::SpawnBody(W, Loc)) { Bodies.Add(B); }
    }
    // One far body must NOT consume budget.
    URunePhysicsComponent* FarBody = SimLod::SpawnBody(W, FVector(20000.f, 0.f, 50.f));
    SimLod::Step(W, 0.1f);
    TestEqual(TEXT("full-sim count capped at ActiveBodyBudget"),
        Coord->GetLastFullSimCount(), WorldRules::ActiveBodyBudget);
    int32 FarCount = 0;
    for (URunePhysicsComponent* B : Bodies)
    {
        if (B->GetSimLodTier() == SimLod::ETier::Far) { ++FarCount; }
    }
    TestTrue(TEXT("over-budget near body demoted to Far"), FarCount >= 1);
    if (TestNotNull(TEXT("far body"), FarBody))
    {
        TestEqual(TEXT("far body stays Far (not counted)"), (int32)FarBody->GetSimLodTier(), (int32)SimLod::ETier::Far);
    }
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS