#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SilentOneEvent.generated.h"

class UResonanceComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnSilentOneArrived);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnSilentOneDeparted);

UCLASS(ClassGroup=(Magic), meta=(BlueprintSpawnableComponent))
class GAME_API USilentOneEvent : public UActorComponent
{
    GENERATED_BODY()

public:
    USilentOneEvent();

    UPROPERTY(BlueprintAssignable, Category="Magic|SilentOne")
    FOnSilentOneArrived OnSilentOneArrived;

    UPROPERTY(BlueprintAssignable, Category="Magic|SilentOne")
    FOnSilentOneDeparted OnSilentOneDeparted;

    UFUNCTION(BlueprintPure, Category="Magic|SilentOne")
    bool IsSilentOneActive() const { return bSilentOneActive; }

#if WITH_DEV_AUTOMATION_TESTS
    void DebugEvaluateVoidEnergyForTesting(float VoidEnergy);
    int32 GetArrivalCountForTesting() const { return TestArrivalCount; }
    int32 GetDepartureCountForTesting() const { return TestDepartureCount; }
#endif

protected:
    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
    void UpdateActiveState(float VoidEnergy);

private:
    UPROPERTY(Transient)
    TObjectPtr<UResonanceComponent> Resonance;

    UPROPERTY(VisibleAnywhere, Category="Magic|SilentOne")
    bool bSilentOneActive = false;

    int32 TestArrivalCount = 0;
    int32 TestDepartureCount = 0;
};
