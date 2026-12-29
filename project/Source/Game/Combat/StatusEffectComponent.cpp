#include "StatusEffectComponent.h"
#include "Creature/CreatureGameplayTags.h"
#include "Runes/HealthComponent.h"
#include "World/TerraSystemsSave.h"
#include "World/TerraWorldFrame.h"
#include "GameFramework/Pawn.h"

UStatusEffectComponent::UStatusEffectComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    bNeedsTick = false;
}

void UStatusEffectComponent::ApplyStatus(FGameplayTag StatusTag, float Duration)
{
    if (!StatusTag.IsValid() || !FMath::IsFinite(Duration) || Duration<0.f) { return; }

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

    const auto* Pawn=Cast<APawn>(GetOwner());
    if(Pawn && Pawn->IsPlayerControlled() && FTerraWorldFrame::Get(GetWorld())) return;
    AdvanceEffects(DeltaTime);
}

bool UStatusEffectComponent::FramePlayer(UTerraSystemsSave& Save,bool Loading)
{
    auto* Health=GetOwner()->FindComponentByClass<UHealthComponent>();
    if(!Health) return false;
    if(!Loading)
    {
        Save.PlayerStateVersion=1;
        Save.PlayerHealth=Health->GetHealth();
        Save.PlayerStaggerS=Health->StaggerTime;
        Save.PlayerEffects.Reset();
        for(const auto& Item:ActiveEffects)
        {
            if(!Item.Key.IsValid() || !FMath::IsFinite(Item.Value) || Item.Value<0.f) return false;
            if(Item.Value>0.f) Save.PlayerEffects.Add(Item.Key.GetTagName(),Item.Value);
        }
        return Save.PlayerHealth>=0.f && Save.PlayerHealth<=Health->MaxHealth &&
            FMath::IsFinite(Save.PlayerStaggerS) && Save.PlayerStaggerS>=0.f;
    }
    if(Save.PlayerStateVersion==0) return Save.PlayerEffects.IsEmpty();
    if(Save.PlayerStateVersion!=1) return false;
    // Register the same native tags as the creature that originally applied them.
    CreatureGameplayTags::WhisperingBones();
    CreatureGameplayTags::WillLoss();
    TMap<FGameplayTag,float> Restored;
    for(const auto& Item:Save.PlayerEffects)
    {
        const auto Tag=FGameplayTag::RequestGameplayTag(Item.Key,false);
        if(!Tag.IsValid() || !(Item.Value>0.f) || !FMath::IsFinite(Item.Value) || Restored.Contains(Tag)) return false;
        Restored.Add(Tag,Item.Value);
    }
    if(!Health->RestoreVitals(Save.PlayerHealth,Save.PlayerStaggerS)) return false;
    ActiveEffects=MoveTemp(Restored);
    bNeedsTick=!ActiveEffects.IsEmpty();
    SetComponentTickEnabled(bNeedsTick);
    return true;
}

void UStatusEffectComponent::AdvanceEffects(float DeltaTime)
{
    if(!bNeedsTick || !FMath::IsFinite(DeltaTime) || DeltaTime<=0.f) return;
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
