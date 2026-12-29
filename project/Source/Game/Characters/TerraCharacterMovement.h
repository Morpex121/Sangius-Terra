#pragma once
#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TerraCharacterMovement.generated.h"

// Replace only the stock push at a blocking side contact with a catalog body.
// Floor support, sliding, networking and all other worlds stay with CMC.
UCLASS()
class GAME_API UTerraCharacterMovement : public UCharacterMovementComponent
{
    GENERATED_BODY()
protected:
    virtual void ApplyImpactPhysicsForces(const FHitResult& Impact,const FVector& ImpactAcceleration,
        const FVector& ImpactVelocity) override;
private:
    uint64 PushFrame=MAX_uint64;
    TSet<TWeakObjectPtr<UPrimitiveComponent>> Pushed;
};
