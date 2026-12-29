#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "PhysicsRoomLifecycleSubsystem.generated.h"

UCLASS()
class GAME_API UPhysicsRoomLifecycleSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
    void AttemptRoomSpawn();
    bool IsPhysicsTestMap() const;

    FTimerHandle SpawnTimer;
    int32 AttemptCount = 0;
    bool bSpawned = false;
};
