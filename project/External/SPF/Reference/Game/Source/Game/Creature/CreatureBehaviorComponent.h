#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CreatureData.h"
#include "CreatureBehaviorComponent.generated.h"

class UHealthComponent;
class AActor;
class UWorld;

/**
 * Base for bestiary combat behaviors (CR4). Tick is OFF by default
 * (CANON.md 2: no default Tick); BeginPlay enables it only when bAutoStart
 * is set. Tests drive UpdateBehavior manually for deterministic steps,
 * mirroring the UEnemyComponent::UpdateAI pattern without editing Combat/.
 */
UCLASS(Abstract, ClassGroup=(Creature))
class GAME_API UCreatureBehaviorComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UCreatureBehaviorComponent();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature")
    TObjectPtr<UCreatureDefinition> Definition;

    /** Explicit aggro target. Perception (AI1) will feed this later; no omniscient player lookup. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature")
    TObjectPtr<AActor> Target;

    /** Enable the behavior tick on BeginPlay. Tests set this false and step UpdateBehavior by hand. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature")
    bool bAutoStart = true;

    UFUNCTION(BlueprintCallable, Category = "Creature")
    void SetTarget(AActor* NewTarget);

    UFUNCTION(BlueprintCallable, Category = "Creature")
    virtual void UpdateBehavior(float DeltaSeconds);

protected:
    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

    UHealthComponent* GetOwnerHealth() const;
    bool IsOwnerDead() const;
};

/**
 * Shared combat helpers. Resistance multipliers follow the CANON.md 5
 * affinity convention: 1.0 neutral, 0.0 block, negative absorbs (heals).
 * CANON.md 9: distorted creatures are empowered by their own school, and
 * bUnkillable creatures (the Yearner) cannot be damaged at all.
 */
UCLASS()
class GAME_API UCreatureCombatLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    /** Routes elemental damage through the definition's Resistance map. Returns the damage actually applied (0 when absorbed or unkillable). */
    UFUNCTION(BlueprintCallable, Category = "Creature|Combat")
    static float ApplyElementalDamage(UHealthComponent* Health, const UCreatureDefinition* Definition, float Amount, EElement School);

    /** An actor is living when it has a UHealthComponent that is not dead. */
    UFUNCTION(BlueprintPure, Category = "Creature|Combat")
    static bool IsLivingActor(const AActor* Actor);

    /** Collects every living actor inside the radius (uu), excluding ExcludeActor. */
    static void CollectLivingActorsInRadius(UWorld* World, const FVector& Origin, float RadiusUU, const AActor* ExcludeActor, TArray<AActor*>& OutActors);
};
