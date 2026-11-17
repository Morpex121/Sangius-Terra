#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ThermalPropagationSubsystem.generated.h"

class UMaterialStateComponent;

UCLASS()
class GAME_API UThermalPropagationSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Deinitialize() override;

    void PropagateHeat();

private:
    void ApplyPair(UMaterialStateComponent* A, UMaterialStateComponent* B, float DeltaSeconds);

    FTimerHandle TickHandle;
};
