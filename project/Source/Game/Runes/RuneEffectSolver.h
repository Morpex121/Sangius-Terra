#pragma once
#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "RuneTypes.h"
#include "FieldState.h"
#include "RunePhysicsTypes.h"
#include "RuneEffectSolver.generated.h"

UCLASS()
class GAME_API URuneEffectSolver : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	static FFieldState Solve(const TArray<FRune>& Chain, const FFieldState& Current);
	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	static bool ValidateChain(const TArray<FRune>& Chain);
	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	static void ComputeCastBasis(FVector CastDirection, FVector& OutForward, FVector& OutRight, FVector& OutUp);
	UFUNCTION(BlueprintCallable, Category = "Runes|Physics")
	static FRuneEffectPackage BuildEffectPackage(const TArray<FRune>& Chain, const FEnvironmentState& Env, FVector CastDirection, float ResistanceSnapshot);
	static FRuneEffectPackage ResolvePackage(const TArray<FRune>& Chain, const FEnvironmentState& Env,
		FVector CastDirection, float ResistanceSnapshot, const class FCastRequest* Request);
	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	static float ComputeHeatExchange(float TemperatureA, float TemperatureB, float HeatCapacityA, float HeatCapacityB, float ConductivityA, float ConductivityB, float DeltaSeconds);
	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	static float ComputeChargeOutflow(float Charge, float ContactRateSum, float DeltaSeconds, float& OutContactShare);
};
