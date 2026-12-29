// WORLD-SIMULATION-NATIVE-1: narrow adapter / PROPOSED contract tests.
// No production call sites; store uses only OS temp root.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "WorldSimNative/WorldSimNativeAdapters.h"

#include <cmath>
#include <string>

namespace WsNativeAdapterTest
{
    using namespace WorldSimNative;

    class FFixedClock final : public IWsAbsoluteClockSource
    {
    public:
        double Now = 0.0;
        bool bValid = true;
        virtual bool TryNowSeconds(double& OutNowSeconds) const override
        {
            if (!bValid) return false;
            OutNowSeconds = Now;
            return true;
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeAdaptersContractTest,
    "Game.WorldSim.Adapters.DomainSeedClockAndMaterialization",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeAdaptersContractTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeAdapterTest;
    // Domain-separated seed: same base seed in different domains gives different seeds.
    TestTrue(TEXT("domain seeds differ"),
        WsAdapterDomainSeedU64("worldgen", 1337) != WsAdapterDomainSeedU64("economy", 1337));
    TestEqual(TEXT("domain seed deterministic"),
        WsAdapterDomainSeed32("worldgen", 1337), WsAdapterDomainSeed32("worldgen", 1337));

    // Entity ID stable, generation guard.
    FWsJson Key = FWsJson::MakeObject();
    Key.Set("name", FWsJson::MakeString("caravan_0"));
    FWsEntityIdentity Id{WsAdapterEntityId("worldsim/moving-object/v1", Key), 1};
    std::string Err;
    TestTrue(TEXT("identity valid"), WsAdapterValidateIdentity(Id, Err));
    const std::string Stable = Id.Id;
    TestTrue(TEXT("bump generation"), WsAdapterBumpGeneration(Id, Err));
    TestTrue(TEXT("id stable across generation"), Id.Id == Stable);
    TestEqual(TEXT("generation bumped"), static_cast<int32_t>(Id.Generation), 2);
    Id.Generation = 0;
    TestFalse(TEXT("generation 0 rejected"), WsAdapterValidateIdentity(Id, Err));

    // Approved materialization request; water shape unresolved is explicit.
    const FWsWorldgenResult Gen = WsWorldgenGenerate(1337);
    int32_t WaterIx = 0, WaterIy = 0, LandIx = 0, LandIy = 0;
    bool bFoundWater = false, bFoundLand = false;
    for (const auto& C : Gen.State.Find("chunks")->ArrayValue)
    {
        const auto& Coord = C.Find("coord")->ArrayValue;
        if (!bFoundWater && C.Find("biome")->StringValue == "water")
        {
            bFoundWater = true; WaterIx = static_cast<int32_t>(Coord[0].IntValue); WaterIy = static_cast<int32_t>(Coord[1].IntValue);
        }
        if (!bFoundLand && C.Find("biome")->StringValue == "grassland")
        {
            bFoundLand = true; LandIx = static_cast<int32_t>(Coord[0].IntValue); LandIy = static_cast<int32_t>(Coord[1].IntValue);
        }
    }
    TestTrue(TEXT("water and land chunks exist"), bFoundWater && bFoundLand);
    FWsMaterializationRequest Req;
    TestFalse(TEXT("unapproved request rejected"),
        WsAdapterBuildMaterializationRequest(Gen, LandIx, LandIy, "worldgen", false, false, Req, Err));
    TestTrue(TEXT("approved land request ok"),
        WsAdapterBuildMaterializationRequest(Gen, LandIx, LandIy, "worldgen", true, false, Req, Err));
    TestTrue(TEXT("error was cleared"), Err.empty());
    const FWsJson ReqJson = WsAdapterMaterializationRequestToJson(Req);
    TestTrue(TEXT("request carries approval"), ReqJson.Find("approved")->BoolValue);
    TestFalse(TEXT("water unresolved rejected"),
        WsAdapterBuildMaterializationRequest(Gen, WaterIx, WaterIy, "worldgen", true, false, Req, Err));
    TestTrue(TEXT("water error code"), Err == "water_shape_unresolved");
    TestTrue(TEXT("water approved with resolved shape"),
        WsAdapterBuildMaterializationRequest(Gen, WaterIx, WaterIy, "worldgen", true, true, Req, Err));

    // Clock cursor partitions [last, now] contiguously and rejects backwards time.
    FWsClockCursor Cursor;
    Cursor.RegionId = "R_A";
    FFixedClock Clock;
    Clock.Now = 100.0;
    std::vector<FWsClockInterval> Ivs;
    TestTrue(TEXT("cursor init"), WsAdapterAdvanceClock(Cursor, Clock, EWsSimMode::Active, Ivs, Err));
    TestTrue(TEXT("init emits no interval"), Ivs.empty());
    Clock.Now = 102.5;
    TestTrue(TEXT("advance active"), WsAdapterAdvanceClock(Cursor, Clock, EWsSimMode::Active, Ivs, Err));
    TestEqual(TEXT("one interval"), static_cast<int32_t>(Ivs.size()), 1);
    TestTrue(TEXT("interval bounds"), Ivs[0].T0 == 100.0 && Ivs[0].T1 == 102.5 && Ivs[0].Mode == EWsSimMode::Active);
    Clock.Now = 110.0;
    TestTrue(TEXT("advance remote"), WsAdapterAdvanceClock(Cursor, Clock, EWsSimMode::RemoteEvent, Ivs, Err));
    TestTrue(TEXT("second interval starts at previous end"), Ivs[0].T0 == 102.5 && Ivs[0].T1 == 110.0
        && Ivs[0].Mode == EWsSimMode::RemoteEvent);
    TestTrue(TEXT("cursor last 110"), Cursor.LastIntegratedS == 110.0);
    Clock.Now = 105.0;
    TestFalse(TEXT("backwards rejected"), WsAdapterAdvanceClock(Cursor, Clock, EWsSimMode::Active, Ivs, Err));
    Clock.bValid = false;
    TestFalse(TEXT("unavailable clock rejected"), WsAdapterAdvanceClock(Cursor, Clock, EWsSimMode::Active, Ivs, Err));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeAdaptersJournalHandoffTest,
    "Game.WorldSim.Adapters.ZoneDeltaFailClosedAndHandoffRollback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeAdaptersJournalHandoffTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeAdapterTest;
    // Zone delta: unknown schema and tampered tail fail closed without commit.
    FWsJson State = WsNewEventState();
    FWsJson P1 = FWsJson::MakeObject(); P1.Set("seconds", FWsJson::MakeDouble(5.0));
    FWsEventLog Log;
    FWsAppendResult Ar;
    Log.Append(WsMakeEvent("clock.advanced", P1, 5.0, "c1"), Ar);
    const FWsReplayResult Full = WsReplayFromGenesis(Log.GetEvents());
    FWsJson Snap2 = WsMakeSnapshot(Full.State, Full.HeadHash, Full.LastSeq, 2);
    FWsZoneStateDelta Good;
    Good.ZoneId = "zone_0"; Good.BaseRevision = Full.LastSeq; Good.Snapshot = Snap2; Good.Tail = {};
    const FWsZoneApplyResult GoodRes = WsAdapterValidateZoneDelta(Good);
    TestTrue(TEXT("valid delta accepted"), GoodRes.bOk && GoodRes.Revision == 1);
    FWsJson BadSchema = Snap2;
    BadSchema.Set("schema_version", FWsJson::MakeInt(99));
    FWsZoneStateDelta Unknown = Good;
    Unknown.Snapshot = BadSchema;
    const FWsZoneApplyResult BadRes = WsAdapterValidateZoneDelta(Unknown);
    TestTrue(TEXT("unknown schema fail closed"), !BadRes.bOk && BadRes.bUnknownSchema);
    FWsZoneStateDelta Tampered = Good;
    Tampered.Snapshot = Snap2;
    Tampered.Snapshot.Find("state")->Find("time_s")->DoubleValue = 999.0;
    TestFalse(TEXT("tampered snapshot rejected"), WsAdapterValidateZoneDelta(Tampered).bOk);

    // Commit over injected temp store and recover.
    const std::string Root = WsStoreMakeTestRoot();
    FWsTestStoreJournal Journal(Root);
    FWsZoneApplyResult Committed;
    std::string Err;
    TestTrue(TEXT("commit zone delta"), WsAdapterCommitZoneDelta(Good, Journal, Committed, Err));
    FWsJson Recovered;
    TestTrue(TEXT("recover envelope"), Journal.RecoverLatest(Recovered, Err));
    TestTrue(TEXT("recovered hash"), Recovered.Find("state_hash")->StringValue == Committed.StateHash);
    TestFalse(TEXT("production Saved path refused"),
        WsAdapterRejectProductionSavePath("C:/proj/Game/Saved/SaveGames/x", Err));

    // Handoff transaction: prepare snapshot, commit once, duplicate no-op, rollback.
    FWsJson World = WsRegionNewWorld();
    FWsHandoffTxn Txn;
    TestTrue(TEXT("prepare handoff"), WsAdapterPrepareHandoff(World, "R_A", "R_B", 2.5, 1, Txn, Err));
    const std::string Before = WsRegionSerializeState(World);
    TestTrue(TEXT("world unchanged before commit"), Before == WsRegionSerializeState(Txn.SnapshotBefore));
    TestTrue(TEXT("commit handoff"), WsAdapterCommitHandoff(World, Txn, Err));
    const std::string AfterCommit = WsRegionSerializeState(World);
    TestEqual(TEXT("one transfer"), static_cast<int32_t>(World.Find("transfers")->ArrayValue.size()), 1);
    TestTrue(TEXT("cargo conserved"), std::fabs(WsRegionTotalCargo(World) - 50.0) <= 1e-12);
    TestTrue(TEXT("duplicate commit no-op"), WsAdapterCommitHandoff(World, Txn, Err));
    TestEqual(TEXT("still one transfer"), static_cast<int32_t>(World.Find("transfers")->ArrayValue.size()), 1);
    TestTrue(TEXT("duplicate leaves state identical"), AfterCommit == WsRegionSerializeState(World));
    TestTrue(TEXT("rollback restores snapshot"), WsAdapterRollbackHandoff(World, Txn, Err));
    TestTrue(TEXT("rolled back equals before"), Before == WsRegionSerializeState(World));
    FWsHandoffTxn Bad;
    TestFalse(TEXT("generation 0 refused"), WsAdapterPrepareHandoff(World, "R_A", "R_B", 2.5, 0, Bad, Err));
    Journal.Cleanup();
    return true;
}

#endif
