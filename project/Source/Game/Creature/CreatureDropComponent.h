#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CreatureData.h"
#include "Data/MaterialData.h"
#include "CreatureDropComponent.generated.h"

class UHealthComponent;
class UMaterialData;
class UWorld;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCreatureMaterialDropped, FName, MaterialId, int32, Count);

UCLASS()
class GAME_API ACreatureMaterialDrop : public AActor
{
    GENERATED_BODY()
public:
    ACreatureMaterialDrop();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drop")
    FName MaterialId;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drop")
    int32 Count = 1;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drop")
    bool bRawFallback = false;
};

UCLASS(ClassGroup=(Gameplay), meta=(BlueprintSpawnableComponent))
class GAME_API UCreatureDropComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UCreatureDropComponent();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature")
    TObjectPtr<UCreatureDefinition> Definition;

    UPROPERTY(BlueprintAssignable, Category = "Creature|Drops")
    FOnCreatureMaterialDropped OnMaterialDropped;

    UFUNCTION(BlueprintCallable, Category = "Creature|Drops")
    void SetKiller(AActor* InKiller);

    UFUNCTION(BlueprintCallable, Category = "Creature|Drops")
    void DropNow();

    UFUNCTION(BlueprintPure, Category = "Creature|Drops")
    static bool IsConstraintSatisfied(EProcessingConstraint Constraint, const AActor* Killer);

    // WD0: world-aware variant used by DropNow. DaylightOnly reads the world's
    // UGameTimeSubsystem; a null world (or a world without the subsystem) keeps
    // the legacy real-time stub as a warned fallback.
    static bool IsConstraintSatisfiedInWorld(EProcessingConstraint Constraint, const AActor* Killer, const UWorld* World);

protected:
    virtual void BeginPlay() override;

private:
    UFUNCTION()
    void HandleDeath();

    UPROPERTY()
    TObjectPtr<AActor> Killer;
};

UCLASS()
class GAME_API UCreatureDropConstraintLibrary : public UObject
{
    GENERATED_BODY()
public:
    static EProcessingConstraint ResolveConstraint(FName MaterialId);
};
