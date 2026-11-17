#include "TestRoomGameMode.h"

#include "Characters/EnemyCharacter.h"
#include "Characters/PlayerCharacter.h"
#include "NPC/BasicNPC.h"
#include "Runes/PhysicsRoomGameMode.h"
#include "Runes/RuneVoxelBlock.h"

#include "Engine/World.h"

ATestRoomGameMode::ATestRoomGameMode()
{
    DefaultPawnClass = ATestRoomPlayerCharacter::StaticClass();
    PlayerControllerClass = APhysicsRoomPlayerController::StaticClass();
}

void ATestRoomGameMode::BeginPlay()
{
    Super::BeginPlay();
    SpawnTestRoomActors();
}

void ATestRoomGameMode::SpawnTestRoomActors()
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }

    SpawnedEnemy = World->SpawnActor<AEnemyCharacter>(
        ATestRoomEnemyCharacter::StaticClass(), FVector(300.0f, 0.0f, 100.0f), FRotator::ZeroRotator);
    if (ARuneVoxelBlock* Stone = ARuneVoxelBlock::SpawnVoxelBlock(
            World, FVector(500.0f, -150.0f, 50.0f), EMaterialType::Stone))
    {
        SpawnedBlocks.Add(Stone);
    }

    if (ARuneVoxelBlock* Wood = ARuneVoxelBlock::SpawnVoxelBlock(
            World, FVector(500.0f, 150.0f, 50.0f), EMaterialType::Wood))
    {
        SpawnedBlocks.Add(Wood);
    }

    SpawnedNPC = World->SpawnActor<ABasicNPC>(
        ABasicNPC::StaticClass(), FVector(700.0f, 0.0f, 100.0f), FRotator::ZeroRotator);
}

ARuneVoxelBlock* ATestRoomGameMode::GetSpawnedBlock(int32 Index) const
{
    return SpawnedBlocks.IsValidIndex(Index) ? SpawnedBlocks[Index] : nullptr;
}
