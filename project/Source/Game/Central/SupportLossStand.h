#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "../../../../tools/central/sms/support.hpp"
#include "SupportLossStand.generated.h"

class UStaticMeshComponent;

// Transient instrument. Only spawned by the explicit lab command.
UCLASS(Transient, NotPlaceable)
class ASupportLossStand final : public AActor
{
    GENERATED_BODY()
public:
    ASupportLossStand();
    virtual void BeginPlay() override;
    virtual void Tick(float Seconds) override;
    bool Operate(FName Action);
    const TerraSupportLab::Beam& Read() const { return State; }
private:
    TerraSupportLab::Beam State;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Bar;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Left;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Right;
    void Present();
};
