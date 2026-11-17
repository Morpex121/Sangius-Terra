#pragma once

#include "CoreMinimal.h"
#include "MaterialProfile.h"
#include "MaterialTransform.generated.h"

USTRUCT(BlueprintType)
struct GAME_API FMaterialTransform
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    FName Source = NAME_None;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    FName Product = NAME_None;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    float MinTempK = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    float MinSustainedTime = 0.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnMaterialTransformed, FName, NewMaterial, EMaterialPhase, NewPhase);

GAME_API const TArray<FMaterialTransform>& GetMaterialTransforms();
GAME_API bool ApplyMaterialTransform(FMaterialProfile& Profile, float DeltaSeconds, float OxidationLevel = -1.f);

UCLASS()
class GAME_API UMaterialTransformDispatcher : public UObject
{
    GENERATED_BODY()
public:
    UPROPERTY(BlueprintAssignable, Category="Material")
    FOnMaterialTransformed OnMaterialTransformed;
};
