#include "ScorpionBehaviorComponent.h"

#include "CreatureGameplayTags.h"
#include "Combat/StatusEffectComponent.h"
#include "Runes/HealthComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

ACreatureBoneShard::ACreatureBoneShard()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);
}

void ACreatureBoneShard::Initialize(AActor* Target, const FVector& Direction, float InSpeedUU, float Damage, float MaxRangeUU, float InHitRadiusUU)
{
    TargetActor = Target;
    FlightDirection = Direction.GetSafeNormal();
    SpeedUU = InSpeedUU;
    DamageAmount = Damage;
    RemainingRangeUU = MaxRangeUU;
    HitRadiusUU = InHitRadiusUU;
    bInitialized = true;
    SetActorTickEnabled(true);
}

void ACreatureBoneShard::UpdateFlight(float DeltaSeconds)
{
    if (!bInitialized || DeltaSeconds <= 0.0f)
    {
        return;
    }
    if (!UCreatureCombatLibrary::IsLivingActor(TargetActor))
    {
        Destroy();
        return;
    }
    const float Step = SpeedUU * DeltaSeconds;
    if (Step >= RemainingRangeUU)
    {
        // Out of range without a hit: the fragment dissipates.
        Destroy();
        return;
    }
    RemainingRangeUU -= Step;
    SetActorLocation(GetActorLocation() + FlightDirection * Step);
    if (FVector::DistSquared(GetActorLocation(), TargetActor->GetActorLocation()) <= FMath::Square(HitRadiusUU))
    {
        if (UHealthComponent* TargetHealth = TargetActor->FindComponentByClass<UHealthComponent>())
        {
            TargetHealth->ApplyDamage(DamageAmount);
        }
        Destroy();
    }
}

void ACreatureBoneShard::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    UpdateFlight(DeltaSeconds);
}

void UScorpionBehaviorComponent::UpdateBehavior(float DeltaSeconds)
{
    if (DeltaSeconds <= 0.0f || IsOwnerDead())
    {
        return;
    }
    AActor* Owner = GetOwner();
    RangedCooldownRemaining = FMath::Max(0.0f, RangedCooldownRemaining - DeltaSeconds);
    TailCooldownRemaining = FMath::Max(0.0f, TailCooldownRemaining - DeltaSeconds);

    if (Target && !UCreatureCombatLibrary::IsLivingActor(Target))
    {
        Target = nullptr;
    }
    if (!Target)
    {
        // Autonomous acquisition strictly inside the detection radius (no omniscience).
        TArray<AActor*> Candidates;
        UCreatureCombatLibrary::CollectLivingActorsInRadius(GetWorld(), Owner->GetActorLocation(), DetectionRadiusUU, Owner, Candidates);
        float BestDistSq = TNumericLimits<float>::Max();
        for (AActor* Candidate : Candidates)
        {
            const float DistSq = FVector::DistSquared(Candidate->GetActorLocation(), Owner->GetActorLocation());
            if (DistSq < BestDistSq)
            {
                BestDistSq = DistSq;
                Target = Candidate;
            }
        }
    }
    if (Target && FVector::Dist(Owner->GetActorLocation(), Target->GetActorLocation()) > DetectionRadiusUU)
    {
        Target = nullptr; // Lost sight: back to the patrol route.
    }

    if (Target)
    {
        State = EScorpionBehaviorState::Engaging;
        const float Distance = FVector::Dist(Owner->GetActorLocation(), Target->GetActorLocation());
        if (Distance <= TailRangeUU)
        {
            if (TailCooldownRemaining <= 0.0f)
            {
                TailStrike(Target);
                TailCooldownRemaining = TailCooldownSeconds;
            }
        }
        else if (RangedCooldownRemaining <= 0.0f)
        {
            FireBoneShard(Target);
            RangedCooldownRemaining = RangedCooldownSeconds;
        }
        // Stands and shoots: patrol is suspended, the scorpion does not chase.
        return;
    }

    State = EScorpionBehaviorState::Patrolling;
    if (PatrolPoints.Num() == 0)
    {
        return;
    }
    CurrentPatrolIndex = FMath::Clamp(CurrentPatrolIndex, 0, PatrolPoints.Num() - 1);
    const FVector Waypoint = PatrolPoints[CurrentPatrolIndex];
    const FVector Location = Owner->GetActorLocation();
    const FVector ToWaypoint = Waypoint - Location;
    const float Distance = ToWaypoint.Size();
    if (Distance <= WaypointToleranceUU)
    {
        CurrentPatrolIndex = (CurrentPatrolIndex + 1) % PatrolPoints.Num();
        return;
    }
    const float Step = FMath::Min(PatrolSpeedUU * DeltaSeconds, Distance);
    Owner->SetActorLocation(Location + ToWaypoint.GetSafeNormal() * Step);
}

void UScorpionBehaviorComponent::FireBoneShard(AActor* InTarget)
{
    UWorld* World = GetWorld();
    AActor* Owner = GetOwner();
    if (!World || !Owner || !InTarget)
    {
        return;
    }
    FActorSpawnParameters Params;
    Params.Owner = Owner;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FVector Origin = Owner->GetActorLocation();
    const FVector Direction = (InTarget->GetActorLocation() - Origin).GetSafeNormal();
    ACreatureBoneShard* Shard = World->SpawnActor<ACreatureBoneShard>(Origin, Direction.Rotation(), Params);
    if (Shard)
    {
        Shard->Initialize(InTarget, Direction, ShardSpeedUU, ShardDamage, ShardMaxRangeUU, ShardHitRadiusUU);
    }
}

void UScorpionBehaviorComponent::TailStrike(AActor* InTarget)
{
    if (!InTarget)
    {
        return;
    }
    if (UHealthComponent* TargetHealth = InTarget->FindComponentByClass<UHealthComponent>())
    {
        TargetHealth->ApplyDamage(TailDamage);
    }
    // BESTIARY-CANON 3.1: the tail strike carries the Curse of Whispering Bones.
    if (UStatusEffectComponent* Status = InTarget->FindComponentByClass<UStatusEffectComponent>())
    {
        Status->ApplyStatus(CreatureGameplayTags::WhisperingBones(), CurseDurationSeconds);
    }
}
