#pragma once

#include "CoreMinimal.h"
#include "Runes/FieldState.h"
#include "Materials/MaterialProfile.h"
#include "EnvironmentModifier.generated.h"

UCLASS(BlueprintType)
class GAME_API UEnvironmentModifier : public UObject
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintPure, Category = "Magic|Environment")
    float GetEnvironmentModifier(const FFieldState& Field, const FMaterialProfile& Material, const FVector& Location) const;
};
