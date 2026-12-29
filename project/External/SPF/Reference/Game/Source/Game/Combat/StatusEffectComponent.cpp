#include "StatusEffectComponent.h"

UStatusEffectComponent::UStatusEffectComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    bNeedsTick = false;
}

void UStatusEffectComponent::ApplyStatus(FGameplayTag StatusTag, float Duration)
{
    if (!StatusTag.IsValid()) { return; }

    // Refresh or add
    ActiveEffects.Add(StatusTag, Duration);

    // Enable tick only while we have active effects
    if (!bNeedsTick)
    {
        bNeedsTick = true;
        SetComponentTickEnabled(true);
    }

    OnStatusApplied.Broadcast(StatusTag, Duration);
}

void UStatusEffectComponent::RemoveStatus(FGameplayTag StatusTag)
{
    if (ActiveEffects.Remove(StatusTag) > 0)
    {
        OnStatusRemoved.Broadcast(StatusTag);
    }

    if (ActiveEffects.Num() == 0 && bNeedsTick)
    {
        bNeedsTick = false;
        SetComponentTickEnabled(false);
    }
}

bool UStatusEffectComponent::HasStatus(FGameplayTag StatusTag) const
{
    return ActiveEffects.Contains(StatusTag);
}

float UStatusEffectComponent::GetRemainingDuration(FGameplayTag StatusTag) const
{
    const float* Found = ActiveEffects.Find(StatusTag);
    return Found ? *Found : 0.0f;
}

void UStatusEffectComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

    // Decrement all active effects
    TArray<FGameplayTag> ToRemove;
    for (auto& Pair : ActiveEffects)
    {
        Pair.Value -= DeltaTime;
        if (Pair.Value <= 0.0f)
        {
            ToRemove.Add(Pair.Key);
        }
    }

    for (const FGameplayTag& Tag : ToRemove)
    {
        ActiveEffects.Remove(Tag);
        OnStatusRemoved.Broadcast(Tag);
    }

    // Disable tick when no effects remain
    if (ActiveEffects.Num() == 0 && bNeedsTick)
    {
        bNeedsTick = false;
        SetComponentTickEnabled(false);
    }
}
