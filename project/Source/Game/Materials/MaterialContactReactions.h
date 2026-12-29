#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MaterialContactReactions.generated.h"

class UMaterialStateComponent;

UCLASS()
class GAME_API UMaterialContactReactions : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Deinitialize() override;

    void ProcessContacts();
    TConstArrayView<TWeakObjectPtr<UMaterialStateComponent>> Materials() const { return RegisteredMaterials; }

    // Component lifecycle hook; keeps every burning state machine ticking.
    void RegisterMaterial(UMaterialStateComponent* Component);
    void UnregisterMaterial(UMaterialStateComponent* Component);

private:
    FTimerHandle TickHandle;
    int32 NextSpreadSource=0;
    TArray<TWeakObjectPtr<UMaterialStateComponent>> RegisteredMaterials;
};
