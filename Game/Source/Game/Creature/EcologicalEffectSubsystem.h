#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "EcologicalEffectSubsystem.generated.h"

class UCreatureDefinition;
class AActor;

/**
 * Applies ecological consequences when a keystone creature dies (canon 9):
 * soil around the corpse changes type, e.g. the BlightbloomDevourer
 * leaves salt behind (Soil -> SaltPanSoil). Creatures without an
 * ecological death effect (e.g. the GroveWarden, which leaves instead of
 * dying) change nothing.
 */
UCLASS()
class GAME_API UEcologicalEffectSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    /** Material treated as living soil by death effects. */
    UPROPERTY(EditAnywhere, Category = "Ecology")
    FName SoilMaterialName = FName(TEXT("Soil"));

    /** Radius around the corpse affected by a death effect. 20 m = 2000 uu. */
    UPROPERTY(EditAnywhere, Category = "Ecology")
    float EffectRadiusUU = 2000.0f;

    /** Apply the creature's on-death ecological effect at its location. Returns how many material components were transformed. */
    UFUNCTION(BlueprintCallable, Category = "Ecology")
    int32 ApplyDeathEcologicalEffect(const AActor* Creature, const UCreatureDefinition* Definition);
};

/** Listens for the owner's death and forwards keystone ecological effects to the world's UEcologicalEffectSubsystem. */
UCLASS(ClassGroup=(Gameplay), meta=(BlueprintSpawnableComponent))
class GAME_API UEcologicalDeathComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UEcologicalDeathComponent();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ecology")
    TObjectPtr<UCreatureDefinition> Definition;

protected:
    virtual void BeginPlay() override;

private:
    UFUNCTION()
    void HandleDeath();
};
