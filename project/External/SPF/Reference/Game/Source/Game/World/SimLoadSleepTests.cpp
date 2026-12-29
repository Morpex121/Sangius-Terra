// SIM-LOAD-B: sleep invariants measured on existing bodies (read-only reconnaissance).
// B1 SLEEP != NoCollision, B2 wake before interaction, B3 island wake, B4 wake-equivalence
// (+B10 no wake-pop via mass/location), B7 wind below threshold does not wake.
// Reality of the repo: "sleep" is the rune flag bAsleep + FAR tier; Chaos sleep is not
// used anywhere (no PutRigidBodyToSleep), and there is no wake counter API — wakes are
// counted by polling IsAsleep() between fixed steps.
// Unity discipline: SimLoadSleep* prefix, qualified enums, no file-scope using.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RuneWindSubsystem.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneTypes.h"
#include "World/WorldRulesData.h"
#include "Engine/World.h"
#include "Engine/EngineTypes.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Components/StaticMeshComponent.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "UObject/StrongObjectPtr.h"
#include "RHI.h"

namespace SimLoadSleep
{
    constexpr float PhysicsDt = 1.f / 60.f;
    constexpr float CoordDt = 1.f / 30.f;
    using ETier = URunePhysicsComponent::ESimLodTier;

    struct FWorld
    {
        TStrongObjectPtr<UWorld> World;

        explicit FWorld(const TCHAR* Tag, bool bSimulatePhysics)
        {
            static int32 SimLoadSleepWorldSerial = 0;
            const FName Name(*FString::Printf(TEXT("SimLoadSleepWorld_%s_%d_%llu"), Tag,
                ++SimLoadSleepWorldSerial, (unsigned long long)GFrameCounter));
            const UWorld::InitializationValues Settings = UWorld::InitializationValues()
                .AllowAudioPlayback(false)
                .CreatePhysicsScene(true)
                .CreateNavigation(false)
                .CreateAISystem(false)
                .ShouldSimulatePhysics(bSimulatePhysics);
            World.Reset(UWorld::CreateWorld(EWorldType::Game, false, Name,
                GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
            if (GEngine && World.IsValid())
            {
                FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
                Context.SetCurrentWorld(World.Get());
            }
            // creature-fight fixture idiom (BeginPlay helper): UWorld::BeginPlay needs a
            // game instance and silently no-ops here; WorldSettings->NotifyBeginPlay is
            // what flips HasBegunPlay so spawned actors dispatch BeginPlay (registration).
            if (World.IsValid())
            {
                World->InitializeActorsForPlay(FURL());
                if (World->GetWorldSettings() && !World->HasBegunPlay())
                {
                    World->GetWorldSettings()->NotifyBeginPlay();
                }
            }
        }
        ~FWorld()
        {
            if (World.IsValid())
            {
                World->DestroyWorld(false);
                if (GEngine) { GEngine->DestroyWorldContext(World.Get()); }
            }
        }
        UWorld* Get() const { return World.Get(); }
    };

    struct FBody
    {
        AActor* Actor = nullptr;
        UStaticMeshComponent* Mesh = nullptr;
        URunePhysicsComponent* Physics = nullptr;
    };

    UStaticMesh* LoadCube()
    {
        return LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    }

    FBody SpawnBody(UWorld* World, const FVector& Location, bool bSimulate)
    {
        FBody Body;
        UStaticMesh* Cube = LoadCube();
        if (!World || !Cube) { return Body; }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Body.Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Body.Actor) { return Body; }
        Body.Mesh = NewObject<UStaticMeshComponent>(Body.Actor);
        Body.Actor->SetRootComponent(Body.Mesh);
        Body.Mesh->SetStaticMesh(Cube);
        Body.Mesh->SetMobility(EComponentMobility::Movable);
        Body.Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Body.Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Body.Mesh->RegisterComponent();
        if (bSimulate) { Body.Mesh->SetSimulatePhysics(true); }
        Body.Actor->SetActorLocation(Location);
        Body.Physics = URunePhysicsComponent::AddToActor(Body.Actor, EMaterialType::Stone, 0.f);
        return Body;
    }

    AActor* SpawnFloor(UWorld* World, const FVector& Location)
    {
        UStaticMesh* Cube = LoadCube();
        if (!World || !Cube) { return nullptr; }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Actor) { return nullptr; }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(Mesh);
        Mesh->SetStaticMesh(Cube);
        Mesh->SetMobility(EComponentMobility::Static);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        // Static mobility may not move after registration (PIE warning): author the
        // transform before RegisterComponent, otherwise the slab stays at the origin
        // and the stacked bodies free-fall past it.
        Mesh->SetWorldScale3D(FVector(10.f, 10.f, 1.f));
        Actor->SetActorLocation(Location);
        Mesh->RegisterComponent();
        return Actor;
    }

