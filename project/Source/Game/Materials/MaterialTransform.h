#pragma once

#include "CoreMinimal.h"
#include "MaterialProfile.h"
#include "MaterialTransform.generated.h"

// Типизированный эффект трансформации: результат берётся из данных таблицы,
// применение — по типу, а не по имени материала.
UENUM(BlueprintType)
enum class EMaterialTransformEffect : uint8
{
    None = 0,
    CharToCharcoal,  // пиролиз: плотность *0.3, материал теряет горючесть
    MeltToLava,      // плавление в лаву
    FreezeToIce,     // замерзание: лёд, пониженный порог разрушения
    OxidizeToRust    // ржавление при высокой степени окисления
};

USTRUCT(BlueprintType)
struct GAME_API FMaterialTransform
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    FName Source = NAME_None;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    FName Product = NAME_None;

    // Порог температуры; для bBelowThreshold условие инвертируется (замерзание).
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    float MinTempK = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    bool bBelowThreshold = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    float MinSustainedTime = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    EMaterialTransformEffect Effect = EMaterialTransformEffect::None;

    // F2b (LOG-17): immutable данные продукта — часть определения реакции,
    // а не прямые мутации в коде применения. Per-body состояние (прогресс)
    // живёт в FMaterialProfile::TransformProgressSeconds.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    float ProductDensityScale = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    float ProductConductivityScale = 1.f;

    // < 0 — порог разрушения продукта не меняется.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    float ProductFractureThreshold = -1.f;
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
