#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CreatureBehaviorComponent.h"
#include "ScorpionBehaviorComponent.generated.h"

/**
 * Bone fragment projectile (BESTIARY-CANON.md 3.1: "shoots bone fragments").
 * Straight kinematic flight - no physics solver required. Flies toward the
 * target's position at fire time; hits when inside HitRadiusUU, dissipates
 * at max range or when the target dies. Tick is enabled only after Initialize.
 */
UCLASS()
class GAME_API ACreatureBoneShard : public AActor
{
    GENERATED_BODY()
public:
    ACreatureBoneShard();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Creature|Scorpion")
    TObjectPtr<AActor> TargetActor;

    UFUNCTION(BlueprintCallable, Category = "Creature|Scorpion")
    void Initialize(AActor* Target, const FVector& Direction, float SpeedUU, float Damage, float MaxRangeUU, float HitRadiusUU);

    UFUNCTION(BlueprintCallable, Category = "Creature|Scorpion")
    void UpdateFlight(float DeltaSeconds);

    virtual void Tick(float DeltaSeconds) override;

private:
    FVector FlightDirection = FVector::ForwardVector;
    float SpeedUU = 1500.0f;
    float DamageAmount = 20.0f;
    float RemainingRangeUU = 0.0f;
    float HitRadiusUU = 50.0f;
    bool bInitialized = false;
};

UENUM(BlueprintType)
enum class EScorpionBehaviorState : uint8
{
    Patrolling,
    Engaging
};

/**
 * Ossuary Scorpion (BESTIARY-CANON.md 3.1, CR4: "patrol + ranged attack").
 * Patrols its waypoints in order and loops. When a living actor is inside
 * DetectionRadiusUU it stops patrolling and stands its ground: bone shards
 * at range, tail strike + Whispering Bones curse inside TailRangeUU.
 * It never chases beyond the detection radius (no omniscience).
 */
UCLASS(ClassGroup=(Creature), meta=(BlueprintSpawnableComponent))
class GAME_API UScorpionBehaviorComponent : public UCreatureBehaviorComponent
{
    GENERATED_BODY()
public:
    /** World-space patrol waypoints, visited in order and looped. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    TArray<FVector> PatrolPoints;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float PatrolSpeedUU = 300.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float WaypointToleranceUU = 25.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float DetectionRadiusUU = 800.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float RangedCooldownSeconds = 2.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float TailCooldownSeconds = 1.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float TailRangeUU = 150.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float TailDamage = 15.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float CurseDurationSeconds = 10.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float ShardSpeedUU = 1500.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float ShardDamage = 20.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float ShardMaxRangeUU = 2000.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Scorpion")
    float ShardHitRadiusUU = 50.0f;

    UFUNCTION(BlueprintPure, Category = "Creature|Scorpion")
    EScorpionBehaviorState GetScorpionState() const { return State; }

    UFUNCTION(BlueprintPure, Category = "Creature|Scorpion")
    int32 GetPatrolIndex() const { return CurrentPatrolIndex; }

    virtual void UpdateBehavior(float DeltaSeconds) override;

private:
    void FireBoneShard(AActor* TargetActor);
    void TailStrike(AActor* TargetActor);

    UPROPERTY(VisibleAnywhere, Category = "Creature|Scorpion")
    EScorpionBehaviorState State = EScorpionBehaviorState::Patrolling;

    UPROPERTY(VisibleAnywhere, Category = "Creature|Scorpion")
    int32 CurrentPatrolIndex = 0;

    float RangedCooldownRemaining = 0.0f;
    float TailCooldownRemaining = 0.0f;
};
