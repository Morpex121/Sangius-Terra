#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "../Physics/StellarPhysics.h"
#include "RuneCosmicPresentationComponent.generated.h"

class URunePhysicsComponent;
class UMeshComponent;
class UNiagaraSystem;
class UNiagaraComponent;

// LOG-44 F3: persistent gravity-well and cosmic-phase feedback driven by the
// rune physics stellar state. An active gravity status -> attached shockwave
// Niagara; Star/Supernova/BlackHole -> phase Niagara swapped on phase change.
UCLASS(ClassGroup=(Runes), meta=(BlueprintSpawnableComponent))
class GAME_API URuneCosmicPresentationComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    URuneCosmicPresentationComponent();

    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UNiagaraSystem> GravityWellEffect;

    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UNiagaraSystem> StarEffect;

    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UNiagaraSystem> SupernovaEffect;

    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UNiagaraSystem> BlackHoleEffect;

    /** Poll the physics state now (tests drive this without waiting for the tick). */
    UFUNCTION(BlueprintCallable, Category="Effects")
    void RefreshState();

    UFUNCTION(BlueprintPure, Category="Effects")
    bool IsGravityWellActive() const { return GravityComp != nullptr; }

    UFUNCTION(BlueprintPure, Category="Effects")
    bool IsCosmicEffectActive() const { return CosmicComp != nullptr; }

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
    void Refresh();
    void SetGravityWell(bool bEnabled);
    void SetCosmicPhase(ECosmicState Phase);

    UPROPERTY(Transient)
    TObjectPtr<URunePhysicsComponent> Physics;

    UPROPERTY(Transient)
    TObjectPtr<UMeshComponent> Mesh;

    UPROPERTY(Transient)
    TObjectPtr<UNiagaraComponent> GravityComp;

    UPROPERTY(Transient)
    TObjectPtr<UNiagaraComponent> CosmicComp;

    ECosmicState CurrentPhase = ECosmicState::None;
};
