// RuneActiveBodyBudget: limits the number of simultaneously simulating physics
// bodies (voxel debris, fractured chunks). Design doc: 100-250 max.
// When budget is exceeded, oldest bodies are frozen (physics disabled, collision off).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "World/WorldRulesData.h"
#include "RuneActiveBodyBudget.generated.h"

class UPrimitiveComponent;

UCLASS()
class GAME_API URuneActiveBodyBudget : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    URuneActiveBodyBudget();

    /** Try to activate a physics body. Returns false if budget exceeded. */
    bool TryActivate(UPrimitiveComponent* Body);

    /** Deactivate a body (frees budget). */
    void Deactivate(UPrimitiveComponent* Body);

    /** Current active count. */
    int32 GetActiveCount() const { return ActiveBodies.Num(); }

    /** Enforce budget: freeze oldest bodies if over limit. */
    void EnforceBudget();

protected:
    /** Maximum simultaneously simulating bodies. */
    static constexpr int32 MaxActiveBodies = WorldRules::ActiveBodyBudget;

    /** Active bodies ordered by activation time (oldest first). */
    UPROPERTY(Transient)
    TArray<TWeakObjectPtr<UPrimitiveComponent>> ActiveBodies;
};
