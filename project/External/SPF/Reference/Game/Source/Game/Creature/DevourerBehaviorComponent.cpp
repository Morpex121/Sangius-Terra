#include "DevourerBehaviorComponent.h"

#include "Runes/HealthComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

void UDevourerBehaviorComponent::UpdateBehavior(float DeltaSeconds)
{
    if (DeltaSeconds <= 0.0f || IsOwnerDead())
    {
        State = EDevourerBehaviorState::Dormant;
        return;
    }
    AActor* Owner = GetOwner();
    UHealthComponent* OwnerHealth = GetOwnerHealth();

    // BESTIARY-CANON 2.1: feeds on ALL living things in the radius, not a single target.
    TArray<AActor*> Victims;
    UCreatureCombatLibrary::CollectLivingActorsInRadius(GetWorld(), Owner->GetActorLocation(), DrainRadiusUU, Owner, Victims);

    float TotalDrained = 0.0f;
    for (AActor* Victim : Victims)
    {
        UHealthComponent* VictimHealth = Victim->FindComponentByClass<UHealthComponent>();
        if (!VictimHealth)
        {
            continue;
        }
        // Only the health actually present is consumed, so healing never over-counts a killing drain.
        const float Drain = FMath::Min(VictimHealth->GetHealth(), LifeDrainPerSecond * DeltaSeconds);
        if (Drain <= 0.0f)
        {
            continue;
        }
        VictimHealth->ApplyDamage(Drain);
        TotalDrained += Drain;
    }
    if (TotalDrained > 0.0f && OwnerHealth)
    {
        OwnerHealth->ApplyHeal(TotalDrained);
    }
    State = TotalDrained > 0.0f ? EDevourerBehaviorState::Feeding : EDevourerBehaviorState::Dormant;
    // Stationary by canon: the Devourer never changes its own location.
}
