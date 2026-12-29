#pragma once

#include "CoreMinimal.h"
#include "CreatureBehaviorComponent.h"
#include "DevourerBehaviorComponent.generated.h"

UENUM(BlueprintType)
enum class EDevourerBehaviorState : uint8
{
    Dormant,
    Feeding
};

/**
 * Blightbloom Devourer (BESTIARY-CANON.md 2.1, CR4: "stands, hits in radius").
 * Stationary ecological keystone: it never moves and never chases. It drains
 * life from EVERY living actor inside DrainRadiusUU ("feeds on all living
 * things in the radius") and heals itself with the stolen health. Elemental
 * damage is routed through UCreatureCombatLibrary using the canonical
 * resistance profile: fire nearly useless (charred shell), cold works,
 * Life feeds it. Death salts the earth via UEcologicalDeathComponent (CR3).
 *
 * The pollen cloud's magic exhaustion needs a resonance-drain API on
 * UResonanceComponent that does not exist yet (see CR4 DEPENDENCY flag);
 * no resonance numbers are invented here.
 */
UCLASS(ClassGroup=(Creature), meta=(BlueprintSpawnableComponent))
class GAME_API UDevourerBehaviorComponent : public UCreatureBehaviorComponent
{
    GENERATED_BODY()
public:
    /** Feeding radius in uu. Balance parameter: the bestiary gives no number. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Devourer")
    float DrainRadiusUU = 600.0f;

    /** Health drained per second from each living actor in the radius. Balance parameter. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Devourer")
    float LifeDrainPerSecond = 10.0f;

    UFUNCTION(BlueprintPure, Category = "Creature|Devourer")
    EDevourerBehaviorState GetDevourerState() const { return State; }

    virtual void UpdateBehavior(float DeltaSeconds) override;

private:
    UPROPERTY(VisibleAnywhere, Category = "Creature|Devourer")
    EDevourerBehaviorState State = EDevourerBehaviorState::Dormant;
};
