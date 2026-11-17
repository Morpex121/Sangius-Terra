#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Materials/MaterialProfile.h"
#include "RuneData.h"
#include "MaterialData.generated.h"

UENUM(BlueprintType)
enum class EProcessingConstraint : uint8
{
    None,
    DaylightOnly,
    RequiresIsa,
    MagmaOnly,
    WillOnly,
    TimeMagicOnly,
    BloodMagicOnly,
    ColdForge
};

UCLASS(BlueprintType)
class GAME_API UMaterialData : public UPrimaryDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    FName MaterialId;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    FText Name;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    FName Category;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    EMaterialType PhysicalType = EMaterialType::Stone;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    EMaterialType MaterialType = EMaterialType::Stone;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float Density = 2600.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float HeatCapacity = 840.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float MeltingPoint = 1700.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float BoilingPoint = 3000.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float ElectricalConductivity = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float DielectricStrength = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float YoungModulus = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float Plasticity = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float ThermalExpansion = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    bool bIsFlammable = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    bool bIsMagnetic = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    TSoftObjectPtr<UPhysicalMaterial> PhysicalMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Magic")
    TMap<EElement, float> Affinity;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Magic")
    float LifeDrain = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Magic")
    float MemoryCapacity = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Magic")
    float TimeResonance = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Processing")
    EProcessingConstraint ProcessingConstraint = EProcessingConstraint::None;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Flags")
    bool bMagicallyInert = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Flags")
    bool bCorrosive = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Flags")
    bool bEdible = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Flags")
    bool bToxic = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Flags")
    bool bDusty = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Flags")
    bool bParamagnetic = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Ore")
    float YieldPercent = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Ore")
    FName Gangue;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Lore")
    FText LoreOrigin;

    UFUNCTION(BlueprintPure, Category = "Material")
    FMaterialProfile ToProfile() const;

    UFUNCTION(BlueprintCallable, Category = "Material|Import")
    static bool ImportFromRow(UMaterialData* Asset, const TMap<FString, FString>& Row);

    UFUNCTION(BlueprintPure, Category = "Material|Magic")
    TMap<EElement, float> GetAffinityMap() const { return Affinity; }

    UFUNCTION(BlueprintPure, Category = "Material|Magic")
    float GetAffinity(EElement School) const;
};