    void StepCoord(UWorld* World, float Seconds)
    {
        URunePhysicsWorldSubsystem* Coord = World ? World->GetSubsystem<URunePhysicsWorldSubsystem>() : nullptr;
        if (!Coord) { return; }
        const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / CoordDt));
        for (int32 i = 0; i < Steps; ++i) { Coord->Tick(CoordDt); }
    }

    // Physics frame pump (green idiom, FractureGCTests.cpp:494-518) + one coordinator step.
    void PumpTick(UWorld* World)
    {
        ++GFrameCounter;
        FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
        const FVector Gravity(0.f, 0.f, -980.f);
        if (Scene)
        {
            Scene->SetUpForFrame(&Gravity, PhysicsDt, 0, 1, PhysicsDt, 1, false);
            Scene->StartFrame();
        }
        if (World) { World->Tick(LEVELTICK_All, PhysicsDt); }
        if (Scene)
        {
            Scene->WaitPhysScenes();
            Scene->EndFrame();
        }
        if (URunePhysicsWorldSubsystem* Coord = World ? World->GetSubsystem<URunePhysicsWorldSubsystem>() : nullptr)
        {
            Coord->Tick(PhysicsDt);
        }
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadSleepKeepsCollisionTest,
    "Game.SimLoad.SleepKeepsCollision",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadSleepKeepsCollisionTest::RunTest(const FString& Parameters)
{
    SimLoadSleep::FWorld World(TEXT("B1"), false);
    UWorld* W = World.Get();
    if (!TestNotNull(TEXT("world"), W)) { return false; }
    SimLoadSleep::FBody Body = SimLoadSleep::SpawnBody(W, FVector(20000.f, 0.f, 50.f), false);
    if (!TestNotNull(TEXT("body physics"), Body.Physics)) { return false; }
    URunePhysicsWorldSubsystem* Coord = W->GetSubsystem<URunePhysicsWorldSubsystem>();
    AddInfo(FString::Printf(TEXT("DIAG begunPlay=%d registered=%d loc=%s near=%.0f med=%.0f"),
        W->HasBegunPlay() ? 1 : 0, Coord ? Coord->GetRegisteredComponentCount() : -1,
        *Body.Actor->GetActorLocation().ToString(), WorldRules::SimLodNearUU, WorldRules::SimLodMediumUU));
    SimLoadSleep::StepCoord(W, 0.2f); // no pawn -> origin reference; 20000 UU is FAR
    AddInfo(FString::Printf(TEXT("DIAG after-step registered=%d ref=%s tier=%d"),
        Coord ? Coord->GetRegisteredComponentCount() : -1,
        *Coord->GetSimLodReferenceLocation().ToString(), (int32)Body.Physics->GetSimLodTier()));
    TestEqual(TEXT("body tier is Far"), (int32)Body.Physics->GetSimLodTier(), (int32)SimLoadSleep::ETier::Far);
    TestTrue(TEXT("body is asleep"), Body.Physics->IsAsleep());
    TestEqual(TEXT("sleep keeps Query in collision"),
        (int32)Body.Mesh->GetCollisionEnabled(), (int32)ECollisionEnabled::QueryAndPhysics);

    FHitResult Hit;
    const bool bHit = W->LineTraceSingleByChannel(Hit, FVector(20000.f, 0.f, 500.f),
        FVector(20000.f, 0.f, -500.f), ECC_Visibility);
    TestTrue(TEXT("visibility trace hits the sleeping body"), bHit);
    TestTrue(TEXT("trace hit actor is the sleeping body"), Hit.GetActor() == Body.Actor);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadSleepWakeBeforeInteractionTest,
    "Game.SimLoad.WakeBeforeInteraction",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadSleepWakeBeforeInteractionTest::RunTest(const FString& Parameters)
{
    SimLoadSleep::FWorld World(TEXT("B2"), false);
    UWorld* W = World.Get();
    if (!TestNotNull(TEXT("world"), W)) { return false; }
    SimLoadSleep::FBody Body = SimLoadSleep::SpawnBody(W, FVector(20000.f, 0.f, 50.f), false);
    if (!TestNotNull(TEXT("body physics"), Body.Physics)) { return false; }
    SimLoadSleep::StepCoord(W, 0.2f);
    if (!TestTrue(TEXT("precondition: body asleep in Far"), Body.Physics->IsAsleep()
        && Body.Physics->GetSimLodTier() == SimLoadSleep::ETier::Far)) { return false; }

    const float T0 = Body.Physics->GetTemperature();
    FRuneCastContext Ctx;
    Ctx.CastDirection = FVector::ForwardVector;
    Ctx.HitPosition = Body.Actor->GetActorLocation();
    Ctx.HitComponent = Body.Mesh;
    const FRuneCastOutcome Outcome = Body.Physics->ApplyCast(
        { FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector } }, Ctx);

    // ApplyCast marks the target before any channel executes (ApplyCast -> MarkCastTarget).
    TestTrue(TEXT("cast woke the body"), !Body.Physics->IsAsleep());
    TestTrue(TEXT("importance woken"), Body.Physics->IsSimLodImportant());
    TestEqual(TEXT("wake registered at cast time, full window"),
        Body.Physics->GetSimLodImportanceRemaining(), WorldRules::SimLodImportanceWindowSeconds, 1e-4f);
    TestTrue(TEXT("cast effect is non-zero"), Outcome.AnyEffect());
    TestTrue(TEXT("cast heated the body after wake"), Body.Physics->GetTemperature() > T0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadSleepWakeEquivalenceTest,
    "Game.SimLoad.WakeEquivalence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadSleepWakeEquivalenceTest::RunTest(const FString& Parameters)
{
    SimLoadSleep::FWorld World(TEXT("B4"), false);
    UWorld* W = World.Get();
    if (!TestNotNull(TEXT("world"), W)) { return false; }
    SimLoadSleep::FBody Control = SimLoadSleep::SpawnBody(W, FVector(500.f, 0.f, 50.f), true);
    SimLoadSleep::FBody Slept = SimLoadSleep::SpawnBody(W, FVector(20000.f, 0.f, 50.f), true);
    if (!TestNotNull(TEXT("control physics"), Control.Physics)
        || !TestNotNull(TEXT("slept physics"), Slept.Physics)) { return false; }
    SimLoadSleep::StepCoord(W, 0.2f);
    if (!TestTrue(TEXT("precondition: control Near, slept Far/asleep"),
        Control.Physics->GetSimLodTier() == SimLoadSleep::ETier::Near
        && Slept.Physics->GetSimLodTier() == SimLoadSleep::ETier::Far
        && Slept.Physics->IsAsleep())) { return false; }

    const float MassBefore = Slept.Physics->GetBodyMassKg();
    const FVector LocBefore = Slept.Actor->GetActorLocation();
    Slept.Physics->MarkInteracted();
    TestTrue(TEXT("importance wake registered"), Slept.Physics->IsSimLodImportant());

    // Same heat impulse on the always-awake control and the slept-then-woken body.
    Control.Physics->ApplyContactHeatDelta(40.f);
    Slept.Physics->ApplyContactHeatDelta(40.f);
    SimLoadSleep::StepCoord(W, 0.5f);

    TestEqual(TEXT("wake-equivalence temperature"),
        Slept.Physics->GetTemperature(), Control.Physics->GetTemperature(), 1e-3f);
    const float MassAfter = Slept.Physics->GetBodyMassKg();
    TestEqual(TEXT("mass unchanged by sleep/wake (B10)"), MassAfter, MassBefore, 1e-3f);
    TestEqual(TEXT("mass matches control"), MassAfter, Control.Physics->GetBodyMassKg(), 1e-3f);
    TestTrue(TEXT("wake did not teleport (B10)"),
        Slept.Actor->GetActorLocation().Equals(LocBefore, 1e-3));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadSleepIslandWakeTest,
    "Game.SimLoad.IslandWake",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadSleepIslandWakeTest::RunTest(const FString& Parameters)
{
    SimLoadSleep::FWorld World(TEXT("B3"), true);
    UWorld* W = World.Get();
    if (!TestNotNull(TEXT("world"), W)) { return false; }
    SimLoadSleep::SpawnFloor(W, FVector(20000.f, 0.f, -50.f)); // top at Z=0
    SimLoadSleep::FBody A = SimLoadSleep::SpawnBody(W, FVector(20000.f, 0.f, 50.f), true);
    SimLoadSleep::FBody B = SimLoadSleep::SpawnBody(W, FVector(20000.f, 0.f, 150.f), true);
    if (!TestNotNull(TEXT("A physics"), A.Physics) || !TestNotNull(TEXT("B physics"), B.Physics)) { return false; }

    for (int32 i = 0; i < 120; ++i) { SimLoadSleep::PumpTick(W); } // settle 2 s
    if (!TestTrue(TEXT("precondition: A and B asleep in Far"),
        A.Physics->IsAsleep() && B.Physics->IsAsleep()
        && A.Physics->GetSimLodTier() == SimLoadSleep::ETier::Far
        && B.Physics->GetSimLodTier() == SimLoadSleep::ETier::Far)) { return false; }

    // Baseline: 60 quiet ticks establish resting noise BEFORE any wake (data-derived tolerance).
    const double Z0 = A.Actor->GetActorLocation().Z;
    for (int32 i = 0; i < 60; ++i) { SimLoadSleep::PumpTick(W); }
    const double ZBeforeWake = A.Actor->GetActorLocation().Z;
    const double NoiseCm = FMath::Abs(ZBeforeWake - Z0);
    const double TolCm = FMath::Max(2.0 * NoiseCm, 1.0); // 1 cm floor on a 100 cm cube
    // Fixture sanity: a resting stack must sit on the slab. Free-fall noise (>1 cm per
    // 60 ticks) means the support is missing, and no drift comparison is meaningful.
    if (!TestTrue(FString::Printf(TEXT("fixture: resting noise %.4f cm < 1 cm (A_z=%.2f)"),
        NoiseCm, ZBeforeWake), NoiseCm < 1.0)) { return false; }

    B.Physics->MarkInteracted(); // wake only B
    TestTrue(TEXT("B importance woken"), B.Physics->IsSimLodImportant());
    for (int32 i = 0; i < 60; ++i) { SimLoadSleep::PumpTick(W); }
    const double ZAfter = A.Actor->GetActorLocation().Z;
    const double DriftCm = FMath::Abs(ZAfter - ZBeforeWake);
    AddInfo(FString::Printf(TEXT("ISLANDWAKE A_z_drift=%.4f cm tol=%.4f cm noise=%.4f cm A_asleep=%d B_importance=%.2f"),
        DriftCm, TolCm, NoiseCm, A.Physics->IsAsleep() ? 1 : 0, B.Physics->GetSimLodImportanceRemaining()));
    TestTrue(FString::Printf(TEXT("waking B does not displace A: drift %.4f cm <= %.4f cm (noise %.4f)"),
        DriftCm, TolCm, NoiseCm), DriftCm <= TolCm);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadSleepWindBelowThresholdTest,
    "Game.SimLoad.WindBelowThresholdNoWake",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadSleepWindBelowThresholdTest::RunTest(const FString& Parameters)
{
    SimLoadSleep::FWorld World(TEXT("B7"), false);
    UWorld* W = World.Get();
    if (!TestNotNull(TEXT("world"), W)) { return false; }
    URuneWindSubsystem* Wind = W->GetSubsystem<URuneWindSubsystem>();
    if (!TestNotNull(TEXT("wind subsystem"), Wind)) { return false; }
    SimLoadSleep::FBody Body = SimLoadSleep::SpawnBody(W, FVector(20000.f, 0.f, 50.f), false);
    if (!TestNotNull(TEXT("body physics"), Body.Physics)) { return false; }

    // Below-threshold gust: 100 uu/s against WindMinEffectSpeedUU=150.
    Wind->SetBaseWindOverride(FVector(100.f, 0.f, 0.f));
    const float WindSpeed = Wind->GetWindAtPosition(Body.Actor->GetActorLocation()).Size();
    TestTrue(FString::Printf(TEXT("wind premise below threshold: %.1f < %.1f"),
        WindSpeed, WorldRules::WindMinEffectSpeedUU), WindSpeed < WorldRules::WindMinEffectSpeedUU);

    URunePhysicsWorldSubsystem* Coord = W->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!TestNotNull(TEXT("coordinator"), Coord)) { return false; }
    Coord->Tick(SimLoadSleep::CoordDt); // tier assignment
    if (!TestTrue(TEXT("precondition: body asleep in Far"),
        Body.Physics->IsAsleep() && Body.Physics->GetSimLodTier() == SimLoadSleep::ETier::Far)) { return false; }

    int32 WakeCount = 0;
    bool bPrevAsleep = Body.Physics->IsAsleep();
    for (int32 i = 0; i < 30; ++i)
    {
        Coord->Tick(SimLoadSleep::CoordDt);
        const bool bAsleepNow = Body.Physics->IsAsleep();
        if (bPrevAsleep && !bAsleepNow) { ++WakeCount; }
        bPrevAsleep = bAsleepNow;
    }
    AddInfo(FString::Printf(TEXT("WINDBELOWTHRESHOLD wakes=%d importance=%.3f asleep=%d"),
        WakeCount, Body.Physics->GetSimLodImportanceRemaining(), Body.Physics->IsAsleep() ? 1 : 0));
    TestEqual(TEXT("below-threshold wind never woke the body (wake count)"), WakeCount, 0);
    TestEqual(TEXT("no importance window granted"), Body.Physics->GetSimLodImportanceRemaining(), 0.f, 1e-6f);
    TestTrue(TEXT("body still asleep"), Body.Physics->IsAsleep());
    return true;
}
#endif
