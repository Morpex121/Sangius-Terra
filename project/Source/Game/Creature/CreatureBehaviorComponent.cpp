#include "CreatureBehaviorComponent.h"

#include "Runes/HealthComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"

UCreatureBehaviorComponent::UCreatureBehaviorComponent()
{
    // CANON.md 2 forbids default Tick: the tick exists but starts disabled.
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UCreatureBehaviorComponent::SetTarget(AActor* NewTarget)
{
    Target = NewTarget;
}

void UCreatureBehaviorComponent::UpdateBehavior(float DeltaSeconds)
{
    (void)DeltaSeconds;
}

void UCreatureBehaviorComponent::BeginPlay()
{
    Super::BeginPlay();
    if (bAutoStart)
    {
        SetComponentTickEnabled(true);
    }
}

void UCreatureBehaviorComponent::TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaSeconds, TickType, ThisTickFunction);
    UpdateBehavior(DeltaSeconds);
}

UHealthComponent* UCreatureBehaviorComponent::GetOwnerHealth() const
{
    const AActor* Owner = GetOwner();
    return Owner ? Owner->FindComponentByClass<UHealthComponent>() : nullptr;
}

bool UCreatureBehaviorComponent::IsOwnerDead() const
{
    const UHealthComponent* Health = GetOwnerHealth();
    return !Health || Health->IsDead();
}

float UCreatureCombatLibrary::ApplyElementalDamage(UHealthComponent* Health, const UCreatureDefinition* Definition, float Amount, EElement School)
{
    if (!Health || Amount <= 0.0f || Health->IsDead())
    {
        return 0.0f;
    }
    if (Definition && Definition->bUnkillable)
    {
        // BESTIARY-CANON 3.2: the Yearner does not fight; only its anchor body can be destroyed.
        return 0.0f;
    }
    float Multiplier = 1.0f;
    if (Definition)
    {
        if (const float* Found = Definition->Resistance.Find(School))
        {
            Multiplier = *Found;
        }
    }
    if (Multiplier < 0.0f)
    {
        // CANON.md 9: a distorted creature is empowered by its own school;
        // CANON.md 5: negative affinity absorbs instead of conducting.
        Health->ApplyHeal(Amount * -Multiplier);
        return 0.0f;
    }
    const float Damage = Amount * Multiplier;
    Health->ApplyDamage(Damage);
    return Damage;
}

bool UCreatureCombatLibrary::IsLivingActor(const AActor* Actor)
{
    if (!Actor || Actor->IsActorBeingDestroyed())
    {
        return false;
    }
    const UHealthComponent* Health = Actor->FindComponentByClass<UHealthComponent>();
    return Health && !Health->IsDead();
}

void UCreatureCombatLibrary::CollectLivingActorsInRadius(UWorld* World, const FVector& Origin, float RadiusUU, const AActor* ExcludeActor, TArray<AActor*>& OutActors)
{
    OutActors.Reset();
    if (!World || RadiusUU <= 0.0f)
    {
        return;
    }
    const float RadiusSq = FMath::Square(RadiusUU);
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* Actor = *It;
        if (Actor == ExcludeActor || !IsLivingActor(Actor))
        {
            continue;
        }
        if (FVector::DistSquared(Actor->GetActorLocation(), Origin) <= RadiusSq)
        {
            OutActors.Add(Actor);
        }
    }
}
