#pragma once

#include "CoreMinimal.h"
#include "Characters/EnemyCharacter.h"
#include "Characters/PlayerCharacter.h"
#include "GameFramework/GameModeBase.h"
#include "TestRoomGameMode.generated.h"

class APhysicsRoomPlayerController;
class ARuneVoxelBlock;
class ABasicNPC;

UCLASS()
class GAME_API ATestRoomEnemyCharacter : public AEnemyCharacter
{
    GENERATED_BODY()
};

UCLASS()
class GAME_API ATestRoomPlayerCharacter : public APlayerCharacter
{
    GENERATED_BODY()
};

UCLASS()
class GAME_API ATestRoomGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    ATestRoomGameMode();

    virtual void BeginPlay() override;
    void SpawnTestRoomActors();

    UFUNCTION(BlueprintPure, Category = "Test Room")
    AEnemyCharacter* GetSpawnedEnemy() const { return SpawnedEnemy; }

    UFUNCTION(BlueprintPure, Category = "Test Room")
    TSubclassOf<APawn> GetConfiguredPlayerPawnClass() const { return DefaultPawnClass; }

    UFUNCTION(BlueprintPure, Category = "Test Room")
    int32 GetSpawnedBlockCount() const { return SpawnedBlocks.Num(); }

    UFUNCTION(BlueprintPure, Category = "Test Room")
    ARuneVoxelBlock* GetSpawnedBlock(int32 Index) const;

    UFUNCTION(BlueprintPure, Category = "Test Room")
    ABasicNPC* GetSpawnedNPC() const { return SpawnedNPC; }

private:
    UPROPERTY(Transient)
    TObjectPtr<AEnemyCharacter> SpawnedEnemy;

    UPROPERTY(Transient)
    TObjectPtr<ABasicNPC> SpawnedNPC;

    UPROPERTY(Transient)
    TArray<TObjectPtr<ARuneVoxelBlock>> SpawnedBlocks;
};
