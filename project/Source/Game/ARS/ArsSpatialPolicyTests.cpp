// ARS-04 native scoped automation tests (DEFAULT OFF policy, no world/GPU needed).
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ARS/ArsSpatialPolicy.h"

namespace ArsSpatialTests
{
    using namespace ArsSpatial;

    static FEntity MakeSpatialEntity(const FString& Id, const FVector& Location, bool bProtected = false)
    {
        FEntity E;
        E.EntityId = Id;
        E.Location = Location;
        E.RadiusCm = 0.0f;
        E.Generation = 1;
        E.Revision = 1;
        E.bProtected = bProtected;
        return E;
    }

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsSpatialHysteresisTest,
    "Game.ARS.Spatial.HysteresisAndDwell",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsSpatialHysteresisTest::RunTest(const FString& Parameters)
{
    using namespace ArsSpatial;
    using namespace ArsSpatialTests;
    FCaps Caps;
    Caps.CellSizeCm = 10000.0f; Caps.NearCm = 1000.0f; Caps.MidCm = 3000.0f; Caps.FarCm = 6000.0f;
    Caps.HysteresisRatio = 1.2f; Caps.DwellSeconds = 0.25f; Caps.TeleportThresholdCm = 5000.0f;
    Caps.MaxEntities = 64; Caps.MaxCells = 512; Caps.MaxCandidatesPerTick = 64; Caps.MaxTransitionsPerTick = 16;
    Caps.MaxEvictionsPerTick = 8; Caps.MaxProtectedEntities = 8; Caps.NearBudget = 8; Caps.MidBudget = 8; Caps.FarBudget = 8;
    FArsSpatialPolicy Policy;
    FString Error;
    TestTrue(TEXT("init"), Policy.Initialize(Caps, Error));
    TArray<FResidencyEvent> Events;
    TestTrue(TEXT("upsert"), Policy.UpsertEntity(MakeSpatialEntity(TEXT("e1"), FVector(0, 0, 0)), Error));
    TestTrue(TEXT("tick 1"), Policy.Tick(FVector(0, 0, 0), 0.10f, Events));
    TestEqual(TEXT("no event before dwell 1"), Events.Num(), 0);
    TestTrue(TEXT("tick 2"), Policy.Tick(FVector(0, 0, 0), 0.10f, Events));
    TestEqual(TEXT("no event before dwell 2"), Events.Num(), 0);
    TestTrue(TEXT("tick 3"), Policy.Tick(FVector(0, 0, 0), 0.10f, Events));
    TestEqual(TEXT("enter after dwell"), Events.Num(), 1);
    if (Events.Num() == 1)
    {
        TestTrue(TEXT("enter event fields"), Events[0].Type == EEventType::EnterTier && Events[0].NewTier == ETier::Near
            && Events[0].EntityId == TEXT("e1"));
    }
    TestEqual(TEXT("near resident count"), Policy.GetResidentCount(ETier::Near), 1);

    // Outward hysteresis: 1100 > NearCm but <= NearCm*1.2 -> stays Near.
    TestTrue(TEXT("hysteresis tick"), Policy.Tick(FVector(1100, 0, 0), 1.0f, Events));
    TestEqual(TEXT("hysteresis keeps near"), Events.Num(), 0);
    TestEqual(TEXT("still near"), Policy.GetResidentCount(ETier::Near), 1);

    // Beyond exit boundary: 1300 -> Mid after dwell.
    TestTrue(TEXT("to mid tick 1"), Policy.Tick(FVector(1300, 0, 0), 0.10f, Events));
    TestEqual(TEXT("to mid no event before dwell"), Events.Num(), 0);
    TestTrue(TEXT("to mid tick 2"), Policy.Tick(FVector(1300, 0, 0), 0.20f, Events));
    TestEqual(TEXT("to mid event"), Events.Num(), 1);
    if (Events.Num() == 1)
    {
        TestTrue(TEXT("mid change"), Events[0].Type == EEventType::ChangeTier && Events[0].OldTier == ETier::Near && Events[0].NewTier == ETier::Mid);
    }
    // Inward promotion has no hysteresis multiplier but needs dwell.
    TestTrue(TEXT("promote tick"), Policy.Tick(FVector(0, 0, 0), 0.30f, Events));
    TestEqual(TEXT("promote event"), Events.Num(), 1);
    if (Events.Num() == 1)
    {
        TestTrue(TEXT("promote near"), Events[0].Type == EEventType::ChangeTier && Events[0].NewTier == ETier::Near);
    }
    // Far boundary hysteresis: exit only beyond Far * ratio (6000 * 1.2 = 7200).
    TestTrue(TEXT("to far tick"), Policy.Tick(FVector(5000, 0, 0), 0.30f, Events));
    TestEqual(TEXT("near to far event"), Events.Num(), 1);
    if (Events.Num() == 1) { TestTrue(TEXT("far change"), Events[0].NewTier == ETier::Far); }
    TestTrue(TEXT("far hysteresis holds tick"), Policy.Tick(FVector(6500, 0, 0), 0.30f, Events));
    TestEqual(TEXT("far exit hysteresis keeps resident"), Events.Num(), 0);
    TestEqual(TEXT("far resident count"), Policy.GetResidentCount(ETier::Far), 1);
    TestTrue(TEXT("far beyond ratio tick"), Policy.Tick(FVector(7500, 0, 0), 0.30f, Events));
    TestEqual(TEXT("evict event after far ratio"), Events.Num(), 1);
    if (Events.Num() == 1)
    {
        TestTrue(TEXT("evict visual"), Events[0].Type == EEventType::EvictVisual && Events[0].NewTier == ETier::None);
    }
    TestEqual(TEXT("no far resident"), Policy.GetResidentCount(ETier::Far), 0);

    // Teleport resets dwell (first post-teleport tick cannot evict/enter due to old accumulator).
    TestTrue(TEXT("reenter tick"), Policy.Tick(FVector(0, 0, 0), 0.30f, Events));
    TestEqual(TEXT("reentered"), Events.Num(), 1);
    const int64 TeleportsBefore = Policy.GetStats().Teleports;
    TestTrue(TEXT("teleport tick 1"), Policy.Tick(FVector(30000, 0, 0), 0.10f, Events));
    TestTrue(TEXT("teleport counted"), Policy.GetStats().Teleports == TeleportsBefore + 1);
    TestEqual(TEXT("teleport resets dwell"), Events.Num(), 0);
    TestTrue(TEXT("teleport tick 2"), Policy.Tick(FVector(30000, 0, 0), 0.20f, Events));
    // Far*ratio=7200, camera 30000 -> None; pending needs 0.25 after reset -> 0.1+0.2=0.3 -> evict.
    TestEqual(TEXT("teleport evicts after dwell"), Events.Num(), 1);
    Policy.Shutdown();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsSpatialBoundedQueryTest,
    "Game.ARS.Spatial.BoundedLocalQueryAndTeleport",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsSpatialBoundedQueryTest::RunTest(const FString& Parameters)
{
    using namespace ArsSpatial;
    using namespace ArsSpatialTests;
    FCaps Caps;
    Caps.CellSizeCm = 4096.0f; Caps.NearCm = 2000.0f; Caps.MidCm = 5000.0f; Caps.FarCm = 8000.0f;
    Caps.HysteresisRatio = 1.15f; Caps.DwellSeconds = 0.0f; Caps.TeleportThresholdCm = 20000.0f;
    Caps.MaxEntities = 32768; Caps.MaxCells = 8192; Caps.MaxCandidatesPerTick = 512; Caps.MaxTransitionsPerTick = 512;
    Caps.MaxEvictionsPerTick = 512; Caps.MaxProtectedEntities = 256; Caps.NearBudget = 512; Caps.MidBudget = 512; Caps.FarBudget = 512;
    FArsSpatialPolicy Policy;
    FString Error;
    TestTrue(TEXT("init"), Policy.Initialize(Caps, Error));
    bool bAllInserted = true;
    for (int32 i = 0; i < 20000; ++i)
    {
        const int32 Gx = i % 200;
        const int32 Gy = i / 200;
        const FString Id = FString::Printf(TEXT("grid_%05d"), i);
        if (!Policy.UpsertEntity(MakeSpatialEntity(Id, FVector(Gx * 2000.0f, Gy * 2000.0f, 0.0f)), Error))
        {
            bAllInserted = false;
            break;
        }
    }
    TestTrue(TEXT("upsert grid"), bAllInserted);
    TestEqual(TEXT("20k entities indexed"), Policy.GetEntityCount(), 20000);
    TestTrue(TEXT("indexed cells bounded"), Policy.GetCellCount() > 0 && Policy.GetCellCount() <= 20000);
    // Duplicate update must not add entity.
    TestTrue(TEXT("duplicate upsert updates"), Policy.UpsertEntity(MakeSpatialEntity(TEXT("grid_00000"), FVector(10, 10, 0)), Error));
    TestEqual(TEXT("entity count stable after update"), Policy.GetEntityCount(), 20000);

    TArray<FResidencyEvent> Events;
    TestTrue(TEXT("local tick"), Policy.Tick(FVector(0, 0, 0), 0.016f, Events));
    const FStats& S = Policy.GetStats();
    TestTrue(TEXT("bounded candidates"), S.CandidatesVisited <= Caps.MaxCandidatesPerTick);
    TestTrue(TEXT("bounded cells"), S.VisitedCells <= 343); // range ceil(8000*1.15/4096)=3 -> 7^3
    TestTrue(TEXT("did not scan all world"), S.CandidatesVisited < 5000);
    TestEqual(TEXT("no teleports yet"), S.Teleports, static_cast<int64>(0));

    // Teleport to remote grid area increments teleport counter and stays bounded.
    TestTrue(TEXT("teleport tick"), Policy.Tick(FVector(300000, 0, 0), 0.016f, Events));
    TestTrue(TEXT("teleport counted"), Policy.GetStats().Teleports == 1);
    TestTrue(TEXT("teleport candidates bounded"), Policy.GetStats().CandidatesVisited <= Caps.MaxCandidatesPerTick);
    TestTrue(TEXT("events bounded by transitions cap"), Events.Num() <= Caps.MaxTransitionsPerTick);

    // Remove entity drops cell/index/resident bookkeeping; ResetResidency emits deterministic evictions only.
    const int32 BeforeRemove = Policy.GetEntityCount();
    TestTrue(TEXT("remove one"), Policy.RemoveEntity(TEXT("grid_00001"), Error));
    TestEqual(TEXT("entity count decremented"), Policy.GetEntityCount(), BeforeRemove - 1);
    const int32 ResidentsBeforeReset = Policy.GetResidentCount(ETier::Near) + Policy.GetResidentCount(ETier::Mid) + Policy.GetResidentCount(ETier::Far);
    TArray<FResidencyEvent> ResetEvents;
    Policy.ResetResidency(ResetEvents);
    TestTrue(TEXT("reset residency emits evictions for all residents"), ResidentsBeforeReset > 0 && ResetEvents.Num() == ResidentsBeforeReset);
    bool bSorted = true;
    for (int32 i = 1; i < ResetEvents.Num(); ++i)
    {
        if (ResetEvents[i - 1].EntityId > ResetEvents[i].EntityId) { bSorted = false; }
        if (ResetEvents[i].Type != EEventType::EvictVisual || ResetEvents[i].NewTier != ETier::None) { bSorted = false; }
    }
    TestTrue(TEXT("reset residency deterministic sorted evictions"), bSorted);
    TestEqual(TEXT("reset residency clears counts"), Policy.GetResidentCount(ETier::Near) + Policy.GetResidentCount(ETier::Mid) + Policy.GetResidentCount(ETier::Far), 0);
    TestEqual(TEXT("reset residency keeps entities"), Policy.GetEntityCount(), BeforeRemove - 1);
    Policy.Shutdown();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsSpatialProtectedBudgetTest,
    "Game.ARS.Spatial.ProtectedBudgetAndChurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsSpatialProtectedBudgetTest::RunTest(const FString& Parameters)
{
    using namespace ArsSpatial;
    using namespace ArsSpatialTests;
    FCaps Caps;
    Caps.CellSizeCm = 4096.0f; Caps.NearCm = 3000.0f; Caps.MidCm = 9000.0f; Caps.FarCm = 16000.0f;
    Caps.HysteresisRatio = 1.15f; Caps.DwellSeconds = 0.0f; Caps.TeleportThresholdCm = 20000.0f;
    Caps.MaxEntities = 1024; Caps.MaxCells = 2048; Caps.MaxCandidatesPerTick = 256; Caps.MaxTransitionsPerTick = 2;
    Caps.MaxEvictionsPerTick = 1; Caps.MaxProtectedEntities = 16; Caps.NearBudget = 1; Caps.MidBudget = 1; Caps.FarBudget = 1;
    FArsSpatialPolicy Policy;
    FString Error;
    TestTrue(TEXT("init"), Policy.Initialize(Caps, Error));
    TestTrue(TEXT("protected near"), Policy.UpsertEntity(MakeSpatialEntity(TEXT("prot_a"), FVector(10, 0, 0), true), Error));
    TestTrue(TEXT("optional near"), Policy.UpsertEntity(MakeSpatialEntity(TEXT("opt_b"), FVector(20, 0, 0), false), Error));
    TArray<FResidencyEvent> Events;
    TestTrue(TEXT("tick1"), Policy.Tick(FVector(0, 0, 0), 0.016f, Events));
    TestTrue(TEXT("transitions capped"), Events.Num() >= 1 && Events.Num() <= Caps.MaxTransitionsPerTick);
    TestTrue(TEXT("protected first"), Events.Num() >= 1 && Events[0].EntityId == TEXT("prot_a"));
    TestEqual(TEXT("near protected resident"), Policy.GetResidentCount(ETier::Near), 1);
    const FEntity* Prot = Policy.FindEntity(TEXT("prot_a"));
    const FEntity* Opt = Policy.FindEntity(TEXT("opt_b"));
    TestTrue(TEXT("protected near admitted"), Prot && Prot->CurrentTier == ETier::Near);
    TestTrue(TEXT("optional deferred by budget"), Opt && Opt->CurrentTier == ETier::None);
    TestTrue(TEXT("deferred optional counted"), Policy.GetStats().DeferredOptional >= 1);

    // Protected over budget is admitted explicitly with protected_unsatisfied diagnostic.
    TestTrue(TEXT("second protected"), Policy.UpsertEntity(MakeSpatialEntity(TEXT("prot_c"), FVector(30, 0, 0), true), Error));
    TestTrue(TEXT("tick2"), Policy.Tick(FVector(0, 0, 0), 0.016f, Events));
    const FEntity* ProtC = Policy.FindEntity(TEXT("prot_c"));
    TestTrue(TEXT("protected over budget admitted"), ProtC && ProtC->CurrentTier == ETier::Near);
    TestTrue(TEXT("protected over budget diagnostic"), Policy.GetStats().ProtectedUnsatisfied >= 1);

    // Transition cap bounds events per tick; drains over next ticks.
    TestTrue(TEXT("opt far"), Policy.UpsertEntity(MakeSpatialEntity(TEXT("opt_far"), FVector(12000, 0, 0), false), Error));
    TestTrue(TEXT("tick3"), Policy.Tick(FVector(0, 0, 0), 0.016f, Events));
    TestTrue(TEXT("transition cap respected"), Events.Num() <= Caps.MaxTransitionsPerTick);

    // Eviction cap: move camera far away; at most one eviction per tick while dwell=0.
    int32 EvictEvents = 0;
    for (int32 Step = 0; Step < 8; ++Step)
    {
        TestTrue(TEXT("evict tick"), Policy.Tick(FVector(100000, 0, 0), 0.016f, Events));
        int32 EvictionsThisTick = 0;
        for (const FResidencyEvent& E : Events)
        {
            if (E.Type == EEventType::EvictVisual) { ++EvictionsThisTick; }
        }
        TestTrue(TEXT("eviction cap per tick"), EvictionsThisTick <= Caps.MaxEvictionsPerTick);
        EvictEvents += EvictionsThisTick;
    }
    TestTrue(TEXT("eviction cap deferred work observed"), EvictEvents >= 1 && Policy.GetStats().DeferredEvictionCap >= 1);
    TestEqual(TEXT("all residents evicted after drain"), Policy.GetResidentCount(ETier::Near) + Policy.GetResidentCount(ETier::Mid) + Policy.GetResidentCount(ETier::Far), 0);

    // Churn: repeated updates/removes keep entity/cell counts consistent.
    Policy.Shutdown();
    FCaps ChurnCaps = Caps;
    ChurnCaps.MaxTransitionsPerTick = 64; ChurnCaps.MaxEvictionsPerTick = 64; ChurnCaps.NearBudget = 64; ChurnCaps.MidBudget = 64; ChurnCaps.FarBudget = 64;
    TestTrue(TEXT("churn reinit"), Policy.Initialize(ChurnCaps, Error));
    for (int32 i = 0; i < 100; ++i)
    {
        TestTrue(TEXT("churn add"), Policy.UpsertEntity(MakeSpatialEntity(FString::Printf(TEXT("c_%03d"), i), FVector(i * 100.0f, 0, 0)), Error));
    }
    for (int32 Cycle = 0; Cycle < 20; ++Cycle)
    {
        for (int32 i = 0; i < 100; i += 5)
        {
            Policy.UpsertEntity(MakeSpatialEntity(FString::Printf(TEXT("c_%03d"), i), FVector(i * 100.0f + Cycle, Cycle, 0)), Error);
        }
        Policy.Tick(FVector(Cycle * 100.0f, 0, 0), 0.016f, Events);
        TestTrue(TEXT("churn entity count stable"), Policy.GetEntityCount() == 100);
        const int32 Residents = Policy.GetResidentCount(ETier::Near) + Policy.GetResidentCount(ETier::Mid) + Policy.GetResidentCount(ETier::Far);
        TestTrue(TEXT("churn residents within budgets"), Residents <= ChurnCaps.NearBudget + ChurnCaps.MidBudget + ChurnCaps.FarBudget);
        TestTrue(TEXT("churn events within transition cap"), Events.Num() <= ChurnCaps.MaxTransitionsPerTick);
    }
    Policy.Shutdown();

    // Protected-cap failure and cell-cap failure must be fail-closed without corrupting the index.
    {
        FCaps CapCaps;
        CapCaps.MaxProtectedEntities = 1; CapCaps.MaxEntities = 16; CapCaps.MaxCells = 1024;
        CapCaps.NearCm = 3000.0f; CapCaps.MidCm = 9000.0f; CapCaps.FarCm = 16000.0f; CapCaps.DwellSeconds = 0.0f;
        CapCaps.NearBudget = 8; CapCaps.MidBudget = 8; CapCaps.FarBudget = 8; CapCaps.MaxCandidatesPerTick = 32;
        CapCaps.MaxTransitionsPerTick = 16; CapCaps.MaxEvictionsPerTick = 8; CapCaps.CellSizeCm = 4096.0f;
        FArsSpatialPolicy CapPolicy;
        TestTrue(TEXT("cap policy init"), CapPolicy.Initialize(CapCaps, Error));
        TestTrue(TEXT("prot a"), CapPolicy.UpsertEntity(MakeSpatialEntity(TEXT("a"), FVector(10, 0, 0), true), Error));
        TestTrue(TEXT("opt b"), CapPolicy.UpsertEntity(MakeSpatialEntity(TEXT("b"), FVector(5000, 0, 0), false), Error));
        FEntity BAsProtected = MakeSpatialEntity(TEXT("b"), FVector(5000, 0, 0), true);
        TestFalse(TEXT("protected cap update rejected"), CapPolicy.UpsertEntity(BAsProtected, Error));
        TestEqual(TEXT("protected cap failure reason"), Error, FString(TEXT("PROTECTED_CAP_EXCEEDED")));
        TestTrue(TEXT("b remains indexed with old protection"), CapPolicy.FindEntity(TEXT("b")) != nullptr && !CapPolicy.FindEntity(TEXT("b"))->bProtected
            && CapPolicy.FindEntity(TEXT("b"))->Location.Equals(FVector(5000, 0, 0), 0.01));
        TArray<FResidencyEvent> CapEvents;
        TestTrue(TEXT("cap tick"), CapPolicy.Tick(FVector(0, 0, 0), 0.016f, CapEvents));
        TestTrue(TEXT("b still reachable in cell query after failed update"), CapPolicy.FindEntity(TEXT("b")) && CapPolicy.FindEntity(TEXT("b"))->CurrentTier != ETier::None);
        CapPolicy.Shutdown();

        FCaps CellCaps = CapCaps;
        CellCaps.CellSizeCm = 1000.0f; CellCaps.MaxCells = 2;
        FArsSpatialPolicy CellPolicy;
        TestTrue(TEXT("cell policy init"), CellPolicy.Initialize(CellCaps, Error));
        TestTrue(TEXT("cell c1"), CellPolicy.UpsertEntity(MakeSpatialEntity(TEXT("c1"), FVector(100, 0, 0), false), Error));
        TestTrue(TEXT("cell c2"), CellPolicy.UpsertEntity(MakeSpatialEntity(TEXT("c2"), FVector(1100, 0, 0), false), Error));
        TestFalse(TEXT("new third cell rejected"), CellPolicy.UpsertEntity(MakeSpatialEntity(TEXT("c3"), FVector(2100, 0, 0), false), Error));
        TestEqual(TEXT("cell cap reason"), Error, FString(TEXT("CELL_CAP_EXCEEDED")));
        TestEqual(TEXT("cell count capped"), CellPolicy.GetCellCount(), 2);
        TestTrue(TEXT("rejected entity absent"), CellPolicy.FindEntity(TEXT("c3")) == nullptr);
        TestTrue(TEXT("moving last occupant frees old cell"), CellPolicy.UpsertEntity(MakeSpatialEntity(TEXT("c1"), FVector(3100, 0, 0), false), Error));
        TestEqual(TEXT("cell count stays capped"), CellPolicy.GetCellCount(), 2);
        TestTrue(TEXT("updated c1 reachable"), CellPolicy.FindEntity(TEXT("c1")) && CellPolicy.FindEntity(TEXT("c1"))->Location.Equals(FVector(3100, 0, 0), 0.01));
        CellPolicy.Shutdown();
    }
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
