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
    UPROPERTY(AssetRegistrySearchable, EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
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
    float ThermalConductivity = 2.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float MeltingPoint = 1700.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float BoilingPoint = 3000.0f;

    // Энтальпийная модель (MAT-H1), Дж/(кг·К) и Дж/кг. Ноль — явный fallback:
    // в ToProfile подставляются дефолты FMaterialProfile (наследование вниз к HeatCapacity).
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float SpecificHeatSolid = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float SpecificHeatLiquid = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float SpecificHeatGas = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float LatentHeatFusion = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float LatentHeatVaporization = 0.0f;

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

    // D5/DATA-2: CSV strength = предел прочности при СЖАТИИ (evidence: Granite
    // 150 МПа, диапазон пород 100–250 МПа); tensile_strength — отдельная колонка.
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float CompressiveStrength = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float TensileStrength = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float Emissivity = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float Porosity = 0.0f;

    // F2b (LOG-17): энергия активации Arrhenius, Дж/моль (CSV activation_energy).
    // 0 — в ToProfile/runtime подставляется дефолт реакции (ChemTuning).
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    float ActivationEnergy = 0.0f;

    // Органика (Wood/Fiber/Flora/Food/Creature/Flesh) разлагается вместо плавления:
    // t_melt 500–620 K — точка разложения, фаза Liquid запрещена (D5/DATA-2).
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    bool bDecomposesInsteadOfMelting = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    bool bIsFlammable = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    bool bIsMagnetic = false;

    // Реакционные способности (MAT-R3): поведение в реакциях определяется этими
    // флагами, а не сравнением имени материала со строковой константой.
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    bool bCanOxidize = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    bool bCharsWhenHeated = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    bool bCracksWhenFrozen = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    bool bIsFreezable = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material|Magic")
    float MagicalConductivity = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Material")
    EBrittlenessResponse BrittlenessResponse = EBrittlenessResponse::Constant;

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

    // SliceField is a spatial distribution, not the physical type of the substance.
    FName SliceFamily() const
    {
        switch(PhysicalType)
        {
        case EMaterialType::Wood: return FName(TEXT("Wood"));
        case EMaterialType::Metal: return FName(TEXT("Metal"));
        case EMaterialType::Soil: return FName(TEXT("Soil"));
        default: return FName(TEXT("Stone"));
        }
    }

    UFUNCTION(BlueprintCallable, Category = "Material|Import")
    static bool ImportFromRow(UMaterialData* Asset, const TMap<FString, FString>& Row);

    UFUNCTION(BlueprintPure, Category = "Material|Magic")
    TMap<EElement, float> GetAffinityMap() const { return Affinity; }

    UFUNCTION(BlueprintPure, Category = "Material|Magic")
    float GetAffinity(EElement School) const;
};
