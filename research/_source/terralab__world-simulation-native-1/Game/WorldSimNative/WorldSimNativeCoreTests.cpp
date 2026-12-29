// WORLD-SIMULATION-NATIVE-1: unit automation tests for canonical hashing,
// deterministic worldgen, event journal/snapshot/migration and region crossing.
// STATIC_CHECK_ONLY: tests are source-only in this gate and have not been built/run.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "WorldSimNative/WorldSimNativeCrypto.h"
#include "WorldSimNative/WorldSimNativeEvents.h"
#include "WorldSimNative/WorldSimNativeJson.h"
#include "WorldSimNative/WorldSimNativeRegion.h"
#include "WorldSimNative/WorldSimNativeWorldgen.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace WsNativeCoreTest
{
    FString WsT(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }

    void AppendBuildLog(WorldSimNative::FWsEventLog& Log)
    {
        using namespace WorldSimNative;
        FWsJson P1 = FWsJson::MakeObject();
        P1.Set("id", FWsJson::MakeString("ent_a")); P1.Set("x_m", FWsJson::MakeDouble(-5.0));
        P1.Set("region", FWsJson::MakeString("R_A"));
        FWsJson P2 = FWsJson::MakeObject();
        P2.Set("id", FWsJson::MakeString("ent_b")); P2.Set("x_m", FWsJson::MakeDouble(5.0));
        P2.Set("region", FWsJson::MakeString("R_B"));
        FWsJson P3 = FWsJson::MakeObject();
        P3.Set("material", FWsJson::MakeString("grain")); P3.Set("from", FWsJson::MakeString("src"));
        P3.Set("to", FWsJson::MakeString("dst")); P3.Set("amount_kg", FWsJson::MakeDouble(12.5));
        FWsJson P4 = FWsJson::MakeObject();
        P4.Set("id", FWsJson::MakeString("ent_a")); P4.Set("x_m", FWsJson::MakeDouble(1.0));
        P4.Set("region", FWsJson::MakeString("R_B"));
        FWsJson P5 = FWsJson::MakeObject();
        P5.Set("seconds", FWsJson::MakeDouble(30.0));
        FWsAppendResult R;
        Log.Append(WsMakeEvent("entity.created", P1, 0.0, "create-a"), R);
        Log.Append(WsMakeEvent("entity.created", P2, 0.0, "create-b"), R);
        Log.Append(WsMakeEvent("stock.transferred", P3, 10.0, "move-1"), R);
        Log.Append(WsMakeEvent("entity.moved", P4, 20.0, "move-a"), R);
        Log.Append(WsMakeEvent("clock.advanced", P5, 30.0, "clock-1"), R);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeCanonicalVectorsTest,
    "Game.WorldSim.Canonical.GoldenVectorsAndHashes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeCanonicalVectorsTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeCoreTest;
    TestEqual(TEXT("sha256 abc"), WsT(WsCryptoSha256Hex("abc")),
        WsT("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    TestEqual(TEXT("blake2b16 empty"), WsT(WsCryptoBlake2bHex("", 16)), WsT("cae66941d9efbd404e4d88758ea67670"));
    TestEqual(TEXT("blake2b8 empty"), WsT(WsCryptoBlake2bHex("", 8)), WsT("e4a6a0577479b2b4"));
    TestEqual(TEXT("blake2b8 abc"), WsT(WsCryptoBlake2bHex("abc", 8)), WsT("d8bb14d833d59559"));
    TestEqual(TEXT("blake2b16 abc"), WsT(WsCryptoBlake2bHex("abc", 16)), WsT("cf4ab791c62b8d2b2109c90275287816"));

    struct FCase { const char* Raw; const char* Canon; const char* Hash; };
    const FCase Cases[3] = {
        {"{\"b\": 1.0, \"a\": [true, null, -0.0, 1e-05, 1e+16, 0.1, 1234567.0], \"z\": {\"k\": \"ascii\"}}",
         "{\"a\":[true,null,0.0,1e-05,1e+16,0.1,1234567.0],\"b\":1.0,\"z\":{\"k\":\"ascii\"}}",
         "45c6419ebe99091036fa5db6019854f7"},
        {"{\"time_s\": 2.5, \"x\": -0.0, \"y\": 1e-05, \"big\": 1e+16, \"frac\": 0.3333333333333333, \"n\": 1234567890123456.0, \"neg\": -1.23456e-05, \"zero\": 0.0, \"one\": 1.0, \"int\": 7}",
         "{\"big\":1e+16,\"frac\":0.3333333333333333,\"int\":7,\"n\":1234567890123456.0,\"neg\":-1.23456e-05,\"one\":1.0,\"time_s\":2.5,\"x\":0.0,\"y\":1e-05,\"zero\":0.0}",
         "634d329f309f1287cef2d6909d2a916b"},
        {"{\"nested\": {\"z\": [0.000123456, 99999999999999.0, 1e-05, 1e+16]}}",
         "{\"nested\":{\"z\":[0.000123456,99999999999999.0,1e-05,1e+16]}}",
         "a4132e73dfe1a33ee16c6944e6798124"},
    };
    for (const FCase& C : Cases)
    {
        FWsJson Parsed;
        std::string Err;
        TestTrue(TEXT("parse raw"), WsParseJsonStrict(C.Raw, Parsed, Err));
        std::string Canon;
        TestTrue(TEXT("canonicalize"), WsCanonicalJson(Parsed, Canon, Err));
        TestEqual(TEXT("canonical text"), WsT(Canon), WsT(C.Canon));
        TestEqual(TEXT("state hash"), WsT(WsStateHash(Parsed)), WsT(C.Hash));
    }
    FWsJson Bad = FWsJson::MakeObject();
    Bad.Set("x", FWsJson::MakeDouble(std::nan("")));
    std::string Out, Err;
    TestFalse(TEXT("non-finite rejected"), WsCanonicalJson(Bad, Out, Err));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeWorldgenDeterminismTest,
    "Game.WorldSim.Worldgen.DeterminismAndSeedSensitivity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeWorldgenDeterminismTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const FWsWorldgenResult A = WsWorldgenGenerate(1337);
    const FWsWorldgenResult B = WsWorldgenGenerate(1337);
    TestTrue(TEXT("generate ok"), A.bOk && B.bOk);
    TestEqual(TEXT("same hash"), WsT(A.StateHash), WsT(B.StateHash));
    TestTrue(TEXT("same state"), WsJsonEqual(A.State, B.State));
    TestTrue(TEXT("chunks > 700"), A.Chunks > 700);
    TestTrue(TEXT("settlements > 0"), A.Settlements > 0);
    TestEqual(TEXT("seed 1337 hash"), WsT(A.StateHash), WsT("35bd6ea1007e25926b9123a821ddc8f5"));
    TestEqual(TEXT("seed 1337 chunks"), A.Chunks, 848);
    TestEqual(TEXT("seed 1337 settlements"), A.Settlements, 8);
    TestEqual(TEXT("seed 1337 history"), A.HistoryEvents, 40);
    const std::pair<int32_t, const char*> Expected[4] = {
        {1337, "35bd6ea1007e25926b9123a821ddc8f5"},
        {2024, "a36cc25362912bef28b6a387a2c63b7e"},
        {77, "5c1abfbff9d7f1d6d9d8d90a1088f355"},
        {99991, "2382ddcc5a1ff5ea4692fcbedf2e5929"},
    };
    std::set<std::string> Hashes;
    for (const auto& E : Expected)
    {
        const FWsWorldgenResult G = WsWorldgenGenerate(E.first);
        TestEqual(TEXT("seed hash"), WsT(G.StateHash), WsT(E.second));
        Hashes.insert(G.StateHash);
    }
    TestEqual(TEXT("4 distinct seed hashes"), static_cast<int32_t>(Hashes.size()), 4);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeWorldgenOrderTest,
    "Game.WorldSim.Worldgen.OrderIndependence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeWorldgenOrderTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const std::string Base = WsWorldgenGenerate(1337).StateHash;
    const auto Coords = WsWorldgenAllDiscCoords();
    std::vector<std::pair<int32_t, int32_t>> Reversed(Coords.rbegin(), Coords.rend());
    std::vector<std::pair<int32_t, int32_t>> Rotated = Coords;
    std::rotate(Rotated.begin(), Rotated.begin() + 137, Rotated.end());
    std::vector<std::pair<int32_t, int32_t>> Evens, Odds, Interleaved;
    for (size_t i = 0; i < Coords.size(); ++i) (i % 2 == 0 ? Evens : Odds).push_back(Coords[i]);
    Interleaved.insert(Interleaved.end(), Odds.rbegin(), Odds.rend());
    Interleaved.insert(Interleaved.end(), Evens.begin(), Evens.end());
    for (const auto* Order : {&Reversed, &Rotated, &Interleaved})
    {
        const FWsWorldgenResult G = WsWorldgenGenerate(1337, Order);
        TestTrue(TEXT("permutation accepted"), G.bOk);
        TestEqual(TEXT("order independent hash"), WsT(G.StateHash), WsT(Base));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeWorldgenResolutionTest,
    "Game.WorldSim.Worldgen.ResolutionIndependence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeWorldgenResolutionTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const int32_t Resolutions[4] = {256, 128, 64, 32};
    const char* Hashes[4] = {
        "59b24a3b0b6929a9962d6c3044eea0f5", "3a2e9b5e60cbee6077ff531c12f70250",
        "7dfe43f7388c5ab0dd511ab82130fcd5", "3a3fdc437e04259190047d1423f0b69e"};
    const int32_t Counts[4] = {13, 49, 197, 797};
    FWsWorldgenSampleResult Fine;
    for (int32_t i = 0; i < 4; ++i)
    {
        const FWsWorldgenSampleResult S = WsWorldgenSampleHeightPoints(1337, static_cast<double>(Resolutions[i]));
        TestTrue(TEXT("sample ok"), S.bOk);
        TestEqual(TEXT("resolution hash"), WsT(S.Hash), WsT(Hashes[i]));
        TestEqual(TEXT("resolution point count"), S.PointCount, Counts[i]);
        if (i == 3) Fine = S;
        for (const auto& P : S.Document.Find("points")->ArrayValue)
        {
            bool bFound = false;
            for (const auto& Q : Fine.Document.Find("points")->ArrayValue)
            {
                if (P.Find("x_m")->DoubleValue == Q.Find("x_m")->DoubleValue
                    && P.Find("y_m")->DoubleValue == Q.Find("y_m")->DoubleValue)
                {
                    bFound = true;
                    TestTrue(TEXT("height identical across resolutions"),
                        P.Find("height_m")->DoubleValue == Q.Find("height_m")->DoubleValue);
                    break;
                }
            }
            TestTrue(TEXT("common point present in fine grid"), bFound);
        }
    }
    const FWsWorldgenSampleResult Bad = WsWorldgenSampleHeightPoints(1337, 0.0);
    TestFalse(TEXT("zero resolution rejected"), Bad.bOk);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeWorldgenNegativeTest,
    "Game.WorldSim.Worldgen.NegativeOrderRejected",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeWorldgenNegativeTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const auto Coords = WsWorldgenAllDiscCoords();
    std::vector<std::pair<int32_t, int32_t>> Short(Coords.begin(), Coords.end() - 1);
    TestFalse(TEXT("missing coord rejected"), WsWorldgenGenerate(1337, &Short).bOk);
    std::vector<std::pair<int32_t, int32_t>> Extra = Coords;
    Extra.emplace_back(999, 999);
    TestFalse(TEXT("extra coord rejected"), WsWorldgenGenerate(1337, &Extra).bOk);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEventsSnapshotReplayTest,
    "Game.WorldSim.Events.SnapshotTailReplay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEventsSnapshotReplayTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeCoreTest;
    FWsEventLog Log;
    AppendBuildLog(Log);
    TestEqual(TEXT("head hash"), WsT(Log.GetHeadHash()),
        WsT("0df1582dfd5112bb0d5bd507d2fb1257ea34501f76e2cfbb30e807f3a7bb79e7"));
    const FWsReplayResult Full = WsReplayFromGenesis(Log.GetEvents());
    TestTrue(TEXT("full replay ok"), Full.Error == EWsEventError::None);
    TestEqual(TEXT("full replay hash"), WsT(Full.StateHash), WsT("2a09b5f89f5689456e42ddf3e3091779"));
    FWsJson State = WsNewEventState();
    FWsJson KState;
    for (size_t i = 0; i < Log.GetEvents().size(); ++i)
    {
        EWsEventError E; std::string M;
        WsApplyEvent(State, Log.GetEvents()[i], E, M);
        if (i == 1) KState = State;
    }
    const FWsJson Snap = WsMakeSnapshot(KState, Log.GetEvents()[1].Find("event_hash")->StringValue, 2);
    const FWsReplayResult Resumed = WsReplayFromSnapshot(Snap, Log.TailAfter(2));
    TestTrue(TEXT("resumed ok"), Resumed.Error == EWsEventError::None);
    TestEqual(TEXT("resumed hash equals full"), WsT(Resumed.StateHash), WsT(Full.StateHash));
    TestEqual(TEXT("resumed head equals log head"), WsT(Resumed.HeadHash), WsT(Log.GetHeadHash()));
    TestEqual(TEXT("resumed last_seq"), Resumed.LastSeq, static_cast<int64_t>(5));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEventsDuplicateTest,
    "Game.WorldSim.Events.DuplicateIdempotent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEventsDuplicateTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeCoreTest;
    FWsEventLog Log;
    AppendBuildLog(Log);
    const size_t Before = Log.GetEvents().size();
    FWsJson P = FWsJson::MakeObject();
    P.Set("material", FWsJson::MakeString("grain")); P.Set("from", FWsJson::MakeString("src"));
    P.Set("to", FWsJson::MakeString("dst")); P.Set("amount_kg", FWsJson::MakeDouble(12.5));
    FWsAppendResult R;
    TestTrue(TEXT("duplicate append ok"), Log.Append(WsMakeEvent("stock.transferred", P, 10.0, "move-1"), R));
    TestEqual(TEXT("duplicate status"), WsT(R.Status), WsT("duplicate_noop"));
    TestEqual(TEXT("duplicate seq"), R.Seq, static_cast<int64_t>(3));
    TestEqual(TEXT("events unchanged"), static_cast<int32_t>(Log.GetEvents().size()), static_cast<int32_t>(Before));
    TestEqual(TEXT("next seq"), Log.NextSeq(), static_cast<int64_t>(Before + 1));
    FWsJson State = WsNewEventState();
    EWsEventError E; std::string M;
    WsApplyEvent(State, Log.GetEvents()[2], E, M);
    const std::string Once = WsStateHash(State);
    TestTrue(TEXT("second apply ok"), WsApplyEvent(State, Log.GetEvents()[2], E, M));
    TestEqual(TEXT("idempotent state hash"), WsT(WsStateHash(State)), WsT(Once));
    TestTrue(TEXT("grain 12.5"), State.Find("stocks")->Find("grain")->AsDouble() == 12.5);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEventsConflictTest,
    "Game.WorldSim.Events.ConflictKeyRejected",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEventsConflictTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeCoreTest;
    FWsEventLog Log;
    AppendBuildLog(Log);
    FWsJson P = FWsJson::MakeObject();
    P.Set("material", FWsJson::MakeString("grain")); P.Set("from", FWsJson::MakeString("src"));
    P.Set("to", FWsJson::MakeString("dst")); P.Set("amount_kg", FWsJson::MakeDouble(99.0));
    FWsAppendResult R;
    TestFalse(TEXT("conflicting key rejected"), Log.Append(WsMakeEvent("stock.transferred", P, 10.0, "move-1"), R));
    TestTrue(TEXT("conflict type"), R.Error == EWsEventError::Conflict);
    FWsJson P2 = FWsJson::MakeObject();
    P2.Set("seconds", FWsJson::MakeDouble(1.0));
    FWsAppendResult R2;
    TestFalse(TEXT("conflicting clock key rejected"), Log.Append(WsMakeEvent("clock.advanced", P2, 1.0, "clock-1"), R2));
    TestTrue(TEXT("conflict type 2"), R2.Error == EWsEventError::Conflict);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEventsOutOfOrderTest,
    "Game.WorldSim.Events.OutOfOrderRejected",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEventsOutOfOrderTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    FWsEventLog Log;
    FWsJson P1 = FWsJson::MakeObject(); P1.Set("seconds", FWsJson::MakeDouble(1.0));
    FWsAppendResult R;
    TestTrue(TEXT("append c1"), Log.Append(WsMakeEvent("clock.advanced", P1, 1.0, "c1"), R));
    FWsJson P2 = FWsJson::MakeObject(); P2.Set("seconds", FWsJson::MakeDouble(2.0));
    FWsJson E2 = WsMakeEvent("clock.advanced", P2, 2.0, "c2");
    E2.Set("seq", FWsJson::MakeInt(5));
    FWsAppendResult R2;
    TestFalse(TEXT("seq 5 rejected"), Log.Append(E2, R2));
    TestTrue(TEXT("out of order type"), R2.Error == EWsEventError::OutOfOrder);
    FWsJson E3 = WsMakeEvent("clock.advanced", P2, 2.0, "c2");
    FWsAppendResult R3;
    TestFalse(TEXT("expected seq 4 rejected"), Log.Append(E3, R3, true, 4));
    TestTrue(TEXT("out of order type 2"), R3.Error == EWsEventError::OutOfOrder);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEventsTamperTest,
    "Game.WorldSim.Events.TamperDetected",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEventsTamperTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeCoreTest;
    FWsEventLog Log;
    AppendBuildLog(Log);
    const FWsChainResult V = Log.Verify();
    TestTrue(TEXT("verify ok"), V.Error == EWsEventError::None);
    TestEqual(TEXT("verify head"), WsT(V.HeadHash), WsT(Log.GetHeadHash()));
    std::vector<FWsJson> Tampered = Log.GetEvents();
    Tampered[2].Find("payload")->Find("amount_kg")->DoubleValue = 999.0;
    TestTrue(TEXT("payload tamper rejected"), WsVerifyEventChain(Tampered).Error == EWsEventError::Chain);
    std::vector<FWsJson> Tampered2 = Log.GetEvents();
    Tampered2[1].Set("event_hash", FWsJson::MakeString(std::string(64, 'f')));
    TestTrue(TEXT("hash tamper rejected"), WsVerifyEventChain(Tampered2).Error == EWsEventError::Chain);
    FWsEventLog Bad;
    FWsJson P = FWsJson::MakeObject(); P.Set("seconds", FWsJson::MakeDouble(1.0));
    FWsJson Ev = WsMakeEvent("clock.advanced", P, 1.0, "x");
    Ev.Set("schema", FWsJson::MakeInt(9));
    FWsAppendResult R;
    TestFalse(TEXT("bad schema rejected"), Bad.Append(Ev, R));
    TestTrue(TEXT("unsupported schema type"), R.Error == EWsEventError::UnsupportedSchemaVersion);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEventsMigrationTest,
    "Game.WorldSim.Events.SchemaMigrationPreservesIds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEventsMigrationTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeCoreTest;
    FWsEventLog Log;
    AppendBuildLog(Log);
    const FWsReplayResult Full = WsReplayFromGenesis(Log.GetEvents());
    const FWsJson& State = Full.State;
    FWsJson Legacy = WsMakeLegacyV1Snapshot(State, Log.GetHeadHash(), 5);
    TestEqual(TEXT("legacy schema"), Legacy.Find("schema_version")->IntValue, static_cast<int64_t>(1));
    TestTrue(TEXT("legacy has stock"), Legacy.Find("state")->Find("stock") != nullptr);
    const FWsMigrateResult Mig = WsMigrateSnapshot(Legacy);
    TestTrue(TEXT("migration ok"), Mig.Error == EWsEventError::None);
    TestEqual(TEXT("migrated schema"), Mig.Snapshot.Find("schema_version")->IntValue, static_cast<int64_t>(2));
    TestTrue(TEXT("migrated has stocks"), Mig.Snapshot.Find("state")->Find("stocks") != nullptr);
    const FWsJson* OldEntities = State.Find("entities");
    const FWsJson* NewEntities = Mig.Snapshot.Find("state")->Find("entities");
    TestTrue(TEXT("entity ids preserved"), OldEntities->ObjectValue.size() == NewEntities->ObjectValue.size());
    for (const auto& Pair : OldEntities->ObjectValue)
        TestTrue(TEXT("entity key preserved"), NewEntities->ObjectValue.count(Pair.first) == 1);
    TestTrue(TEXT("stocks equal"), WsJsonEqual(*State.Find("stocks"), *Mig.Snapshot.Find("state")->Find("stocks")));
    TestEqual(TEXT("state hash updated"), WsT(Mig.Snapshot.Find("state_hash")->StringValue),
        WsT(WsStateHash(*Mig.Snapshot.Find("state"))));
    const FWsMigrateResult Again = WsMigrateSnapshot(Mig.Snapshot);
    TestTrue(TEXT("migration idempotent"), Again.Error == EWsEventError::None
        && WsJsonEqual(Again.Snapshot, Mig.Snapshot));
    FWsJson Unknown = FWsJson::MakeObject();
    Unknown.Set("schema_version", FWsJson::MakeInt(99));
    Unknown.Set("state", FWsJson::MakeObject());
    Unknown.Set("state_hash", FWsJson::MakeString(WsStateHash(FWsJson::MakeObject())));
    TestTrue(TEXT("unknown version fail closed"),
        WsMigrateSnapshot(Unknown).Error == EWsEventError::UnsupportedSchemaVersion);
    FWsJson Corrupt = Legacy;
    Corrupt.Find("state")->Find("stock")->Find("grain")->DoubleValue = 777.0;
    TestTrue(TEXT("corrupt legacy hash rejected"), WsMigrateSnapshot(Corrupt).Error == EWsEventError::Schema);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEventsLoadOrderTest,
    "Game.WorldSim.Events.LoadOrderIndependentStateHash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEventsLoadOrderTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    FWsJson S1 = FWsJson::MakeObject();
    S1.Set("time_s", FWsJson::MakeDouble(1.0));
    FWsJson E1 = FWsJson::MakeObject();
    E1.Set("a", FWsJson::MakeObject().Set("x_m", FWsJson::MakeDouble(1.0)));
    E1.Set("b", FWsJson::MakeObject().Set("x_m", FWsJson::MakeDouble(2.0)));
    S1.Set("entities", E1);
    FWsJson St1 = FWsJson::MakeObject();
    St1.Set("grain", FWsJson::MakeDouble(3.0)); St1.Set("flour", FWsJson::MakeDouble(4.0));
    S1.Set("stocks", St1);
    FWsJson A1 = FWsJson::MakeArray(); A1.Push(FWsJson::MakeString("e1")); A1.Push(FWsJson::MakeString("e2"));
    S1.Set("applied", A1);
    FWsJson S2 = FWsJson::MakeObject();
    S2.Set("time_s", FWsJson::MakeDouble(1.0));
    FWsJson E2 = FWsJson::MakeObject();
    E2.Set("b", FWsJson::MakeObject().Set("x_m", FWsJson::MakeDouble(2.0)));
    E2.Set("a", FWsJson::MakeObject().Set("x_m", FWsJson::MakeDouble(1.0)));
    S2.Set("entities", E2);
    FWsJson St2 = FWsJson::MakeObject();
    St2.Set("flour", FWsJson::MakeDouble(4.0)); St2.Set("grain", FWsJson::MakeDouble(3.0));
    S2.Set("stocks", St2);
    S2.Set("applied", A1);
    TestEqual(TEXT("state hash order independent"), WsT(WsStateHash(S1)), WsT(WsStateHash(S2)));
    return true;
}

// ---------------- region ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeRegionExactlyOnceTest,
    "Game.WorldSim.Region.MovingObjectExactlyOnceAndConserved",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeRegionExactlyOnceTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeCoreTest;
    FWsJson W = WsRegionNewWorld();
    std::string Err;
    TestTrue(TEXT("advance 10"), WsRegionAdvanceTo(W, 10.0, Err));
    const FWsJson* Obj = W.Find("object");
    TestTrue(TEXT("x=150"), std::fabs(Obj->Find("x_m")->AsDouble() - 150.0) <= 1e-9);
    TestEqual(TEXT("region R_B"), WsT(Obj->Find("region")->StringValue), WsT("R_B"));
    TestEqual(TEXT("one transfer"), static_cast<int32_t>(W.Find("transfers")->ArrayValue.size()), 1);
    if (W.Find("transfers")->ArrayValue.size() == 1)
    {
        const double Ts = W.Find("transfers")->ArrayValue[0].Find("time_s")->AsDouble();
        TestTrue(TEXT("crossing at 2.5s"), std::fabs(Ts - 2.5) <= 1e-12);
    }
    TestTrue(TEXT("total cargo 50"), std::fabs(WsRegionTotalCargo(W) - 50.0) <= 1e-12);
    TestTrue(TEXT("RA cargo 0"), std::fabs(W.Find("regions")->Find("R_A")->Find("cargo_kg")->AsDouble()) <= 1e-12);
    TestTrue(TEXT("RB cargo 50"), std::fabs(W.Find("regions")->Find("R_B")->Find("cargo_kg")->AsDouble() - 50.0) <= 1e-12);
    TestEqual(TEXT("membership 1"), WsRegionObjectMembershipCount(W), 1);
    TestEqual(TEXT("region state hash"), WsT(WsRegionWorldHash(W)), WsT("71a3cd10d30e86fff8165bf1a77def94"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeRegionSaveLoadTest,
    "Game.WorldSim.Region.SaveLoadAllSplitTimes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeRegionSaveLoadTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    FWsJson Ref = WsRegionNewWorld();
    std::string Err;
    WsRegionAdvanceTo(Ref, 10.0, Err);
    const std::string RefHash = WsRegionWorldHash(Ref);
    const double SaveTimes[6] = {0.1, 1.0, 2.4, 2.5, 2.6, 5.0};
    for (double TS : SaveTimes)
    {
        FWsJson W = WsRegionNewWorld();
        TestTrue(TEXT("advance to save"), WsRegionAdvanceTo(W, TS, Err));
        const std::string Blob = WsRegionSerializeState(W);
        FWsJson W2;
        TestTrue(TEXT("deserialize"), WsRegionDeserializeState(Blob, W2, Err));
        TestTrue(TEXT("advance to end"), WsRegionAdvanceTo(W2, 10.0, Err));
        TestEqual(TEXT("split time final hash"), WsT(WsRegionWorldHash(W2)), WsT(RefHash));
        TestTrue(TEXT("final x 150"), std::fabs(W2.Find("object")->Find("x_m")->AsDouble() - 150.0) <= 1e-9);
        TestEqual(TEXT("transfers 1"), static_cast<int32_t>(W2.Find("transfers")->ArrayValue.size()), 1);
        TestTrue(TEXT("total cargo 50"), std::fabs(WsRegionTotalCargo(W2) - 50.0) <= 1e-12);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeRegionOwnershipTest,
    "Game.WorldSim.Region.BoundaryOwnershipAndUnloadReload",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeRegionOwnershipTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeCoreTest;
    FWsJson W = WsRegionNewWorld();
    std::string Err;
    WsRegionAdvanceTo(W, 2.5, Err);
    TestEqual(TEXT("owner R_B at crossing"), WsT(W.Find("object")->Find("region")->StringValue), WsT("R_B"));
    TestTrue(TEXT("x 0 at crossing"), W.Find("object")->Find("x_m")->AsDouble() == 0.0);
    const std::string DiskRA = WsRegionSerializeState(*W.Find("regions")->Find("R_A"));
    FWsJson SavedRA;
    TestTrue(TEXT("deserialize RA"), WsRegionDeserializeState(DiskRA, SavedRA, Err));
    FWsJson& Regions = *W.Find("regions");
    FWsJson Empty = FWsJson::MakeObject();
    Empty.Set("objects", FWsJson::MakeObject());
    Empty.Set("cargo_kg", FWsJson::MakeDouble(0.0));
    Regions.Set("R_A", Empty);
    TestTrue(TEXT("advance after unload"), WsRegionAdvanceTo(W, 10.0, Err));
    TestEqual(TEXT("membership 1 after unload"), WsRegionObjectMembershipCount(W), 1);
    TestTrue(TEXT("cargo 50 after unload"), std::fabs(WsRegionTotalCargo(W) - 50.0) <= 1e-12);
    Regions.Set("R_A", SavedRA);
    TestTrue(TEXT("cargo 50 after reload"), std::fabs(WsRegionTotalCargo(W) - 50.0) <= 1e-12);
    TestEqual(TEXT("membership 1 after reload"), WsRegionObjectMembershipCount(W), 1);
    TestEqual(TEXT("region still R_B"), WsT(W.Find("object")->Find("region")->StringValue), WsT("R_B"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeRegionBackwardsTest,
    "Game.WorldSim.Region.BackwardsTimeRejected",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeRegionBackwardsTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    FWsJson W = WsRegionNewWorld();
    std::string Err;
    TestTrue(TEXT("advance 5"), WsRegionAdvanceTo(W, 5.0, Err));
    const std::string Before = WsRegionSerializeState(W);
    TestFalse(TEXT("advance 4 rejected"), WsRegionAdvanceTo(W, 4.0, Err));
    TestFalse(TEXT("error present"), Err.empty());
    TestEqual(TEXT("state unchanged on reject"), WsT(WsRegionSerializeState(W)), WsT(Before));
    return true;
}

#endif
