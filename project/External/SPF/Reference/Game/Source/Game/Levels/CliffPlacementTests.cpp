// Feature 7 (owner decision): the giant cliff towers are REMOVED from the playroom
// ("убрать большие горы, от них пока нет толку"). This test replaces the old
// CliffBesidePlatform placement gate: the room must still build, and NO Prop_Cliff
// actor may exist — neither in the interact-prop list nor anywhere in the world.

#include "Misc/AutomationTest.h"

#include "PlayRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "EngineUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNoBigMountainsTest,
    "Game.Levels.NoBigMountains",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNoBigMountainsTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("NoBigMountains"));
    APlayRoomGameMode* GameMode = World.Get() ? World.Get()->SpawnActor<APlayRoomGameMode>() : nullptr;
    if (!TestNotNull(TEXT("playroom game mode spawned"), GameMode))
    {
        return false;
    }
    GameMode->BuildPlayRoom();
    if (!TestTrue(TEXT("playroom built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }

    // The removal must not empty the room: interact props (trees/stones/props) stay.
    TestTrue(TEXT("room still has interact props"), GameMode->GetProps().Num() > 0);

    int32 CliffCount = 0;
    for (AActor* Prop : GameMode->GetProps())
    {
        if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_Cliff"))))
        {
            ++CliffCount;
        }
    }
    TestEqual(TEXT("no Prop_Cliff in the interact props"), CliffCount, 0);

    // Stronger sweep: a cliff spawned outside Props would still violate the decision.
    int32 WorldCliffCount = 0;
    for (TActorIterator<AActor> It(World.Get()); It; ++It)
    {
        if (It->Tags.Contains(FName(TEXT("Prop_Cliff"))))
        {
            ++WorldCliffCount;
        }
    }
    TestEqual(TEXT("no Prop_Cliff actors anywhere in the world"), WorldCliffCount, 0);
    return true;
}
