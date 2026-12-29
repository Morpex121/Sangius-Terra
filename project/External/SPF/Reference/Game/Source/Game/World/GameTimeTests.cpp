// WD0 gates: game time lives in UGameTimeSubsystem, not wall clock.
//
// Fixture reuse, no inventions:
//  - CreatureFightTestFixtures.h FWorld: UNIQUE world name (NAME_None collides
//    on WorldSettings, LevelActor.cpp:586), registered FWorldContext, rooted
//    TStrongObjectPtr, RAII DestroyWorld -> DestroyWorldContext.
//  - StepWorld idiom from CastPresentationTests.cpp:193-199: ++GFrameCounter
//    before every World->Tick, because FTimerManager::Tick early-returns when
//    LastTickedFrame == GFrameCounter (TimerManager.h:466) and World->Tick
//    does not move GFrameCounter itself.
//  - UWorld::BeginPlay dispatches UWorldSubsystem::OnWorldBeginPlay without a
//    GameMode (World.cpp:6166), so the 1 s production timer starts in the
//    fixture; actors get BeginPlay via the fixture helpers.
//
// CANON §11 / LOG-45 pins the day at 86400 s (24 game hours, 1:1 with real time),
// night = second half of the day.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "World/GameTimeSubsystem.h"
#include "Creature/CreatureDropComponent.h"
#include "Creature/CreatureData.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Runes/HealthComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace GameTimeTests
{
    // Small fixed steps so the 1 s timer behaves exactly as in a live world.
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

    static UCreatureDefinition* MakeSolarSteelDefinition()
    {
        UCreatureDefinition* Definition = NewObject<UCreatureDefinition>(GetTransientPackage());
        FCreatureDrop Drop;
        Drop.MaterialId = FName(TEXT("SolarSteel"));
        Drop.Chance = 1.0f;
        Drop.MinCount = 7;
        Drop.MaxCount = 7;
        Definition->Drops.Add(Drop);
        return Definition;
    }

    // Kills a fresh creature and returns its SolarSteel drop (or null).
    static ACreatureMaterialDrop* KillForDrop(UWorld* World, UCreatureDefinition* Definition, AActor*& OutCreature)
    {
        OutCreature = nullptr;
        UHealthComponent* Health = nullptr;
        OutCreature = CreatureFightFixture::SpawnWithHealth(World, FVector::ZeroVector, 100.0f, Health);
        if (!OutCreature || !Health)
        {
            return nullptr;
        }
        // Registering on an actor that already began play routes the
        // component's BeginPlay (Actor.cpp:6444), binding OnDeath -> DropNow.
        CreatureFightFixture::AddComponent<UCreatureDropComponent>(OutCreature,
            [Definition](UCreatureDropComponent* DropComponent)
            {
                DropComponent->Definition = Definition;
            });
        Health->ApplyDamage(Health->MaxHealth);
        for (TActorIterator<ACreatureMaterialDrop> It(World); It; ++It)
        {
            if (It->GetOwner() == OutCreature)
            {
                return *It;
            }
        }
        return nullptr;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FGameTimeAdvancesTest,
    "Game.World.GameTimeAdvances",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGameTimeAdvancesTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld Fixture(TEXT("GameTimeAdvancesWorld"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("game time fixture world created"), World))
    {
        return false;
    }
    UGameTimeSubsystem* GameTime = World->GetSubsystem<UGameTimeSubsystem>();
    if (!TestNotNull(TEXT("game time subsystem exists in the fixture world"), GameTime))
    {
        return false;
    }

    TestEqual(TEXT("clock starts at zero"), GameTime->GameTimeSeconds, 0.0);
    TestEqual(TEXT("day index starts at zero"), GameTime->DayIndex, 0);
    TestFalse(TEXT("world starts in daylight"), GameTime->IsNight());
    TestEqual(TEXT("WD0 default day length is 86400 s (LOG-45 1:1)"), GameTime->DayLengthSeconds, 86400.0f);

    // Production advance is the 1 s timer started in OnWorldBeginPlay: three
    // simulated real seconds must buy ~three game seconds (1:1 conversion).
    // 3.3 s (not 3.0) gives margin past the float boundary of the third timer
    // fire; the +/-0.5 s tolerance still proves 1:1, not a weakened check.
    GameTimeTests::StepWorld(World, 3.3f);
    TestTrue(
        *FString::Printf(TEXT("1 s timer advanced the clock ~3 s after 3 simulated seconds (got %.3f)"), GameTime->GameTimeSeconds),
        GameTime->GameTimeSeconds >= 2.5 && GameTime->GameTimeSeconds <= 3.5);

    const double AfterFirstBatch = GameTime->GameTimeSeconds;
    GameTimeTests::StepWorld(World, 2.0f);
    TestTrue(
        *FString::Printf(TEXT("clock keeps advancing 1:1 with simulated real time (got %.3f)"), GameTime->GameTimeSeconds),
        GameTime->GameTimeSeconds >= AfterFirstBatch + 1.5 && GameTime->GameTimeSeconds <= AfterFirstBatch + 2.5);
    TestFalse(TEXT("five game seconds are still daylight"), GameTime->IsNight());
    TestEqual(TEXT("timer advance stays inside day zero"), GameTime->DayIndex, 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FGameTimeDayNightCycleTest,
    "Game.World.DayNightCycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGameTimeDayNightCycleTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld Fixture(TEXT("GameTimeDayNightWorld"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("day/night fixture world created"), World))
    {
        return false;
    }
    UGameTimeSubsystem* GameTime = World->GetSubsystem<UGameTimeSubsystem>();
    if (!TestNotNull(TEXT("game time subsystem exists"), GameTime))
    {
        return false;
    }

    int32 DayChangeCount = 0;
    int32 LastBroadcastDay = -1;
    GameTime->OnDayChanged.AddLambda([&DayChangeCount, &LastBroadcastDay](int32 NewDayIndex)
    {
        ++DayChangeCount;
        LastBroadcastDay = NewDayIndex;
    });

    TestTrue(TEXT("t=0 is day"), GameTime->IsDay());
    TestFalse(TEXT("t=0 is not night"), GameTime->IsNight());

    GameTime->AdvanceGameTime(43199.0f);
    TestFalse(TEXT("t=43199 is still day (first half of the 86400 s day)"), GameTime->IsNight());
    TestEqual(TEXT("no day boundary crossed yet"), DayChangeCount, 0);

    GameTime->AdvanceGameTime(1.0f);
    TestTrue(TEXT("t=43200 starts night (second half of the day)"), GameTime->IsNight());
    TestFalse(TEXT("night is not day"), GameTime->IsDay());
    TestEqual(TEXT("night stays inside day zero"), GameTime->DayIndex, 0);
    TestEqual(TEXT("nightfall does not fire OnDayChanged"), DayChangeCount, 0);

    GameTime->AdvanceGameTime(43199.0f);
    TestTrue(TEXT("t=86399 is still night"), GameTime->IsNight());

    GameTime->AdvanceGameTime(1.0f);
    TestTrue(TEXT("t=86400 is day again"), GameTime->IsDay());
    TestEqual(TEXT("day index rolled to one"), GameTime->DayIndex, 1);
    TestEqual(TEXT("dawn fired OnDayChanged exactly once"), DayChangeCount, 1);
    TestEqual(TEXT("OnDayChanged reports the new day index"), LastBroadcastDay, 1);

    GameTime->AdvanceGameTime(172800.0f);
    TestEqual(TEXT("skipping two days lands on day three"), GameTime->DayIndex, 3);
    TestEqual(TEXT("multi-day advance broadcasts once with the final index"), DayChangeCount, 2);
    TestEqual(TEXT("broadcast carries the final day index"), LastBroadcastDay, 3);
    TestTrue(TEXT("t=259200 is day"), GameTime->IsDay());

    GameTime->AdvanceGameTime(-100.0f);
    GameTime->AdvanceGameTime(0.0f);
    TestEqual(TEXT("non-positive advances are ignored"), GameTime->GameTimeSeconds, 259200.0);
    TestEqual(TEXT("ignored advances do not fire OnDayChanged"), DayChangeCount, 2);

    // DayLengthSeconds is EditAnywhere: a short day must reshape the cycle.
    GameTime->DayLengthSeconds = 10.0f;
    GameTime->AdvanceGameTime(5.0f);
    TestTrue(TEXT("t=259205 with a 10 s day is night (phase 5 >= 5)"), GameTime->IsNight());
    TestEqual(TEXT("day index recomputed against the new day length"), GameTime->DayIndex, 25920);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FCreatureDropDaylightGameTimeTest,
    "Game.Creature.DropDaylightGameTime",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCreatureDropDaylightGameTimeTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld Fixture(TEXT("DropDaylightGameTimeWorld"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("daylight drop fixture world created"), World))
    {
        return false;
    }
    UGameTimeSubsystem* GameTime = World->GetSubsystem<UGameTimeSubsystem>();
    if (!TestNotNull(TEXT("game time subsystem exists"), GameTime))
    {
        return false;
    }
    TestEqual(
        TEXT("SolarSteel resolves to the canonical DaylightOnly constraint"),
        static_cast<int32>(UCreatureDropConstraintLibrary::ResolveConstraint(FName(TEXT("SolarSteel")))),
        static_cast<int32>(EProcessingConstraint::DaylightOnly));

    UCreatureDefinition* Definition = GameTimeTests::MakeSolarSteelDefinition();

    // Day kill at t=0: full drop. All three kills happen inside one real-time
    // 120 s stub window, so the day/night/day difference below can only come
    // from game time, not from FPlatformTime.
    AActor* DayCreature = nullptr;
    ACreatureMaterialDrop* DayDrop = GameTimeTests::KillForDrop(World, Definition, DayCreature);
    if (TestNotNull(TEXT("daylight kill spawns a SolarSteel drop"), DayDrop))
    {
        TestEqual(TEXT("daylight drop grants the full count"), DayDrop->Count, 7);
        TestFalse(TEXT("daylight drop is not raw fallback"), DayDrop->bRawFallback);
        TestEqual(TEXT("daylight drop keeps its material identity"), DayDrop->MaterialId, FName(TEXT("SolarSteel")));
    }

    GameTime->AdvanceGameTime(43200.0f);
    TestTrue(TEXT("t=43200 is night"), GameTime->IsNight());
    AActor* NightCreature = nullptr;
    ACreatureMaterialDrop* NightDrop = GameTimeTests::KillForDrop(World, Definition, NightCreature);
    if (TestNotNull(TEXT("night kill still spawns a SolarSteel drop"), NightDrop))
    {
        TestEqual(TEXT("night drop falls back to one raw unit"), NightDrop->Count, 1);
        TestTrue(TEXT("night drop is marked raw fallback"), NightDrop->bRawFallback);
    }

    GameTime->AdvanceGameTime(43200.0f);
    TestFalse(TEXT("t=86400 is day again"), GameTime->IsNight());
    TestEqual(TEXT("second day reached"), GameTime->DayIndex, 1);
    AActor* SecondDayCreature = nullptr;
    ACreatureMaterialDrop* SecondDayDrop = GameTimeTests::KillForDrop(World, Definition, SecondDayCreature);
    if (TestNotNull(TEXT("next-day kill spawns a SolarSteel drop"), SecondDayDrop))
    {
        TestEqual(TEXT("next-day drop grants the full count again"), SecondDayDrop->Count, 7);
        TestFalse(TEXT("next-day drop is not raw fallback"), SecondDayDrop->bRawFallback);
    }

    // World-less legacy path must keep the old stub behavior, not crash.
    const double StubNow = FPlatformTime::Seconds();
    const bool bStubDay = StubNow - FMath::FloorToDouble(StubNow / 120.0) * 120.0 < 60.0;
    TestTrue(
        TEXT("world-less DaylightOnly keeps the legacy real-time stub fallback"),
        UCreatureDropComponent::IsConstraintSatisfied(EProcessingConstraint::DaylightOnly, nullptr) == bStubDay);

    if (DayDrop) { DayDrop->Destroy(); }
    if (NightDrop) { NightDrop->Destroy(); }
    if (SecondDayDrop) { SecondDayDrop->Destroy(); }
    if (DayCreature) { DayCreature->Destroy(); }
    if (NightCreature) { NightCreature->Destroy(); }
    if (SecondDayCreature) { SecondDayCreature->Destroy(); }
    return true;
}

#endif
