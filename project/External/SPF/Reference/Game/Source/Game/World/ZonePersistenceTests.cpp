// WD3 gates: zone persistence (CANON §11, planet blocker).
//
// CANON_CLARIFICATION (user, 2026-11-19): Forgetfulness comes ONLY from player
// action — never from a timer or N game days. ZonePersistsAcrossDays proves
// game time alone never erases traces; ZoneForgetsOnPlayerAction proves the
// explicit ForgetZone player-action hook erases memory AND slot. Wiring
// ForgetZone to real gameplay actions is FOLLOWUP (outside World/*).
//
// Fixture reuse, no inventions: CreatureFightFixture::FWorld (unique world
// name — NAME_None collides, LevelActor.cpp:586; registered FWorldContext;
// RAII DestroyWorld -> DestroyWorldContext). ++GFrameCounter before every
// World->Tick (GameTimeTests.cpp StepWorld idiom, TimerManager.h:466).
// Save slots are UGameplayStatics file slots in Saved/SaveGames; GUID-unique
// zone ids + FZoneSlotGuard teardown (DeleteGameInSlot) keep real saves clean.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "World/ZoneStateSubsystem.h"
#include "World/ZoneSaveGame.h"
#include "World/GameTimeSubsystem.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ZonePersistenceTests
{
    static void StepWorld(UWorld* World, float Seconds)
    {
        constexpr float Dt = 0.05f;
        const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
        for (int32 Step = 0; Step < Steps; ++Step)
        {
            ++GFrameCounter;
            World->Tick(ELevelTick::LEVELTICK_All, Dt);
        }
    }

    static FName MakeUniqueZoneId(const TCHAR* Prefix)
    {
        return FName(*FString::Printf(TEXT("%s_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    }

    // RAII slot cleanup: runs even on early test failure, never touches slots
    // it did not register.
    struct FZoneSlotGuard
    {
        TArray<FString> Slots;
        void Add(FName ZoneId) { Slots.Add(UZoneSaveGame::ZoneSlotName(ZoneId)); }
        ~FZoneSlotGuard()
        {
            for (const FString& Slot : Slots)
            {
                UGameplayStatics::DeleteGameInSlot(Slot, 0);
            }
        }
    };

    static FZoneChangeRecord MakeRecord(FName TargetId, EZoneChangeType Type, FName MaterialId,
        const FVector& Position, const FIntVector& Cell)
    {
        FZoneChangeRecord Record;
        Record.TargetId = TargetId;
        Record.ChangeType = Type;
        Record.MaterialId = MaterialId;
        Record.Position = Position;
        Record.VoxelCell = Cell;
        return Record;
    }

    static bool RecordsEqual(const FZoneChangeRecord& A, const FZoneChangeRecord& B)
    {
        return A.TargetId == B.TargetId && A.ChangeType == B.ChangeType
            && A.MaterialId == B.MaterialId && A.Position == B.Position && A.VoxelCell == B.VoxelCell;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FZoneRemembersTest,
    "Game.World.ZoneRemembers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FZoneRemembersTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace ZonePersistenceTests;
    FZoneSlotGuard Guard;
    const FName ZoneId = MakeUniqueZoneId(TEXT("WD3Remembers"));
    Guard.Add(ZoneId);
    const FString Slot = UZoneSaveGame::ZoneSlotName(ZoneId);
    const FZoneChangeRecord Record = MakeRecord(FName(TEXT("RuneVoxelBlock_01")),
        EZoneChangeType::Destroyed, FName(TEXT("Stone")), FVector(100.0, 200.0, 30.0), FIntVector(3, 4, 5));

    {
        CreatureFightFixture::FWorld WorldA(TEXT("WD3ZoneRemembersWorldA"));
        UZoneStateSubsystem* Zones = WorldA.Get() ? WorldA.Get()->GetSubsystem<UZoneStateSubsystem>() : nullptr;
        if (!TestNotNull(TEXT("zone state subsystem exists in world A"), Zones))
        {
            return false;
        }
        Zones->RecordZoneChange(ZoneId, Record);
        const TArray<FZoneChangeRecord> Memory = Zones->GetZoneChanges(ZoneId);
        if (!TestEqual(TEXT("destruction remembered in memory"), Memory.Num(), 1))
        {
            return false;
        }
        TestTrue(TEXT("record keeps every field"), RecordsEqual(Memory[0], Record));
        TestTrue(TEXT("change auto-saved to the zone slot"), UGameplayStatics::DoesSaveGameExist(Slot, 0));
        TestTrue(TEXT("explicit SaveZone flush succeeds"), Zones->SaveZone(ZoneId));

        // Prove the DISK payload, not just memory: a fresh load of the slot
        // must carry the same record.
        UZoneSaveGame* DiskSave = Cast<UZoneSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
        if (!TestNotNull(TEXT("zone slot loads back as UZoneSaveGame"), DiskSave))
        {
            return false;
        }
        const FZoneChangeRecordList* DiskEntry = DiskSave->Zones.Find(ZoneId);
        const TArray<FZoneChangeRecord>* DiskChanges = DiskEntry ? &DiskEntry->Records : nullptr;
        if (!TestNotNull(TEXT("slot carries the zone entry"), DiskChanges))
        {
            return false;
        }
        TestEqual(TEXT("slot stores exactly one change"), DiskChanges->Num(), 1);
        TestTrue(TEXT("serialized record matches the original"), RecordsEqual((*DiskChanges)[0], Record));
    } // world A destroyed: subsystem memory is gone, the slot must survive

    {
        CreatureFightFixture::FWorld WorldB(TEXT("WD3ZoneRemembersWorldB"));
        UZoneStateSubsystem* Zones = WorldB.Get() ? WorldB.Get()->GetSubsystem<UZoneStateSubsystem>() : nullptr;
        if (!TestNotNull(TEXT("zone state subsystem exists in world B"), Zones))
        {
            return false;
        }
        TestEqual(TEXT("reloaded world starts with empty zone memory"), Zones->GetZoneChanges(ZoneId).Num(), 0);
        if (!TestTrue(TEXT("RestoreZone finds the survived slot"), Zones->RestoreZone(ZoneId)))
        {
            return false;
        }
        const TArray<FZoneChangeRecord> Restored = Zones->GetZoneChanges(ZoneId);
        if (!TestEqual(TEXT("destruction survived the reload"), Restored.Num(), 1))
        {
            return false;
        }
        TestTrue(TEXT("restored record keeps every field"), RecordsEqual(Restored[0], Record));
        TestEqual(TEXT("ApplyToWorld hook ran for the restored change"), Zones->AppliedChangeTotal, 1);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FZonePersistsAcrossDaysTest,
    "Game.World.ZonePersistsAcrossDays",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FZonePersistsAcrossDaysTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace ZonePersistenceTests;
    FZoneSlotGuard Guard;
    const FName ZoneId = MakeUniqueZoneId(TEXT("WD3Persists"));
    Guard.Add(ZoneId);
    const FString Slot = UZoneSaveGame::ZoneSlotName(ZoneId);

    CreatureFightFixture::FWorld Fixture(TEXT("WD3ZonePersistsWorld"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("persistence fixture world created"), World))
    {
        return false;
    }
    UZoneStateSubsystem* Zones = World->GetSubsystem<UZoneStateSubsystem>();
    UGameTimeSubsystem* GameTime = World->GetSubsystem<UGameTimeSubsystem>();
    if (!TestNotNull(TEXT("zone state subsystem exists"), Zones) || !TestNotNull(TEXT("WD0 clock exists"), GameTime))
    {
        return false;
    }

    const FZoneChangeRecord Record = MakeRecord(FName(TEXT("RuneVoxelBlock_02")),
        EZoneChangeType::Destroyed, FName(TEXT("Stone")), FVector(50.0, 60.0, 0.0), FIntVector(1, 2, 3));
    Zones->RecordZoneChange(ZoneId, Record);

    // Real simulated seconds tick the WD0 timer; nothing may be forgotten.
    StepWorld(World, 2.0f);
    TestEqual(TEXT("two real seconds stay inside day zero"), GameTime->DayIndex, 0);
    TestEqual(TEXT("zone still remembered after live ticking"), Zones->GetZoneChanges(ZoneId).Num(), 1);

    // CANON_CLARIFICATION (user, 2026-11-19): time alone NEVER forgets.
    GameTime->AdvanceGameTime(30.0f * GameTime->DayLengthSeconds);
    TestEqual(TEXT("clock advanced thirty game days"), GameTime->DayIndex, 30);
    TestEqual(TEXT("zone NOT forgotten after 30 game days"), Zones->GetZoneChanges(ZoneId).Num(), 1);
    TestTrue(TEXT("slot intact after 30 game days"), UGameplayStatics::DoesSaveGameExist(Slot, 0));

    GameTime->AdvanceGameTime(365.0f * GameTime->DayLengthSeconds);
    TestEqual(TEXT("clock advanced a full game year"), GameTime->DayIndex, 395);
    const TArray<FZoneChangeRecord> AfterYear = Zones->GetZoneChanges(ZoneId);
    if (!TestEqual(TEXT("zone NOT forgotten after 395 game days"), AfterYear.Num(), 1))
    {
        return false;
    }
    TestTrue(TEXT("record unchanged after a game year"), RecordsEqual(AfterYear[0], Record));
    TestTrue(TEXT("slot intact after a game year"), UGameplayStatics::DoesSaveGameExist(Slot, 0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FZoneForgetsOnPlayerActionTest,
    "Game.World.ZoneForgetsOnPlayerAction",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FZoneForgetsOnPlayerActionTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace ZonePersistenceTests;
    FZoneSlotGuard Guard;
    const FName ZoneId = MakeUniqueZoneId(TEXT("WD3Forgets"));
    Guard.Add(ZoneId);
    const FString Slot = UZoneSaveGame::ZoneSlotName(ZoneId);

    CreatureFightFixture::FWorld Fixture(TEXT("WD3ZoneForgetsWorld"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("forgetfulness fixture world created"), World))
    {
        return false;
    }
    UZoneStateSubsystem* Zones = World->GetSubsystem<UZoneStateSubsystem>();
    UGameTimeSubsystem* GameTime = World->GetSubsystem<UGameTimeSubsystem>();
    if (!TestNotNull(TEXT("zone state subsystem exists"), Zones) || !TestNotNull(TEXT("WD0 clock exists"), GameTime))
    {
        return false;
    }

    const FZoneChangeRecord Record = MakeRecord(FName(TEXT("RuneVoxelBlock_03")),
        EZoneChangeType::Destroyed, FName(TEXT("Stone")), FVector(10.0, 20.0, 0.0), FIntVector(0, 0, 1));
    Zones->RecordZoneChange(ZoneId, Record);
    // Latest state wins per named target: re-recording replaces, not appends.
    Zones->RecordZoneChange(ZoneId, MakeRecord(FName(TEXT("RuneVoxelBlock_03")),
        EZoneChangeType::Transformed, FName(TEXT("Wood")), FVector(10.0, 20.0, 0.0), FIntVector(0, 0, 1)));
    TestEqual(TEXT("same target keeps a single latest-state record"), Zones->GetZoneChanges(ZoneId).Num(), 1);
    TestTrue(TEXT("slot exists before the player action"), UGameplayStatics::DoesSaveGameExist(Slot, 0));

    // The player action itself (gameplay-hook wiring is FOLLOWUP): the ONLY
    // path to Forgetfulness (CANON_CLARIFICATION, user 2026-11-19).
    Zones->ForgetZone(ZoneId);
    TestEqual(TEXT("player action erased zone memory"), Zones->GetZoneChanges(ZoneId).Num(), 0);
    TestFalse(TEXT("player action deleted the zone slot"), UGameplayStatics::DoesSaveGameExist(Slot, 0));
    TestTrue(TEXT("deleted slot no longer loads"), UGameplayStatics::LoadGameFromSlot(Slot, 0) == nullptr);

    // Time must not resurrect or re-erase anything after the action.
    GameTime->AdvanceGameTime(10.0f * GameTime->DayLengthSeconds);
    TestEqual(TEXT("zone stays forgotten across days"), Zones->GetZoneChanges(ZoneId).Num(), 0);
    TestFalse(TEXT("slot stays deleted across days"), UGameplayStatics::DoesSaveGameExist(Slot, 0));

    // A forgotten zone can be remembered again by new changes.
    Zones->RecordZoneChange(ZoneId, Record);
    TestEqual(TEXT("zone remembered again after new change"), Zones->GetZoneChanges(ZoneId).Num(), 1);
    TestTrue(TEXT("slot recreated by the new change"), UGameplayStatics::DoesSaveGameExist(Slot, 0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FZoneIsolationTest,
    "Game.World.ZoneIsolation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FZoneIsolationTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace ZonePersistenceTests;
    FZoneSlotGuard Guard;
    const FName ZoneA = MakeUniqueZoneId(TEXT("WD3IsoA"));
    const FName ZoneB = MakeUniqueZoneId(TEXT("WD3IsoB"));
    Guard.Add(ZoneA);
    Guard.Add(ZoneB);
    const FString SlotA = UZoneSaveGame::ZoneSlotName(ZoneA);
    const FString SlotB = UZoneSaveGame::ZoneSlotName(ZoneB);
    const FZoneChangeRecord RecordA = MakeRecord(FName(TEXT("Block_A")),
        EZoneChangeType::Destroyed, FName(TEXT("Stone")), FVector(100.0, 0.0, 0.0), FIntVector(1, 0, 0));
    const FZoneChangeRecord RecordB = MakeRecord(FName(TEXT("Object_B")),
        EZoneChangeType::Created, FName(TEXT("Wood")), FVector(0.0, 200.0, 0.0), FIntVector(0, 0, 0));

    {
        CreatureFightFixture::FWorld Fixture(TEXT("WD3ZoneIsolationWorld"));
        UWorld* World = Fixture.Get();
        UZoneStateSubsystem* Zones = World ? World->GetSubsystem<UZoneStateSubsystem>() : nullptr;
        if (!TestNotNull(TEXT("zone state subsystem exists"), Zones))
        {
            return false;
        }
        Zones->RecordZoneChange(ZoneA, RecordA);
        Zones->RecordZoneChange(ZoneB, RecordB);

        const TArray<FZoneChangeRecord> ChangesA = Zones->GetZoneChanges(ZoneA);
        const TArray<FZoneChangeRecord> ChangesB = Zones->GetZoneChanges(ZoneB);
        if (!TestEqual(TEXT("zone A holds exactly its own change"), ChangesA.Num(), 1)
            || !TestEqual(TEXT("zone B holds exactly its own change"), ChangesB.Num(), 1))
        {
            return false;
        }
        TestTrue(TEXT("zone A record is A's"), RecordsEqual(ChangesA[0], RecordA));
        TestTrue(TEXT("zone B record is B's"), RecordsEqual(ChangesB[0], RecordB));
        TestTrue(TEXT("zone A slot exists"), UGameplayStatics::DoesSaveGameExist(SlotA, 0));
        TestTrue(TEXT("zone B slot exists"), UGameplayStatics::DoesSaveGameExist(SlotB, 0));
        TestFalse(TEXT("SaveZone refuses an unknown zone"), Zones->SaveZone(MakeUniqueZoneId(TEXT("WD3Unknown"))));

        // Player action forgets A only; B must be untouched in memory AND disk.
        Zones->ForgetZone(ZoneA);
        TestEqual(TEXT("zone A memory erased"), Zones->GetZoneChanges(ZoneA).Num(), 0);
        TestFalse(TEXT("zone A slot deleted"), UGameplayStatics::DoesSaveGameExist(SlotA, 0));
        TestEqual(TEXT("zone B memory untouched"), Zones->GetZoneChanges(ZoneB).Num(), 1);
        TestTrue(TEXT("zone B slot untouched"), UGameplayStatics::DoesSaveGameExist(SlotB, 0));
    }

    {
        CreatureFightFixture::FWorld Reloaded(TEXT("WD3ZoneIsolationReload"));
        UWorld* World = Reloaded.Get();
        UZoneStateSubsystem* Zones = World ? World->GetSubsystem<UZoneStateSubsystem>() : nullptr;
        if (!TestNotNull(TEXT("zone state subsystem exists after reload"), Zones))
        {
            return false;
        }
        TestFalse(TEXT("forgotten zone A does not restore"), Zones->RestoreZone(ZoneA));
        TestEqual(TEXT("zone A stays empty after reload"), Zones->GetZoneChanges(ZoneA).Num(), 0);
        if (!TestTrue(TEXT("zone B restores independently"), Zones->RestoreZone(ZoneB)))
        {
            return false;
        }
        const TArray<FZoneChangeRecord> RestoredB = Zones->GetZoneChanges(ZoneB);
        if (!TestEqual(TEXT("zone B restored its single change"), RestoredB.Num(), 1))
        {
            return false;
        }
        TestTrue(TEXT("zone B restored record is B's"), RecordsEqual(RestoredB[0], RecordB));
        TestEqual(TEXT("zone A still absent from memory"), Zones->GetZoneChanges(ZoneA).Num(), 0);
    }
    return true;
}

// Gate C: unified per-body container + SchemaVersion round-trip through the
// production save-slot path (pre-WD3, no legacy saves to migrate).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZoneBodyStateRoundTripTest,
    "Game.World.ZoneBodyStateRoundTrip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FZoneBodyStateRoundTripTest::RunTest(const FString& Parameters)
{
    using namespace ZonePersistenceTests;
    FZoneSlotGuard Guard;
    const FName ZoneId = MakeUniqueZoneId(TEXT("WD3Body"));
    Guard.Add(ZoneId);
    const FString Slot = UZoneSaveGame::ZoneSlotName(ZoneId);

    UZoneSaveGame* Save = NewObject<UZoneSaveGame>();
    Save->SchemaVersion = 1;
    FBodyStateContainer Body;
    Body.StoredCharge = 7.5f;
    Body.Humidity = 0.4f;
    Body.TemperatureK = 493.15f;
    Body.SurfaceTemperatureK = 480.f;
    Body.CoreTemperatureK = 470.f;
    Body.EMFields.Add(FName(TEXT("ElectricPotential")), 12.f);
    Body.EMFields.Add(FName(TEXT("MagneticField")), 3.f);
    Body.InjectionJBySource.Add(FName(TEXT("Cast")), 2500.f);
    Body.InjectionJBySource.Add(FName(TEXT("Supernova")), 900.f);
    Save->Bodies.Add(FName(TEXT("Body_0")), Body);

    if (!TestTrue(TEXT("save slot written"), UGameplayStatics::SaveGameToSlot(Save, Slot, 0)))
    {
        return false;
    }
    USaveGame* Loaded = UGameplayStatics::LoadGameFromSlot(Slot, 0);
    UZoneSaveGame* Restored = Cast<UZoneSaveGame>(Loaded);
    if (!TestNotNull(TEXT("save slot loaded as UZoneSaveGame"), Restored))
    {
        return false;
    }
    TestTrue(TEXT("SchemaVersion >= 1"), Restored->SchemaVersion >= 1);
    const FBodyStateContainer* Got = Restored->Bodies.Find(FName(TEXT("Body_0")));
    if (!TestNotNull(TEXT("per-body container round-trips"), Got))
    {
        return false;
    }
    TestEqual(TEXT("charge round-trips"), Got->StoredCharge, Body.StoredCharge, 1e-4f);
    TestEqual(TEXT("humidity round-trips"), Got->Humidity, Body.Humidity, 1e-4f);
    TestEqual(TEXT("SI temperature round-trips"), Got->TemperatureK, Body.TemperatureK, 1e-4f);
    TestEqual(TEXT("surface temperature round-trips"), Got->SurfaceTemperatureK, Body.SurfaceTemperatureK, 1e-4f);
    TestEqual(TEXT("core temperature round-trips"), Got->CoreTemperatureK, Body.CoreTemperatureK, 1e-4f);
    TestEqual(TEXT("EM field count round-trips"), Got->EMFields.Num(), Body.EMFields.Num());
    TestEqual(TEXT("EM ElectricPotential round-trips"), *Got->EMFields.Find(FName(TEXT("ElectricPotential"))), 12.f, 1e-4f);
    TestEqual(TEXT("injection source count round-trips"), Got->InjectionJBySource.Num(), Body.InjectionJBySource.Num());
    TestEqual(TEXT("Cast injection round-trips"), *Got->InjectionJBySource.Find(FName(TEXT("Cast"))), 2500.f, 1e-4f);
    TestEqual(TEXT("Supernova injection round-trips"), *Got->InjectionJBySource.Find(FName(TEXT("Supernova"))), 900.f, 1e-4f);
    return true;
}

#endif
