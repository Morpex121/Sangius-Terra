#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "MaterialLabHeatPad.generated.h"

class UMaterialStateComponent;

namespace MaterialLab
{
	constexpr float HeatPadWidthCm = 2000.f;
	constexpr float HeatPadDepthCm = 2000.f;
	constexpr float HeatPadHeightCm = 300.f;
	constexpr float HeatPadCenterXcm = 0.f;
	constexpr float HeatPadCenterYcm = 1500.f;
	constexpr float HeatPadCenterZcm = 150.f;
	constexpr float HeatPadDefaultHeatJPerSec = 1.e8f;
	constexpr float HeatPadReadoutIntervalSeconds = 1.f;
}

UCLASS()
class GAME_API AMaterialLabHeatPad : public AActor
{
	GENERATED_BODY()

public:
	AMaterialLabHeatPad();

	UPROPERTY(EditAnywhere, Category="Heat")
	float HeatJPerSec = MaterialLab::HeatPadDefaultHeatJPerSec;
	float PadTemperatureK = 1600.f;

	UPROPERTY(EditAnywhere, Category="Heat")
	float LabTestHeatJPerSec = 1.e6f;

	void SetLabTestMode(bool bEnabled) { bIsInTest = bEnabled; }

	void AddBody(AActor* Body);

protected:
	virtual void Tick(float DeltaSeconds) override;

private:
	void PrintReadout(UMaterialStateComponent* State) const;

	UPROPERTY(VisibleAnywhere, Category="HeatPad")
	TObjectPtr<UStaticMeshComponent> Visual;

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<UMaterialStateComponent>> HeatedBodies;

	float ReadoutElapsedSeconds = 0.f;

	bool bIsInTest = false;
};
