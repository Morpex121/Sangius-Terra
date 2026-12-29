// ARS-08 native scoped integration-harness tests (test-only harness, default OFF).
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ARS/ArsIntegrationHarness.h"
#include "ARS/ArsSpatialPolicy.h"
#include "ARS/ArsStaticVisualBackend.h"
#include "ARS/ArsVisualCostContract.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "ProceduralMeshComponent.h"

namespace ArsIntegrationTests
{
    using namespace ArsIntegration;

    static UWorld* CreateIntegrationWorld()
    {
        const UWorld::InitializationValues Init = UWorld::InitializationValues()
            .AllowAudioPlayback(false)
            .CreatePhysicsScene(true)
            .CreateNavigation(false)
            .CreateAISystem(false)
            .ShouldSimulatePhysics(false);
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
        if (World)
        {
            World->InitializeActorsForPlay(FURL());
            World->BeginPlay();
        }
        return World;
    }

    static int32 CountIntegrationActors(UWorld* World)
    {
        int32 Count = 0;
        for (TActorIterator<AActor> It(World); It; ++It) { ++Count; }
        return Count;
    }

    static FString IntegrationWorldId(UWorld* World)
    {
        return FString::Printf(TEXT("world:%s"), *World->GetName());
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsIntegrationMixedWorkloadTest,
    "Game.ARS.Integration.MixedWorkloadOracle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsIntegrationMixedWorkloadTest::RunTest(const FString& Parameters)
{
    using namespace ArsIntegration;
    using namespace ArsIntegrationTests;
    UWorld* World = CreateIntegrationWorld();
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    const FString WorldId = IntegrationWorldId(World);
    TArray<FScenarioEntity> Scenario;
    GenerateScenario(WorldId, 24, 6, Scenario);
    TestEqual(TEXT("scenario size"), Scenario.Num(), 30);

    FArsIntegrationHarness Harness;
    FConfig Config;
    Config.bEnableArs = true;
    Config.SpatialCaps.DwellSeconds = 0.0f;
    Config.SpatialCaps.NearCm = 3000.0f; Config.SpatialCaps.MidCm = 9000.0f; Config.SpatialCaps.FarCm = 16000.0f;
    Config.SpatialCaps.NearBudget = 64; Config.SpatialCaps.MidBudget = 64; Config.SpatialCaps.FarBudget = 64;
    FString Reason;
    TestTrue(TEXT("harness init"), Harness.Initialize(World, Config, Reason));
    TestTrue(TEXT("harness enabled"), Harness.IsEnabled() && Harness.IsInitialized());
    TestTrue(TEXT("apply scenario"), Harness.ApplyScenario(Scenario, TArray<FString>(), 1, Reason));

    FStepResult Last;
    for (int32 i = 0; i < 4; ++i) { Last = Harness.Step(0.016f, FVector::ZeroVector, 32); }
    TestEqual(TEXT("all static active"), Last.StaticActive, 24);
    TestEqual(TEXT("all mutable active"), Last.MutableActive, 6);
    TestTrue(TEXT("no pending after steps"), Last.StaticPending == 0 && Last.MutablePending == 0);
    TestTrue(TEXT("authority digest present"), !Last.AuthorityDigest.IsEmpty());
    TestTrue(TEXT("static/mutable digests present"), !Last.StaticDigest.IsEmpty() && !Last.MutableDigest.IsEmpty());
    TestTrue(TEXT("spatial residents admitted"), Last.SpatialResidents > 0 && Last.SpatialResidents <= 30);
    TestTrue(TEXT("protected spatial entity resident"), Harness.GetSpatialPolicy().FindEntity(TEXT("static_0000")) != nullptr
        && Harness.GetSpatialPolicy().FindEntity(TEXT("static_0000"))->CurrentTier != ArsSpatial::ETier::None);

    const ArsMutable::FEntry* MEntry = Harness.GetMutableBackend().FindEntry(TEXT("mutable_0000"));
    TestTrue(TEXT("mutable visual actual PMC"), MEntry && MEntry->Status == ArsMutable::EStatus::Active && MEntry->Component.IsValid());
    const FVector OldSize = MEntry ? MEntry->SizeCm : FVector::ZeroVector;
    UProceduralMeshComponent* MComp = MEntry ? MEntry->Component.Get() : nullptr;
    const FString DigestBefore = Last.AuthorityDigest;

    // Mutate mutable geometry (revision + size) in unified scenario; old visual invalidated and rebuilt.
    for (FScenarioEntity& E : Scenario)
    {
        if (E.Record.EntityId == TEXT("mutable_0000"))
        {
            E.Record.Revision = 2;
            E.Record.Transform = FTransform(FRotator::ZeroRotator, FVector(123.0f, 45.0f, 67.0f), FVector(1.0f));
            E.Record.BoundsExtentCm = FVector(60.0f, 50.0f, 40.0f);
            E.MutableSpec.Revision = 2;
            E.MutableSpec.SizeCm = FVector(120.0f, 100.0f, 80.0f);
            E.MutableSpec.BoundsExtentCm = FVector(60.0f, 50.0f, 40.0f);
            E.MutableSpec.Transform = E.Record.Transform;
            E.MutableSpec.GeometryKey = TEXT("mut_box_v2");
        }
    }
    TestTrue(TEXT("mutated scenario apply"), Harness.ApplyScenario(Scenario, TArray<FString>(), 2, Reason));
    TestTrue(TEXT("mutable invalidation visible before step"), Harness.GetMutableBackend().GetActiveVisualCount() == 5);
    Last = Harness.Step(0.016f, FVector::ZeroVector, 32);
    TestEqual(TEXT("mutated mutable active again"), Last.MutableActive, 6);
    TestFalse(TEXT("authority digest changed after mutation"), Last.AuthorityDigest == DigestBefore);
    const ArsMutable::FEntry* MEntry2 = Harness.GetMutableBackend().FindEntry(TEXT("mutable_0000"));
    UProceduralMeshComponent* MComp2 = MEntry2 ? MEntry2->Component.Get() : nullptr;
    TestTrue(TEXT("mutated visual bounds updated"), MEntry2 && MEntry2->Status == ArsMutable::EStatus::Active && MComp2 != nullptr);
    if (MComp2)
    {
        FProcMeshSection* Section = MComp2->GetProcMeshSection(0);
        TestTrue(TEXT("mutated actual bounds match new size"), Section && Section->SectionLocalBox.Min.Equals(FVector(-60, -50, -40), 0.01)
            && Section->SectionLocalBox.Max.Equals(FVector(60, 50, 40), 0.01));
    }
    TestTrue(TEXT("mutated actor location updated"), MEntry2 && MEntry2->Actor.IsValid()
        && MEntry2->Actor->GetActorLocation().Equals(FVector(123, 45, 67), 0.01));
    TestTrue(TEXT("old size different"), !OldSize.Equals(FVector(120, 100, 80), 0.01));
    // Static ISM group active with actual instances; no mutable entity in static groups.
    TestTrue(TEXT("static ISM active entries"), Harness.GetStaticBackend().GetGroupCount() >= 1);
    TestTrue(TEXT("static/mutable backends isolate mutable ids"), Harness.GetStaticBackend().FindEntry(TEXT("mutable_0000")) == nullptr
        && Harness.GetMutableBackend().FindEntry(TEXT("static_0000")) == nullptr);
    Harness.Shutdown();
    TestTrue(TEXT("shutdown clean"), !Harness.IsInitialized());

    // Disabled baseline path: authority updates but zero ARS visuals/actors allocated.
    const int32 ActorsAfterEnabledShutdown = CountIntegrationActors(World);
    FArsIntegrationHarness Disabled;
    FConfig DisabledConfig;
    DisabledConfig.bEnableArs = false;
    TestTrue(TEXT("disabled init"), Disabled.Initialize(World, DisabledConfig, Reason));
    TestTrue(TEXT("disabled apply"), Disabled.ApplyScenario(Scenario, TArray<FString>(), 1, Reason));
    const FStepResult DisabledStep = Disabled.Step(0.016f, FVector::ZeroVector, 32);
    TestTrue(TEXT("disabled produces no ARS visuals"), DisabledStep.StaticActive == 0 && DisabledStep.MutableActive == 0
        && DisabledStep.SpatialResidents == 0 && !DisabledStep.AuthorityDigest.IsEmpty());
    TestEqual(TEXT("disabled spawns no actors"), CountIntegrationActors(World), ActorsAfterEnabledShutdown);
    TestTrue(TEXT("disabled backends stay inactive"), !Disabled.GetStaticBackend().IsActivated() && !Disabled.GetMutableBackend().IsActivated()
        && !Disabled.GetSpatialPolicy().IsInitialized());
    Disabled.Shutdown();
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsIntegrationDefaultOffTest,
    "Game.ARS.Integration.DefaultOffRegression",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsIntegrationDefaultOffTest::RunTest(const FString& Parameters)
{
    using namespace ArsIntegration;
    using namespace ArsIntegrationTests;
    UWorld* World = CreateIntegrationWorld();
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    const int32 BaselineActors = CountIntegrationActors(World);
    // Production-shaped backends are default OFF by construction.
    ArsStaticVisual::FArsStaticVisualBackend StaticBackend;
    ArsMutable::FArsMutableVisualBackend MutableBackend;
    ArsSpatial::FArsSpatialPolicy SpatialPolicy;
    ArsContracts::FArsSarShadowAdapter SarAdapter;
    TestTrue(TEXT("static default off"), StaticBackend.IsDefaultOff() && !StaticBackend.IsDefaultActivationEnabled()
        && !StaticBackend.bAutomaticActuator && StaticBackend.ActuatorGrant == TEXT("NONE_IN_THIS_GATE"));
    TestTrue(TEXT("mutable default off"), MutableBackend.IsDefaultOff() && !MutableBackend.IsDefaultActivationEnabled()
        && !MutableBackend.bAutomaticActuator && MutableBackend.ActuatorGrant == TEXT("NONE_IN_THIS_GATE"));
    TestTrue(TEXT("spatial default off"), !SpatialPolicy.IsInitialized() && !SpatialPolicy.IsDefaultActivationEnabled()
        && !SpatialPolicy.bAutomaticActuator && SpatialPolicy.ActuatorGrant == TEXT("NONE_IN_THIS_GATE"));
    TestTrue(TEXT("sar adapter default off"), !SarAdapter.IsInitialized() && !SarAdapter.IsDefaultActivationEnabled());
    TestTrue(TEXT("cost default off"), !ArsVisualCost::IsDefaultActivationEnabled());
    TestTrue(TEXT("no actors spawned by construction"), CountIntegrationActors(World) == BaselineActors);

    FArsIntegrationHarness Harness;
    TestTrue(TEXT("harness default not initialized"), !Harness.IsInitialized() && Harness.IsDefaultOffInNormalStartup());
    FConfig Config;
    TestFalse(TEXT("harness config default ARS off"), Config.bEnableArs);
    Config.bEnableArs = false;
    FString Reason;
    TestTrue(TEXT("disabled harness init"), Harness.Initialize(World, Config, Reason));
    TArray<FScenarioEntity> Scenario;
    GenerateScenario(IntegrationWorldId(World), 8, 2, Scenario);
    TestTrue(TEXT("disabled scenario authority only"), Harness.ApplyScenario(Scenario, TArray<FString>(), 1, Reason));
    Harness.Step(0.016f, FVector::ZeroVector, 16);
    TestEqual(TEXT("no production activation actors"), CountIntegrationActors(World), BaselineActors);
    TestTrue(TEXT("backends inactive after disabled harness"), !Harness.GetStaticBackend().IsActivated()
        && !Harness.GetMutableBackend().IsActivated() && !Harness.GetSpatialPolicy().IsInitialized());
    // Mutator reject fail-closed in default-off instances.
    TestFalse(TEXT("mutable apply before init rejected"), MutableBackend.ApplySnapshot(ArsMutable::FSnapshot(), Reason));
    TestFalse(TEXT("static apply before init rejected"), StaticBackend.ApplySnapshot(ArsStaticVisual::FSnapshot(), Reason));
    TestEqual(TEXT("mutable not initialized reason"), Reason, FString(TEXT("NOT_INITIALIZED")));
    Harness.Shutdown();
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsIntegrationPressureTest,
    "Game.ARS.Integration.PressureLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsIntegrationPressureTest::RunTest(const FString& Parameters)
{
    using namespace ArsIntegration;
    using namespace ArsIntegrationTests;
    UWorld* World = CreateIntegrationWorld();
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    const int32 BaselineActors = CountIntegrationActors(World);
    const FString WorldId = IntegrationWorldId(World);
    TArray<FScenarioEntity> Scenario;
    GenerateScenario(WorldId, 40, 12, Scenario);
    FArsIntegrationHarness Harness;
    FConfig Config;
    Config.bEnableArs = true;
    Config.StaticMaxInstances = 64; Config.StaticMaxEntities = 64; Config.StaticMaxGroups = 4; Config.StaticMaxPending = 64; Config.StaticMaxWorkPerFlush = 8;
    Config.MutableMaxEntities = 16; Config.MutableMaxJobs = 1; Config.MutableMaxInFlightBytes = 1 << 20;
    Config.MutableMaxMeshBytes = 1 << 20; Config.MutableMaxTriangles = 256; Config.MutableMaxVertices = 256;
    Config.SpatialCaps.DwellSeconds = 0.0f; Config.SpatialCaps.MaxCandidatesPerTick = 64; Config.SpatialCaps.MaxTransitionsPerTick = 4;
    Config.SpatialCaps.MaxEvictionsPerTick = 2; Config.SpatialCaps.NearBudget = 4; Config.SpatialCaps.MidBudget = 6; Config.SpatialCaps.FarBudget = 8;
    Config.SpatialCaps.NearCm = 2000.0f; Config.SpatialCaps.MidCm = 4000.0f; Config.SpatialCaps.FarCm = 8000.0f;
    FString Reason;
    TestTrue(TEXT("pressure init"), Harness.Initialize(World, Config, Reason));
    TestTrue(TEXT("pressure scenario apply"), Harness.ApplyScenario(Scenario, TArray<FString>(), 1, Reason));
    // Bounded caps must reject/defer explicitly rather than silently drop.
    TestTrue(TEXT("mutable job cap explicit"), Harness.GetMutableBackend().GetPendingJobCount() <= 1
        && Harness.GetMutableBackend().GetCounter(TEXT("queue_rejected")) >= 1);
    TestTrue(TEXT("protected unsatisfied explicit when queue rejects protected"), Harness.GetMutableBackend().GetProtectedUnsatisfied().Contains(TEXT("mutable_0011")));
    const ArsMutable::FEntry* AnyEntity = Harness.GetMutableBackend().FindEntry(TEXT("mutable_0000"));
    TestTrue(TEXT("protected mutable tracked"), AnyEntity != nullptr);

    FStepResult Last;
    for (int32 Cycle = 0; Cycle < 12; ++Cycle)
    {
        if (Cycle > 0)
        {
            TestTrue(TEXT("pressure reapply retries rejected"), Harness.ApplyScenario(Scenario, TArray<FString>(), Cycle + 1, Reason));
        }
        Last = Harness.Step(0.016f, FVector::ZeroVector, 8);
        TestTrue(TEXT("static pending bounded"), Last.StaticPending <= 64 && Last.StaticActive <= 40);
        TestTrue(TEXT("mutable per-step work bounded"), Last.MutablePending <= 1 && Last.MutableActive <= 12);
        TestTrue(TEXT("spatial candidates bounded"), Last.SpatialCandidates <= 64);
        TestTrue(TEXT("spatial events capped"), Last.SpatialEvents <= 4);
    }
    TestEqual(TEXT("all mutable eventually active after retries"), Harness.GetMutableBackend().GetActiveVisualCount(), 12);
    TestTrue(TEXT("protected retained resident"), Harness.GetSpatialPolicy().FindEntity(TEXT("mutable_0000")) != nullptr);
    TestTrue(TEXT("counters fresh per activation"), Harness.GetStaticBackend().GetCounter(TEXT("initializations")) == 1);

    // Churn: remove one mutable entity, tombstone one static entity, unload one mutable entity, move camera far.
    TArray<FScenarioEntity> Next;
    TArray<FString> Tombs;
    for (const FScenarioEntity& E : Scenario)
    {
        if (E.Record.EntityId == TEXT("static_0001")) { Tombs.Add(E.Record.EntityId); continue; }
        if (E.Record.EntityId == TEXT("mutable_0001")) { continue; } // absent = visual unload/remove
        FScenarioEntity Copy = E;
        if (Copy.Record.EntityId == TEXT("mutable_0002"))
        {
            Copy.Record.Revision = 2;
            Copy.MutableSpec.Revision = 2;
            Copy.MutableSpec.SizeCm = FVector(90, 70, 50);
            Copy.MutableSpec.BoundsExtentCm = Copy.MutableSpec.SizeCm * 0.5;
            Copy.Record.BoundsExtentCm = Copy.MutableSpec.BoundsExtentCm;
        }
        Next.Add(Copy);
    }
    TestTrue(TEXT("churn apply"), Harness.ApplyScenario(Next, Tombs, 13, Reason));
    for (int32 i = 0; i < 16; ++i) { Last = Harness.Step(0.02f, FVector::ZeroVector, 8); }
    TestTrue(TEXT("tombstoned static absent"), Harness.GetStaticBackend().IsTombstoned(TEXT("static_0001")) && Harness.GetStaticBackend().FindEntry(TEXT("static_0001")) == nullptr);
    TestTrue(TEXT("removed mutable absent"), Harness.GetMutableBackend().FindEntry(TEXT("mutable_0001")) == nullptr);
    TestEqual(TEXT("churn mutable active"), Harness.GetMutableBackend().GetActiveVisualCount(), 11);
    // No resurrection of tombstoned static id.
    TArray<FScenarioEntity> Resurrect = Next;
    FScenarioEntity Revived;
    Revived.bMutable = false;
    Revived.StaticSpec = Scenario[1].StaticSpec;
    Revived.Record = Scenario[1].Record;
    Resurrect.Add(Revived);
    TestFalse(TEXT("tombstone blocks resurrection in mixed harness"), Harness.ApplyScenario(Resurrect, TArray<FString>(), 14, Reason));
    // Teleport camera far; spatial evictions bounded per tick, entities still exist.
    for (int32 i = 0; i < 16; ++i) { Last = Harness.Step(0.02f, FVector(100000, 0, 0), 8); }
    TestEqual(TEXT("spatial evicted all residents under cap"), Last.SpatialResidents, 0);
    TestTrue(TEXT("spatial entities still exist after eviction"), Harness.GetSpatialPolicy().GetEntityCount() == Next.Num());
    TestTrue(TEXT("teleport counted"), Harness.GetSpatialPolicy().GetStats().Teleports >= 1);
    TestTrue(TEXT("eviction cap deferred work observed"), Harness.GetSpatialPolicy().GetStats().DeferredEvictionCap >= 1);

    Harness.Shutdown();
    TestEqual(TEXT("pressure shutdown removes all ARS actors"), CountIntegrationActors(World), BaselineActors);
    // Reinit after full shutdown works with fresh counters.
    TestTrue(TEXT("pressure reinit"), Harness.Initialize(World, Config, Reason));
    TArray<FScenarioEntity> Fresh;
    GenerateScenario(WorldId, 4, 2, Fresh);
    TestTrue(TEXT("fresh apply after reinit"), Harness.ApplyScenario(Fresh, TArray<FString>(), 1, Reason));
    Last = Harness.Step(0.02f, FVector::ZeroVector, 16);
    TestTrue(TEXT("fresh retry apply"), Harness.ApplyScenario(Fresh, TArray<FString>(), 2, Reason));
    for (int32 i = 0; i < 3; ++i) { Last = Harness.Step(0.02f, FVector::ZeroVector, 16); }
    TestTrue(TEXT("reinit fresh visuals"), Last.StaticActive == 4 && Last.MutableActive == 2);
    TestEqual(TEXT("reinit counters reset"), Harness.GetStaticBackend().GetCounter(TEXT("initializations")), 1);
    Harness.Shutdown();
    TestEqual(TEXT("final actor cleanup"), CountIntegrationActors(World), BaselineActors);
    World->DestroyWorld(false);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
