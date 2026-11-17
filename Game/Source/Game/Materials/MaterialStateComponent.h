#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MaterialProfile.h"
#include "MaterialStateComponent.generated.h"

UCLASS(ClassGroup=(Materials), meta=(BlueprintSpawnableComponent))
class GAME_API UMaterialStateComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UMaterialStateComponent();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    FMaterialProfile Profile;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Thermal")
    float AmbientTemperatureK = 293.15f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Thermal")
    float DissipationCoefficient = 2.0f;

    UFUNCTION(BlueprintCallable, Category="Thermal")
    void ApplyHeat(float DeltaKelvin);

    UFUNCTION(BlueprintCallable, Category="Thermal")
    void UpdateThermal(float DeltaSeconds);

    UFUNCTION(BlueprintPure, Category="Material")
    EMaterialPhase GetPhase() const;

    UFUNCTION(BlueprintPure, Category="Material")
    bool ShouldFracture(float ThermalShock) const;

    UFUNCTION(BlueprintPure, Category="Material")
    float GetMagicalConductivity() const;
};
