#include "YearnerBehaviorComponent.h"

#include "CreatureGameplayTags.h"
#include "Combat/StatusEffectComponent.h"
#include "Runes/HealthComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

void UYearnerBehaviorComponent::BeginPlay()
{
    Super::BeginPlay();
    BindAnchor();
}

void UYearnerBehaviorComponent::SetAnchorBody(AActor* NewAnchor)
{
    AnchorBody = NewAnchor;
    BindAnchor();
}

void UYearnerBehaviorComponent::SetAnchorKiller(AActor* Killer)
{
    AnchorKiller = Killer;
}

void UYearnerBehaviorComponent::BindAnchor()
{
    if (bAnchorBound || !AnchorBody)
    {
        return;
    }
    if (UHealthComponent* AnchorHealth = AnchorBody->FindComponentByClass<UHealthComponent>())
    {
        AnchorHealth->OnDeath.AddDynamic(this, &UYearnerBehaviorComponent::HandleAnchorDeath);
        bAnchorBound = true;
        if (AnchorHealth->IsDead())
        {
            StartFading();
        }
    }
}

void UYearnerBehaviorComponent::HandleAnchorDeath()
{
    StartFading();
}

void UYearnerBehaviorComponent::StartFading()
{
    if (State != EYearnerBehaviorState::Anchored)
    {
        return;
    }
    State = EYearnerBehaviorState::Fading;
    FadeRemainingSeconds = FadeDurationSeconds;
    // BESTIARY-CANON 3.2 side effect: destroying the anchor costs the killer part of their will.
    if (UCreatureCombatLibrary::IsLivingActor(AnchorKiller))
    {
        if (UStatusEffectComponent* Status = AnchorKiller->FindComponentByClass<UStatusEffectComponent>())
        {
            Status->ApplyStatus(CreatureGameplayTags::WillLoss(), AnchorKillerWillLossDurationSeconds);
        }
    }
}

void UYearnerBehaviorComponent::UpdateBehavior(float DeltaSeconds)
{
    if (DeltaSeconds <= 0.0f)
    {
        return;
    }
    if (IsOwnerDead())
    {
        State = EYearnerBehaviorState::AtPeace;
        return;
    }
    if (State == EYearnerBehaviorState::AtPeace)
    {
        return;
    }
    if (State == EYearnerBehaviorState::Fading)
    {
        FadeRemainingSeconds -= DeltaSeconds;
        if (FadeRemainingSeconds <= 0.0f)
        {
            // Peace, not a combat kill: bypasses bUnkillable by calling health directly.
            if (UHealthComponent* OwnerHealth = GetOwnerHealth())
            {
                OwnerHealth->ApplyDamage(OwnerHealth->MaxHealth);
            }
            State = EYearnerBehaviorState::AtPeace;
        }
        return;
    }

    // Anchored: the ghost never attacks and never chases its target.
    if (!UCreatureCombatLibrary::IsLivingActor(AnchorBody))
    {
        StartFading();
        return;
    }
    AActor* Owner = GetOwner();
    const FVector AnchorLocation = AnchorBody->GetActorLocation();
    const FVector Location = Owner->GetActorLocation();
    const float Distance = FVector::Dist(Location, AnchorLocation);
    if (Distance > LeashRadiusUU)
    {
        // Drift back to the leash boundary around the body, never toward a target.
        const float Step = FMath::Min(DriftSpeedUU * DeltaSeconds, Distance - LeashRadiusUU);
        Owner->SetActorLocation(Location + (AnchorLocation - Location).GetSafeNormal() * Step);
    }

    // Aura of will-loss (BESTIARY-CANON 3.2). The numeric resonance penalty
    // awaits a drain API on UResonanceComponent (DEPENDENCY); the timed status
    // is the mechanical marker the resonance system can consume once it exists.
    TArray<AActor*> Affected;
    UCreatureCombatLibrary::CollectLivingActorsInRadius(GetWorld(), Owner->GetActorLocation(), AuraRadiusUU, Owner, Affected);
    for (AActor* Actor : Affected)
    {
        if (Actor == AnchorBody)
        {
            continue;
        }
        if (UStatusEffectComponent* Status = Actor->FindComponentByClass<UStatusEffectComponent>())
        {
            Status->ApplyStatus(CreatureGameplayTags::WillLoss(), WillLossDurationSeconds);
        }
    }
}
