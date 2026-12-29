#include "TestRoomGameMode.h"

#include "Characters/PlayerCharacter.h"
#include "Misc/AutomationTest.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTestRoomGameModeTest,
    "Game.Levels.TestRoom",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTestRoomGameModeTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Test world created"), World))
    {
        return false;
    }

    ATestRoomGameMode* GameMode = World->SpawnActor<ATestRoomGameMode>();
    if (!TestNotNull(TEXT("Test room game mode created"), GameMode))
    {
        World->DestroyWorld(false);
        return false;
    }

    GameMode->SpawnTestRoomActors();

    TestTrue(TEXT("Player pawn class configured"),
        GameMode->GetConfiguredPlayerPawnClass().Get() == ATestRoomPlayerCharacter::StaticClass());
    TestNotNull(TEXT("Enemy spawned"), GameMode->GetSpawnedEnemy());
    TestEqual(TEXT("Exactly two rune blocks spawned"), GameMode->GetSpawnedBlockCount(), 2);
    TestNotNull(TEXT("Stone block spawned"), GameMode->GetSpawnedBlock(0));
    TestNotNull(TEXT("Wood block spawned"), GameMode->GetSpawnedBlock(1));

    World->DestroyWorld(false);
    return true;
}
