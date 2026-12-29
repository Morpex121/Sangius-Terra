#include "MaterialLabHeatPad.h"

#include "Components/SceneComponent.h"
#include "Engine/Engine.h"
#include "Materials/MaterialStateComponent.h"

AMaterialLabHeatPad::AMaterialLabHeatPad()
{
	PrimaryActorTick.bCanEverTick = true;

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("HeatPadRoot"));

	Visual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeatPadVisual"));
	Visual->SetupAttachment(RootComponent);
	Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Visual->SetRelativeScale3D(FVector(
		MaterialLab::HeatPadWidthCm / 100.f,
		MaterialLab::HeatPadDepthCm / 100.f,
		MaterialLab::HeatPadHeightCm / 100.f));
	if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		Visual->SetStaticMesh(Cube);
	}
}

void AMaterialLabHeatPad::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	for (int32 Index = HeatedBodies.Num() - 1; Index >= 0; --Index)
	{
		if (!HeatedBodies[Index].IsValid())
		{
			HeatedBodies.RemoveAtSwap(Index);
		}
	}

	const float DepositJPerSec = bIsInTest ? LabTestHeatJPerSec : HeatJPerSec;
	for (const TWeakObjectPtr<UMaterialStateComponent>& Entry : HeatedBodies)
	{
		if (UMaterialStateComponent* State = Entry.Get())
		{
			if (State->SurfaceTemperatureK < PadTemperatureK)
			{
				State->ApplyHeatEnergy(DepositJPerSec * DeltaSeconds);
			}
		}
	}

	ReadoutElapsedSeconds += DeltaSeconds;
	if (ReadoutElapsedSeconds + KINDA_SMALL_NUMBER >= MaterialLab::HeatPadReadoutIntervalSeconds)
	{
		ReadoutElapsedSeconds -= MaterialLab::HeatPadReadoutIntervalSeconds;
		for (const TWeakObjectPtr<UMaterialStateComponent>& Entry : HeatedBodies)
		{
			if (UMaterialStateComponent* State = Entry.Get())
			{
				PrintReadout(State);
			}
		}
	}
}

void AMaterialLabHeatPad::AddBody(AActor* Body)
{
	UMaterialStateComponent* State = Body
		? Body->FindComponentByClass<UMaterialStateComponent>()
		: nullptr;
	if (State)
	{
		HeatedBodies.AddUnique(TWeakObjectPtr<UMaterialStateComponent>(State));
	}
}

void AMaterialLabHeatPad::PrintReadout(UMaterialStateComponent* State) const
{
	FString PhaseName;
	switch (State->GetPhase())
	{
	case EMaterialPhase::Solid:
		PhaseName = TEXT("Solid");
		break;
	case EMaterialPhase::Liquid:
		PhaseName = TEXT("Liquid");
		break;
	case EMaterialPhase::Gas:
		PhaseName = TEXT("Gas");
		break;
	default:
		PhaseName = TEXT("Unknown");
		break;
	}

	const UEnum* MaterialEnum = StaticEnum<EMaterialType>();
	const FString MaterialName = MaterialEnum
		? State->Profile.MaterialName.ToString()
		: TEXT("Unknown");
	const FString Readout = FString::Printf(TEXT("%s T=%.1f Phase=%s"),
		*MaterialName, State->SurfaceTemperatureK, *PhaseName);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(static_cast<int32>(GetUniqueID()),
			1.5f, FColor::Orange, Readout);
	}
}
