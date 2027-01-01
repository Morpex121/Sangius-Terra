// TL-DS stage 02: world journal / region ordering / clock causality contracts.
// Exercises the production event journal used by TerraSystemLinks (Production,
// CheckCuts), the CrossSystemRemediation2 state store used by TerraSystemLinks::Ledger,
// and the CrossSystemCoupling::FClockScheduler used by FTerraSystemLinks::Tick.
#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "WorldSimNative/WorldSimNativeEvents.h"
#include "WorldSimNative/WorldSimNativeJson.h"
#include "R3Contracts/Remediation2Contracts.h"
#include "R3Contracts/CrossSystemClock.h"
#include "R3Contracts/CrossSystemLedger.h"
#include "Runes/RunePhysicsComponent.h"
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemsSave.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/Crc.h"
#include "HAL/FileManager.h"
#include "Serialization/MemoryWriter.h"
#include "Casting/CastDispatcher.h"
#include "Casting/CastRequest.h"
#include "Casting/ReplayProtection.h"
#include "Casting/NPCCastRequest.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RuneEffectSolver.h"
#include "Runes/RuneTypes.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace TerraLawTest
{
using namespace WorldSimNative;

FWsJson TerraLawStockPayload(const char* Material, double Amount)
{
    FWsJson P = FWsJson::MakeObject();
    P.Set("material", FWsJson::MakeString(Material));
    P.Set("amount_kg", FWsJson::MakeDouble(Amount));
    return P;
}

std::string TerraLawStateText(const FWsJson& State)
{
    return WsCanonicalJsonOrEmpty(State);
}

CrossSystemRemediation2::FObject TerraLawObj(const std::string& Id, const std::string& Owner, double Mass,
                                             double Enthalpy)
{
    CrossSystemRemediation2::FObject O;
    O.Id = Id;
    O.Owner = Owner;
    O.Mass = Mass;
    O.EnthalpyJ = Enthalpy;
    O.VolumeM3 = 0.001;
    O.MomentumKgMps = {1.0, 0.0, 0.0};
    O.AngularMomentumKgM2ps = {0.0, 0.0, 0.0};
    return O;
}
bool TerraLawPutParts(FTerraWorldFrame& Frame, USaveGame* Part, const TArray<uint8>& Zone, UTerraSystemsSave* OutSave)
{
    TArray<uint8> Bytes;
    if (!OutSave || !UGameplayStatics::SaveGameToMemory(OutSave, Bytes)) return false;
    if (!Frame.Begin()) return false;
    if (!Frame.PutZone(Zone)) { Frame.Cancel(); return false; }
    const FTerraWorldFrame::EPart Parts[] = { FTerraWorldFrame::Forest, FTerraWorldFrame::Yard,
        FTerraWorldFrame::Journal, FTerraWorldFrame::Systems };
    for (const FTerraWorldFrame::EPart P : Parts)
        if (!Frame.Put(P, Part)) { Frame.Cancel(); return false; }
    return true;
}

TArray<uint8> TerraLawZoneBytes(uint8 Fill)
{
    TArray<uint8> Zone;
    Zone.SetNumZeroed(64);
    FMemory::Memcpy(Zone.GetData(), "GVAS", 4);
    for (int32 I = 4; I < Zone.Num(); ++I) Zone[I] = static_cast<uint8>(Fill + I);
    return Zone;
}
} // namespace TerraLawTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraWorldFrameLawTest,
    "Game.WorldSim.Frame.RevisionRollbackAndExhaustion",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraWorldFrameLawTest::RunTest(const FString& Parameters)
{
    using namespace TerraLawTest;
    const FString Root = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(),
        TEXT("TerraFrameTests"), FString::Printf(TEXT("Frame_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits))));
    struct FCleanup { FString Path; ~FCleanup() { IFileManager::Get().DeleteDirectory(*Path, false, true); } } Cleanup{ Root };
    const FString Base = FPaths::Combine(Root, TEXT("World_v2"));
    auto* Part = NewObject<UTerraSystemsSave>();
    Part->Generation = 7;
    Part->Transaction = TEXT("frame-test");
    Part->CraftHead = TEXT("head");
    const TArray<uint8> Zone1 = TerraLawZoneBytes(1);
    const TArray<uint8> Zone2 = TerraLawZoneBytes(9);

    FTerraWorldFrame Frame;
    if (!TestTrue(TEXT("new frame opens"), Frame.Open(Base) && Frame.Valid() && Frame.Revision() == 0)) return false;
    if (!TestTrue(TEXT("first generation stages"), TerraLawPutParts(Frame, Part, Zone1, Part))) return false;
    TestFalse(TEXT("simulation blocked while writing"), Frame.CanSimulate());
    if (!TestTrue(TEXT("first generation commits"), Frame.Commit() && Frame.Revision() == 1 && Frame.Valid())) return false;
    TestTrue(TEXT("committed zone readable"), Frame.ZoneBytes() == Zone1);
    TestNotNull(TEXT("committed object part readable"), Frame.Read(FTerraWorldFrame::Systems));
    TestEqual(TEXT("revision 1 path exists"), IFileManager::Get().FileSize(*FPaths::Combine(Root, TEXT("World_v2.a"))) > 0 ? 1 : 0, 1);
    TestNotNull(TEXT("pending part readable while writing"), ([&]() -> USaveGame* {
        if (!TerraLawPutParts(Frame, Part, Zone2, Part)) return nullptr;
        return Frame.ReadPending(FTerraWorldFrame::Systems);
    })());

    // Cancel rolls back the staged generation without touching the readable one.
    Frame.Cancel();
    TestTrue(TEXT("cancel keeps revision and committed zone"),
        Frame.Revision() == 1 && Frame.Valid() && Frame.ZoneBytes() == Zone1 && !Frame.Writing());

    // Failed validation refuses commit and leaves the readable generation intact.
    if (!TestTrue(TEXT("staging begins for invalid commit"), Frame.Begin() && Frame.Put(FTerraWorldFrame::Forest, Part))) return false;
    TestFalse(TEXT("missing required part refuses commit"), Frame.Commit());
    TestTrue(TEXT("failed commit keeps revision/zone"), Frame.Revision() == 1 && Frame.ZoneBytes() == Zone1 && Frame.Writing());
    Frame.Cancel();

    // Stale writer cannot overwrite a newer generation.
    FTerraWorldFrame First, Stale;
    if (!TestTrue(TEXT("writers open same generation"), First.Open(Base) && Stale.Open(Base) &&
        First.Revision() == 1 && Stale.Revision() == 1)) return false;
    if (!TestTrue(TEXT("first stages"), TerraLawPutParts(First, Part, Zone2, Part))) return false;
    if (!TestTrue(TEXT("first commits rev2"), First.Commit() && First.Revision() == 2)) return false;
    if (!TestTrue(TEXT("stale stages after newer publish"), TerraLawPutParts(Stale, Part, Zone1, Part))) return false;
    TestFalse(TEXT("stale commit refused"), Stale.Commit());
    TestTrue(TEXT("stale failure did not clobber rev2"), Stale.Revision() == 1 && First.Revision() == 2 &&
        First.ZoneBytes() == Zone2);
    FTerraWorldFrame Reloaded;
    if (!TestTrue(TEXT("reload reads latest complete generation"), Reloaded.Open(Base) && Reloaded.Revision() == 2 &&
        Reloaded.ZoneBytes() == Zone2)) return false;

    // Engine limit: highest storable serial refuses a new transaction instead of wrapping.
    const FString MaxBase = FPaths::Combine(Root, TEXT("Max_v2"));
    {
        TArray<uint8> Data;
        FMemoryWriter Writer(Data);
        uint32 Tag = 0x32574c54;
        int64 Serial = std::numeric_limits<int64>::max() - 1;
        Writer << Tag << Serial;
        for (int32 I = 0; I < FTerraWorldFrame::Count; ++I)
        {
            TArray<uint8> PartBytes;
            if (I == 0) PartBytes = Zone1;
            else
            {
                PartBytes.SetNumZeroed(32);
                FMemory::Memcpy(PartBytes.GetData(), "GVAS", 4);
            }
            int32 Size = PartBytes.Num();
            Writer << Size;
            Writer.Serialize(PartBytes.GetData(), Size);
        }
        uint32 Hash = FCrc::MemCrc32(Data.GetData(), Data.Num());
        Writer << Hash;
        const FString File = MaxBase + ((Serial & 1) ? TEXT(".a") : TEXT(".b"));
        IFileManager::Get().MakeDirectory(*Root, true);
        TestTrue(TEXT("crafted max generation written"), FFileHelper::SaveArrayToFile(Data, *File));
    }
    FTerraWorldFrame MaxFrame;
    if (!TestTrue(TEXT("max generation opens"), MaxFrame.Open(MaxBase) && MaxFrame.Valid() &&
        MaxFrame.Revision() == std::numeric_limits<int64>::max() - 1)) return false;
    TestFalse(TEXT("begin at serial limit fails closed"), MaxFrame.Begin());
    TestTrue(TEXT("failed begin leaves frame writable-free and unchanged"),
        !MaxFrame.Writing() && MaxFrame.Revision() == std::numeric_limits<int64>::max() - 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraWorldSimEventsLawTest,
    "Game.WorldSim.Events.SequenceIdempotencyOverflow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraWorldSimEventsLawTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace TerraLawTest;

    // Content-bound idempotency key: exact retry is a no-op, changed payload conflicts.
    FWsEventLog Log("law");
    FWsJson State = WsNewEventState();
    const FWsJson Event1 = WsMakeEvent("stock.transferred", TerraLawStockPayload("copper", 5.0), 0.25, "key-1", "law");
    FWsAppendResult R;
    if (!TestTrue(TEXT("first event appended"), Log.Append(Event1, R) && R.Status == "appended" && R.Seq == 1)) return false;
    if (!TestTrue(TEXT("first event applies"), WsApplyEvent(State, Event1, R.Error, R.Message))) return false;
    const std::string HashAfterOne = WsStateHash(State);
    const FWsJson* Stock = State.Find("stocks")->Find("copper");
    TestTrue(TEXT("stock credited once"), Stock && Stock->AsDouble() == 5.0);

    FWsAppendResult Duplicate;
    if (!TestTrue(TEXT("exact retry duplicate_noop"),
        Log.Append(Event1, Duplicate) && Duplicate.Status == "duplicate_noop" && Duplicate.Seq == 1)) return false;
    if (!TestTrue(TEXT("duplicate state apply is no-op"), WsApplyEvent(State, Event1, R.Error, R.Message))) return false;
    TestTrue(TEXT("retry did not credit twice"), WsStateHash(State) == HashAfterOne);
    TestTrue(TEXT("log size unchanged by duplicate"), Log.GetEvents().size() == 1);

    const FWsJson ConflictEvent = WsMakeEvent("stock.transferred", TerraLawStockPayload("copper", 6.0), 0.25, "key-1", "law");
    FWsAppendResult Conflict;
    TestFalse(TEXT("same key changed amount conflicts"), Log.Append(ConflictEvent, Conflict));
    TestEqual(TEXT("conflict typed"), static_cast<int32>(Conflict.Error), static_cast<int32>(EWsEventError::Conflict));
    TestTrue(TEXT("conflict leaves log/state untouched"), Log.GetEvents().size() == 1 && WsStateHash(State) == HashAfterOne);

    // Manual seq=1 followed by automatic seq=2, duplicate does not consume a sequence.
    FWsEventLog SeqLog("seq");
    FWsJson Explicit = WsMakeEvent("clock.advanced", FWsJson::MakeObject(), 0.0, "seq-explicit", "seq");
    Explicit.Set("seq", FWsJson::MakeInt(1));
    FWsAppendResult S1, S2, SDup, S3;
    if (!TestTrue(TEXT("manual seq=1 accepted"), SeqLog.Append(Explicit, S1) && S1.Seq == 1)) return false;
    const FWsJson AutoA = WsMakeEvent("clock.advanced", FWsJson::MakeObject(), 0.1, "seq-auto-a", "seq");
    if (!TestTrue(TEXT("automatic seq follows manual seq"), SeqLog.Append(AutoA, S2) && S2.Seq == 2)) return false;
    if (!TestTrue(TEXT("duplicate does not consume seq"), SeqLog.Append(Explicit, SDup) && SDup.Status == "duplicate_noop" && SDup.Seq == 1)) return false;
    const FWsJson AutoB = WsMakeEvent("clock.advanced", FWsJson::MakeObject(), 0.2, "seq-auto-b", "seq");
    if (!TestTrue(TEXT("next automatic seq is 3"), SeqLog.Append(AutoB, S3) && S3.Seq == 3)) return false;

    // Exhausted sequence space fails closed without wrapping to zero.
    FWsEventLog MaxLog("max", std::numeric_limits<int64_t>::max() - 1);
    FWsAppendResult M1, M2, MDup;
    const FWsJson MaxEvent1 = WsMakeEvent("clock.advanced", FWsJson::MakeObject(), 0.0, "max-1", "max");
    const FWsJson MaxEvent2 = WsMakeEvent("clock.advanced", FWsJson::MakeObject(), 0.1, "max-2", "max");
    if (!TestTrue(TEXT("last usable seq accepted"), MaxLog.Append(MaxEvent1, M1) && M1.Seq == std::numeric_limits<int64_t>::max() - 1)) return false;
    TestFalse(TEXT("next seq fails closed"), MaxLog.Append(MaxEvent2, M2));
    TestEqual(TEXT("exhaustion error typed"), static_cast<int32>(M2.Error), static_cast<int32>(EWsEventError::OutOfOrder));
    TestTrue(TEXT("log kept last valid event"), MaxLog.GetEvents().size() == 1 &&
        MaxLog.NextSeq() == std::numeric_limits<int64_t>::max());
    TestTrue(TEXT("duplicate remains replayable at exhaustion"),
        MaxLog.Append(MaxEvent1, MDup) && MDup.Status == "duplicate_noop" && MDup.Seq == M1.Seq);

    // Finite additions that overflow fail closed without touching state/applied list.
    FWsJson OverflowState = WsNewEventState();
    const double DMax = std::numeric_limits<double>::max();
    const FWsJson BigA = WsMakeEvent("stock.transferred", TerraLawStockPayload("iron", DMax), 0.0, "ov-a", "law");
    const FWsJson BigB = WsMakeEvent("stock.transferred", TerraLawStockPayload("iron", DMax), 0.1, "ov-b", "law");
    EWsEventError OE = EWsEventError::None;
    std::string OM;
    if (!TestTrue(TEXT("first finite big deposit applies"), WsApplyEvent(OverflowState, BigA, OE, OM))) return false;
    const std::string BeforeOverflow = TerraLawStateText(OverflowState);
    TestFalse(TEXT("finite + finite overflow rejected"), WsApplyEvent(OverflowState, BigB, OE, OM));
    TestEqual(TEXT("overflow typed"), static_cast<int32>(OE), static_cast<int32>(EWsEventError::EventError));
    TestTrue(TEXT("overflow leaves stock/applied untouched"), TerraLawStateText(OverflowState) == BeforeOverflow);

    FWsJson ClockState = WsNewEventState();
    ClockState.Set("time_s", FWsJson::MakeDouble(DMax));
    FWsJson BigClockPayload = FWsJson::MakeObject();
    BigClockPayload.Set("seconds", FWsJson::MakeDouble(DMax));
    const FWsJson BigClock = WsMakeEvent("clock.advanced", BigClockPayload, 0.0, "clock-ov", "law");
    TestFalse(TEXT("clock overflow rejected"), WsApplyEvent(ClockState, BigClock, OE, OM));
    TestTrue(TEXT("clock overflow leaves time untouched"),
        ClockState.Find("time_s")->AsDouble() == DMax &&
        ClockState.Find("applied")->ArrayValue.empty());

    FWsJson NonFinitePayload = TerraLawStockPayload("iron", std::numeric_limits<double>::quiet_NaN());
    const FWsJson NonFinite = WsMakeEvent("stock.transferred", NonFinitePayload, 0.0, "nan", "law");
    TestFalse(TEXT("non-finite payload rejected"), WsApplyEvent(OverflowState, NonFinite, OE, OM));
    TestTrue(TEXT("non-finite leaves state untouched"), TerraLawStateText(OverflowState) == BeforeOverflow);

    // Snapshot/restore + replayed duplicate keeps the single credit.
    const FWsJson Snapshot = WsMakeSnapshot(State, Log.GetHeadHash(), 1);
    FWsReplayResult Replay = WsReplayFromSnapshot(Snapshot, {});
    if (!TestTrue(TEXT("snapshot replays"), Replay.Error == EWsEventError::None && Replay.StateHash == HashAfterOne)) return false;
    TestTrue(TEXT("duplicate after load is no-op"), WsApplyEvent(Replay.State, Event1, OE, OM));
    TestTrue(TEXT("duplicate after load does not double credit"), WsStateHash(Replay.State) == HashAfterOne &&
        Replay.State.Find("stocks")->Find("copper")->AsDouble() == 5.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraWorldSimRegionMovesLawTest,
    "Game.WorldSim.Regions.OrderedMovesIdempotencyRestore",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraWorldSimRegionMovesLawTest::RunTest(const FString& Parameters)
{
    using namespace CrossSystemRemediation2;
    using namespace TerraLawTest;

    // Duplicate add has no side effect (F-10-01 / patch 0002 equivalent).
    FStateStore Base;
    if (!TestTrue(TEXT("add object 42"), Base.TryAddObject(TerraLawObj("42", "R10", 1.0, 100.0)))) return false;
    const std::string BaseCanon = Base.CanonicalState();
    const uint64_t BaseDigest = Base.StateDigest();
    TestFalse(TEXT("duplicate id rejected"), Base.TryAddObject(TerraLawObj("42", "R20", 9.0, 900.0)));
    TestTrue(TEXT("duplicate add no side effect"), Base.Objects.size() == 1 &&
        Base.CanonicalState() == BaseCanon && Base.StateDigest() == BaseDigest);
    TestTrue(TEXT("duplicate add keeps original object"),
        Base.Objects.at("42").Owner == "R10" && Base.Objects.at("42").Mass == 1.0);

    // Same-tick competing moves: lower event id wins in both submission orders.
    FStateStore OrderA = Base;
    FStateStore OrderB = Base;
    if (!TestTrue(TEXT("A queues e3 then e7"),
        OrderA.SubmitRegionMove("m3", "42", "R20", 0, 5, 3) == EStatus::Ok &&
        OrderA.SubmitRegionMove("m7", "42", "R30", 0, 5, 7) == EStatus::Ok)) return false;
    if (!TestTrue(TEXT("B queues e7 then e3"),
        OrderB.SubmitRegionMove("m7", "42", "R30", 0, 5, 7) == EStatus::Ok &&
        OrderB.SubmitRegionMove("m3", "42", "R20", 0, 5, 3) == EStatus::Ok)) return false;
    TestTrue(TEXT("moves stay pending before tick boundary"),
        OrderA.ResolveRegionMoves(4).empty() && OrderA.Objects.at("42").Owner == "R10" &&
        OrderA.PendingMoves.size() == 2);
    const auto OutA = OrderA.ResolveRegionMoves(5);
    const auto OutB = OrderB.ResolveRegionMoves(5);
    if (!TestTrue(TEXT("both orders resolve two commands"), OutA.size() == 2 && OutB.size() == 2)) return false;
    TestTrue(TEXT("winner is event 3 in A"), OutA[0].Key == "m3" && OutA[0].Code == EStatus::Ok &&
        OutA[1].Key == "m7" && OutA[1].Code == EStatus::IdemConflict);
    TestTrue(TEXT("winner is event 3 in B"), OutB[0].Key == "m3" && OutB[0].Code == EStatus::Ok &&
        OutB[1].Key == "m7" && OutB[1].Code == EStatus::IdemConflict);
    TestTrue(TEXT("object 42 lands in R20 in both orders"),
        OrderA.Objects.at("42").Owner == "R20" && OrderB.Objects.at("42").Owner == "R20");
    TestTrue(TEXT("order independent canonical/digest"), OrderA.CanonicalState() == OrderB.CanonicalState() &&
        OrderA.StateDigest() == OrderB.StateDigest());
    TestTrue(TEXT("loser not cached as success"), OrderA.MoveReceipts.count("m7") == 0);

    // Export/restore keeps exactly-once replay and content-bound conflict.
    std::string Snapshot;
    if (!TestTrue(TEXT("serialize ordered store"), OrderA.Serialize(Snapshot))) return false;
    FStateStore Loaded;
    if (!TestTrue(TEXT("restore ordered store"), Loaded.Restore(Snapshot))) return false;
    TestTrue(TEXT("restored digest matches"), Loaded.StateDigest() == OrderA.StateDigest() &&
        Loaded.Objects.at("42").Owner == "R20");
    const std::string LoadedBefore = Loaded.CanonicalState();
    bool bReplayed = false;
    TestTrue(TEXT("retry after load replays"),
        Loaded.SubmitRegionMove("m3", "42", "R20", 0, 5, 3, &bReplayed) == EStatus::Duplicate);
    TestTrue(TEXT("replayed flag set"), bReplayed);
    TestTrue(TEXT("retry after load leaves state pending empty"), Loaded.CanonicalState() == LoadedBefore &&
        Loaded.PendingMoves.empty());
    TestTrue(TEXT("changed recipient under same key conflicts"),
        Loaded.SubmitRegionMove("m3", "42", "R30", 0, 5, 3) == EStatus::IdemConflict);
    TestTrue(TEXT("changed body under same key conflicts"),
        Loaded.SubmitRegionMove("m3", "other", "R20", 0, 5, 3) == EStatus::IdemConflict);
    TestTrue(TEXT("changed tick under same key conflicts"),
        Loaded.SubmitRegionMove("m3", "42", "R20", 0, 6, 3) == EStatus::IdemConflict);
    TestTrue(TEXT("changed epoch under same key conflicts"),
        Loaded.SubmitRegionMove("m3", "42", "R20", 1, 5, 3) == EStatus::IdemConflict);
    TestTrue(TEXT("all conflicts left loaded state untouched"), Loaded.CanonicalState() == LoadedBefore);

    // Self-move rejected without mutation; late command for a later tick is not reordered early.
    const uint64_t EpochNow = 1;
    TestTrue(TEXT("self move queued"), Loaded.SubmitRegionMove("self", "42", "R20", EpochNow, 6, 8) == EStatus::Ok);
    TestTrue(TEXT("later tick pending"), Loaded.SubmitRegionMove("late", "42", "R30", EpochNow, 9, 9) == EStatus::Ok);
    const std::string BeforeSelf = Loaded.CanonicalState();
    const auto SelfOut = Loaded.ResolveRegionMoves(6);
    TestTrue(TEXT("self move rejected, later tick untouched"), SelfOut.size() == 1 &&
        SelfOut[0].Key == "self" && SelfOut[0].Code == EStatus::InvalidInput &&
        Loaded.PendingMoves.size() == 1 && Loaded.PendingMoves[0].Key == "late" &&
        Loaded.CanonicalState() == BeforeSelf);

    // Missing object/region refusal is not cached: after activation the same key succeeds.
    const std::string Epoch2 = "2";
    const uint64_t ResolveEpoch = 1;
    TestTrue(TEXT("missing object queued"), Loaded.SubmitRegionMove("wake", "missing", "R20", ResolveEpoch, 7, 10) == EStatus::Ok);
    const auto MissingOut = Loaded.ResolveRegionMoves(7);
    TestTrue(TEXT("missing object reported NotFound without mutation"), MissingOut.size() == 1 &&
        MissingOut[0].Code == EStatus::NotFound && Loaded.CanonicalState() == BeforeSelf &&
        Loaded.MoveReceipts.count("wake") == 0);
    if (!TestTrue(TEXT("activate target object"), Loaded.TryAddObject(TerraLawObj("missing", "R10", 2.0, 200.0)))) return false;
    TestTrue(TEXT("same key retried after activation accepted"),
        Loaded.SubmitRegionMove("wake", "missing", "R20", ResolveEpoch, 7, 10) == EStatus::Ok);
    const auto WakeOut = Loaded.ResolveRegionMoves(7);
    TestTrue(TEXT("retry applies once after activation"), WakeOut.size() == 1 &&
        WakeOut[0].Code == EStatus::Ok && Loaded.Objects.at("missing").Owner == "R20");

    // Transfer key contract: identical retry replays; changed recipient/mode conflicts; overflow fails closed.
    FStateStore Store;
    if (!TestTrue(TEXT("transfer objects"),
        Store.TryAddObject(TerraLawObj("hot", "matter", 8.0, 16000.0)) &&
        Store.TryAddObject(TerraLawObj("cold", "world", 2.0, 100.0)))) return false;
    FProposal P;
    P.OpId = "transfer1";
    P.IdemKey = "id-1";
    P.ExpectedEpoch = Store.Epoch;
    P.Transfers = {{"hot", "matter", "world", "cold", 0.25, 0.0}};
    const std::string Before = Store.CanonicalState();
    TestTrue(TEXT("first exchange commits"), Store.Execute(P).Code == EStatus::Ok);
    const std::string AfterOk = Store.CanonicalState();
    const FResult Retry = Store.Execute(P);
    TestTrue(TEXT("identical retry replays without second transfer"), Retry.Code == EStatus::Ok &&
        Retry.bReplayed && Store.CanonicalState() == AfterOk);
    FProposal Changed = P;
    Changed.OpId = "transfer2";
    Changed.Transfers[0].ToOwner = "third";
    TestTrue(TEXT("changed recipient conflicts"), Store.Execute(Changed).Code == EStatus::IdemConflict);
    Changed = P;
    Changed.OpId = "transfer3";
    Changed.Transfers[0].Fraction = 0.5;
    TestTrue(TEXT("changed amount/mode conflicts"), Store.Execute(Changed).Code == EStatus::IdemConflict);
    TestTrue(TEXT("conflicts leave balances unchanged"), Store.CanonicalState() == AfterOk);

    FStateStore Overflow;
    (void)Overflow.TryAddObject(TerraLawObj("a", "R1", 1.0, std::numeric_limits<double>::max()));
    (void)Overflow.TryAddObject(TerraLawObj("b", "R2", 1.0, std::numeric_limits<double>::max()));
    FProposal Split;
    Split.OpId = "ov";
    Split.IdemKey = "ov";
    Split.ExpectedEpoch = Overflow.Epoch;
    Split.Transfers = {{"a", "R1", "R2", "b", 0.5, 0.0}};
    const std::string OverflowBefore = Overflow.CanonicalState();
    TestTrue(TEXT("finite inputs whose sum overflows rejected"),
        Overflow.Execute(Split).Code == EStatus::InvalidInput);
    TestTrue(TEXT("overflow leaves state/journal/receipts untouched"), Overflow.CanonicalState() == OverflowBefore &&
        Overflow.Journal.empty() && Overflow.IdemResult.empty() && Overflow.Pending.empty() && Overflow.SideEffects == 0);
    (void)Before; (void)Epoch2;
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraWorldSimClockLawTest,
    "Game.WorldSim.Clock.LagDebtRestore",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraWorldSimClockLawTest::RunTest(const FString& Parameters)
{
    using namespace CrossSystemCoupling;

    FClockScheduler Clock;
    if (!TestTrue(TEXT("domains registered"),
        Clock.AddDomain("world", 1.0) == EStatus::Ok &&
        Clock.AddDomain("slow", 0.5) == EStatus::Ok &&
        Clock.AddDomain("stopped", 0.0) == EStatus::Ok)) return false;
    EStatus PairStatus = EStatus::InvalidInput;
    TestEqual(TEXT("pair clock min(1,0.5)"), Clock.PairRate("world", "slow", EPairClockPolicy::MinRate_A, PairStatus), 0.5);
    TestTrue(TEXT("pair clock status"), PairStatus == EStatus::Ok);
    TestEqual(TEXT("stopped pair clock is zero"), Clock.PairRate("world", "stopped", EPairClockPolicy::MinRate_A, PairStatus), 0.0);

    CrossSystemCoupling::FEnergyLedger Ledger;
    if (!TestTrue(TEXT("confirmed step 0.5s"), Clock.Step(0.5, Ledger) == EStatus::Ok)) return false;
    TestTrue(TEXT("local clocks diverge and lag is preserved"),
        Clock.LocalTimeS.at("world") == 0.5 && Clock.LocalTimeS.at("slow") == 0.25 &&
        Clock.LocalTimeS.at("stopped") == 0.0 && Clock.Seq == 1);
    TestTrue(TEXT("fractional frame advances each domain at its rate"),
        Clock.Step(0.25, Ledger) == EStatus::Ok &&
        Clock.LocalTimeS.at("world") == 0.75 && Clock.LocalTimeS.at("slow") == 0.375);

    // Export/restore path matches continuous advancing after a long/broken frame.
    const FClockSnapshot Snapshot = Clock.Capture();
    FClockScheduler Continuous = Clock;
    FClockScheduler Restored;
    if (!TestTrue(TEXT("restore snapshot"), Restored.Restore(Snapshot) == EStatus::Ok)) return false;
    const double LongFrame = 1.25;
    if (!TestTrue(TEXT("long frame continuous"), Continuous.Step(LongFrame, Ledger) == EStatus::Ok &&
        Restored.Step(LongFrame, Ledger) == EStatus::Ok)) return false;
    TestTrue(TEXT("restored path equals continuous path"),
        Continuous.LocalTimeS == Restored.LocalTimeS && Continuous.Seq == Restored.Seq &&
        Continuous.Stopped == Restored.Stopped);
    TestTrue(TEXT("single ownership lag survives long frame"),
        Continuous.LocalTimeS.at("slow") == 0.375 + LongFrame * 0.5 &&
        Continuous.LocalTimeS.at("stopped") == 0.0);

    const FClockSnapshot BeforeBroken = Continuous.Capture();
    TestTrue(TEXT("broken NaN frame rejected"),
        Continuous.Step(std::numeric_limits<double>::quiet_NaN(), Ledger) == EStatus::NonFinite);
    TestTrue(TEXT("negative frame rejected"), Continuous.Step(-0.1, Ledger) == EStatus::InvalidDt);
    TestTrue(TEXT("infinite frame rejected"),
        Continuous.Step(std::numeric_limits<double>::infinity(), Ledger) == EStatus::NonFinite);
    TestTrue(TEXT("rejected frames do not consume debt or seq"),
        Continuous.LocalTimeS == BeforeBroken.LocalTimeS && Continuous.Seq == BeforeBroken.Seq);

    Clock.Seq = std::numeric_limits<uint64_t>::max() - 1;
    TestTrue(TEXT("last usable seq accepted"), Clock.Step(0.01, Ledger) == EStatus::Ok &&
        Clock.Seq == std::numeric_limits<uint64_t>::max());
    const auto TimesAtMax = Clock.LocalTimeS;
    TestTrue(TEXT("sequence exhaustion fails closed"),
        Clock.Step(0.01, Ledger) == EStatus::InvalidInput);
    TestTrue(TEXT("rejected max-seq step leaves clocks untouched"), Clock.LocalTimeS == TimesAtMax);

    FClockSnapshot Bad = Snapshot;
    Bad.LocalTimeS.at("world") = std::numeric_limits<double>::quiet_NaN();
    FClockScheduler Invalid;
    TestTrue(TEXT("non-finite snapshot rejected"), Invalid.Restore(Bad) == EStatus::InvalidInput);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastDispatcherBoundaryLawTest,
    "Game.Casting.DispatcherBoundary",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastDispatcherBoundaryLawTest::RunTest(const FString&)
{
    FReplayProtection::ClearAllCasts();
    const float NaN = std::numeric_limits<float>::quiet_NaN();
    const float Inf = std::numeric_limits<float>::infinity();
    const float FMax = std::numeric_limits<float>::max();

    FFieldState Initial;
    Initial.Temperature = 300.0f;
    FEnvironmentState Env;

    FCastRequest Good(nullptr, ETargetMode::SELF, MakeSingleRuneChain(ERuneId::Fehu, 1.0f), 1.0f);
    const FCastResult First = DispatchCast(Good, Initial, Env);
    if (!TestTrue(TEXT("valid cast succeeds"), First.bSuccess && First.AppliedState.Temperature > Initial.Temperature)) return false;
    TestTrue(TEXT("delta equals applied minus initial"),
        FMath::IsNearlyEqual(First.ResultingFieldDelta.Temperature,
            First.AppliedState.Temperature - Initial.Temperature, 1e-5f));
    const FCastResult Retry = DispatchCast(Good, Initial, Env);
    TestFalse(TEXT("same cast id replay rejected"), Retry.bSuccess);
    TestFalse(TEXT("replay did not re-register as valid"), FReplayProtection::IsValidCast(Good.GetCastId()));

    {
        FCastRequest BadState(nullptr, ETargetMode::SELF, MakeSingleRuneChain(ERuneId::Fehu, 1.0f), 1.0f);
        FFieldState Bad = Initial; Bad.Temperature = NaN;
        TestFalse(TEXT("NaN initial state rejected"), DispatchCast(BadState, Bad, Env).bSuccess);
        TestTrue(TEXT("NaN initial state did not burn cast id"), FReplayProtection::IsValidCast(BadState.GetCastId()));
        Bad = Initial; Bad.Velocity = FVector(0.0, 0.0, Inf);
        TestFalse(TEXT("Inf initial velocity rejected"), DispatchCast(BadState, Bad, Env).bSuccess);
        TestTrue(TEXT("Inf velocity did not burn cast id"), FReplayProtection::IsValidCast(BadState.GetCastId()));
    }
    {
        FCastRequest BadEnv(nullptr, ETargetMode::SELF, MakeSingleRuneChain(ERuneId::Fehu, 1.0f), 1.0f);
        FEnvironmentState E = Env; E.MaterialBrittleness = NaN;
        TestFalse(TEXT("NaN environment rejected"), DispatchCast(BadEnv, Initial, E).bSuccess);
        TestTrue(TEXT("NaN env did not burn cast id"), FReplayProtection::IsValidCast(BadEnv.GetCastId()));
        E = Env; E.FractureThreshold = Inf;
        TestFalse(TEXT("Inf environment rejected"), DispatchCast(BadEnv, Initial, E).bSuccess);
    }
    {
        FCastRequest BadTarget(nullptr, ETargetMode::POINT, MakeSingleRuneChain(ERuneId::Fehu, 1.0f),
            1.0f, FVector(NaN, 0.0, 0.0));
        TestFalse(TEXT("NaN target point rejected"), DispatchCast(BadTarget, Initial, Env).bSuccess);
        TestTrue(TEXT("NaN target did not burn cast id"), FReplayProtection::IsValidCast(BadTarget.GetCastId()));
    }
    {
        FRuneChain Chain;
        Chain.Runes.Add(FRune{ERuneId::Fehu, 1.0f, FVector::ZeroVector});
        Chain.Runes.Add(FRune{ERuneId::Isa, 1.0f, FVector::ZeroVector});
        FCastRequest Overflow(nullptr, ETargetMode::SELF, Chain, 1.0f);
        FFieldState HotInitial = Initial;
        HotInitial.ThermalShockMultiplier = FMax;
        FEnvironmentState E = Env;
        E.MaterialBrittleness = 1.0f;
        const FCastResult R = DispatchCast(Overflow, HotInitial, E);
        TestFalse(TEXT("overflowing thermal shock result rejected"), R.bSuccess);
        TestTrue(TEXT("overflowing cast did not burn id"), FReplayProtection::IsValidCast(Overflow.GetCastId()));
    }
    {
        const TArray<FRune> Chain = MakeSingleRuneChain(ERuneId::Raidho, 1.0f).Runes;
        const FRuneEffectPackage Zero = URuneEffectSolver::ResolvePackage(Chain, Env, FVector::ZeroVector, 0.0f, nullptr);
        TestTrue(TEXT("zero cast direction rejected"), Zero.RejectionReason.Contains(TEXT("direction")));
        const FRuneEffectPackage BadDir = URuneEffectSolver::ResolvePackage(Chain, Env, FVector(NaN, 0.0, 0.0), 0.0f, nullptr);
        TestTrue(TEXT("NaN cast direction rejected"), BadDir.RejectionReason.Contains(TEXT("direction")));
        TestTrue(TEXT("rejected direction has zero velocity delta"), BadDir.VelocityDelta.IsNearlyZero());
        FEnvironmentState BadEnv = Env; BadEnv.MagicBackground = Inf;
        const FRuneEffectPackage BadEnvPkg = URuneEffectSolver::ResolvePackage(Chain, BadEnv, FVector::ForwardVector, 0.0f, nullptr);
        TestTrue(TEXT("Inf environment rejected by solver"), BadEnvPkg.RejectionReason.Contains(TEXT("non-finite")));
    }
    {
        FRuneChain Chain = MakeSingleRuneChain(ERuneId::Fehu, 1.0f);
        FFieldState BadInitial = Initial; BadInitial.Temperature = NaN;
        FFieldState Out; Out.Temperature = 123.0f;
        TestFalse(TEXT("strict matrix rejects NaN initial"), URuneMatrix::TryApplyChain(Chain, BadInitial, Env, Out));
        TestTrue(TEXT("strict rejection leaves Out equal to invalid initial"), FMath::IsNaN(Out.Temperature));
        const FFieldState Unchanged = URuneMatrix::ApplyChain(Chain, BadInitial, Env);
        TestTrue(TEXT("matrix rejects NaN initial before effect"), FMath::IsNaN(Unchanged.Temperature) &&
            Unchanged.Velocity.IsZero());
        FEnvironmentState BadEnv = Env; BadEnv.MaterialBrittleness = NaN;
        TestFalse(TEXT("strict matrix rejects NaN env"), URuneMatrix::TryApplyChain(Chain, Initial, BadEnv, Out));
        TestEqual(TEXT("NaN env leaves initial temperature"), Out.Temperature, Initial.Temperature);
        FRuneChain BadMagnitude = Chain; BadMagnitude.Runes[0].Magnitude = NaN;
        TestFalse(TEXT("strict matrix rejects NaN magnitude"), URuneMatrix::TryApplyChain(BadMagnitude, Initial, Env, Out));
    }
    FReplayProtection::ClearAllCasts();
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
