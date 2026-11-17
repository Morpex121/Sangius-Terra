#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "PhysicsTestGameMode.generated.h"

UCLASS()
class GAME_API APhysicsTestGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    APhysicsTestGameMode();

protected:
    virtual void BeginPlay() override;

private:
    void EnsurePhysicsRoom();
};
