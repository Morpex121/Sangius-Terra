// StatusEffectComponent: simplified wrapper for common status effects.
// Uses GameplayTags for identification. Not a full GAS wrapper.
// Designed for Phase 1 where full ASC integration is overkill.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "StatusEffectComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnStatusApplied, FGameplayTag, StatusTag, float, Duration);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStatusRemoved, FGameplayTag, StatusTag);

UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class GAME_API UStatusEffectComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UStatusEffectComponent();
    bool FramePlayer(class UTerraSystemsSave& Save,bool Loading);
    void AdvanceEffects(float Seconds);

    /** Apply a status effect with a duration in seconds. 0 = instant. */
    UFUNCTION(BlueprintCallable, Category = "Status")
    void ApplyStatus(FGameplayTag StatusTag, float Duration);

    /** Remove a status effect early. */
    UFUNCTION(BlueprintCallable, Category = "Status")
    void RemoveStatus(FGameplayTag StatusTag);

    /** Check if a status is currently active. */
    UFUNCTION(BlueprintPure, Category = "Status")
    bool HasStatus(FGameplayTag StatusTag) const;

    /** Get remaining duration for a status. 0 if not active. */
    UFUNCTION(BlueprintPure, Category = "Status")
    float GetRemainingDuration(FGameplayTag StatusTag) const;

    UPROPERTY(BlueprintAssignable, Category = "Status")
    FOnStatusApplied OnStatusApplied;

    UPROPERTY(BlueprintAssignable, Category = "Status")
    FOnStatusRemoved OnStatusRemoved;

protected:
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
    /** Active status effects with remaining time. */
    UPROPERTY(VisibleAnywhere, Category = "Status")
    TMap<FGameplayTag, float> ActiveEffects;

    /** Whether tick should run. Only when any effect is active. */
    bool bNeedsTick = false;
};
