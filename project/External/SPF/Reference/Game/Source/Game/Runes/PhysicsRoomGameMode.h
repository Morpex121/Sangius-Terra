#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "PhysicsRoomGameMode.generated.h"

/** Dedicated SI stand controller: runtime contexts, never the template disk contexts. */
UCLASS()
class GAME_API APhysicsRoomPlayerController : public APlayerController
{
    GENERATED_BODY()
protected:
    virtual void SetupInputComponent() override;
    virtual void OnPossess(APawn* InPawn) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    void ApplyGameplayInputContexts();

    UPROPERTY(Transient)
    TArray<TObjectPtr<class UInputMappingContext>> GameplayContexts;
};

/** Map-only override; preserves the existing character and its animation/event handlers. */
UCLASS()
class GAME_API APhysicsRoomGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    APhysicsRoomGameMode();
};
