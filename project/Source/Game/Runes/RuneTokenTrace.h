#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Data/RuneData.h"
#include "RuneTokenTrace.generated.h"

class UWorld;

// LOG-44 addendum: every spell leaves a visible token-trace cube coloured by its
// school (the lasting result of the action). Motion/Wind/None leave no cube (their
// trail is the effect). The token is a small simulating cube that drops to ground.
namespace RuneTokenTrace
{
    void SpawnSchoolToken(UWorld* World, const FVector& LocationCm, EElement School);

    // Illusion: a temporary visual duplicate of Target that self-destroys after
    // LifetimeS (resonance-scaled, same formula as the cosmic sphere).
    void SpawnIllusionDuplicate(UWorld* World, AActor* Target, float LifetimeS);
}

// Transient visual copy used by SpawnIllusionDuplicate; destroys itself on a timer.
UCLASS()
class ARuneIllusionDuplicate : public AActor
{
    GENERATED_BODY()
public:
    float LifetimeS = 5.f;
    void DestroySelf() { Destroy(); }
protected:
    virtual void BeginPlay() override;
};