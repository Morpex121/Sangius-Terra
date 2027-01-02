#pragma once

#include "CoreMinimal.h"
#include "Materials/MaterialConductivityContract.h"
#include "Materials/MaterialHeatDebitContract.h"
#include "Runes/FieldState.h"
#include "Materials/TerraWaterCatalog.h"
#include "MaterialProfile.generated.h"

UENUM(BlueprintType)
enum class EMaterialPhase : uint8
{
    Solid = 0,
    Liquid = 1,
    Gas = 2,
    Plasma = 3
};

// Типизированная реакция хрупкости на нагрев: поведение не зависит от имени материала.
UENUM(BlueprintType)
enum class EBrittlenessResponse : uint8
{
    Constant = 0,            // хрупкость не меняется с температурой
    IncreasesWhenHeated = 1, // хрупкие тела становятся хрупче (Stone)
    DecreasesWhenHeated = 2  // металлы становятся мягче (Iron, Copper)
};

USTRUCT(BlueprintType)
struct GAME_API FMaterialProfile
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    FName MaterialName = NAME_None;
    // Preserve the imported class across profile copies. Ignore it if a
    // reaction has replaced the identity without rebuilding the profile.
    UPROPERTY() FName CatalogOriginId = NAME_None;
    UPROPERTY() EMaterialType CatalogPhysicalType = EMaterialType::Stone;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float Density_kgm3 = 2600.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float HeatCapacity_JkgK = 840.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float ThermalConductivity_WmK = 2.f;
    // Dimensionless grey-body coefficient. Unknown materials do not radiate.
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float Emissivity = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float MeltingPoint_K = 1700.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float BoilingPoint_K = 3000.f;

    // Энтальпийная модель (MAT-H1). Нули — явный fallback: эффективные значения
    // берутся из HeatCapacity_JkgK, плато отсутствуют (legacy поведение).
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float SpecificHeatSolid_JkgK = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float SpecificHeatLiquid_JkgK = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float SpecificHeatGas_JPerKgK = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float LatentHeatFusion_JPerKg = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float LatentHeatVaporization_JPerKg = 0.f;

    // Authored кривая сжатия — static array не может быть UPROPERTY в Blueprint
    float CompressionCurve[10] = {0.f,0.05f,0.12f,0.22f,0.35f,0.5f,0.67f,0.8f,0.92f,1.f};
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    float InternalEnergy_J = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    float Temperature_K = 293.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    EMaterialPhase Phase = EMaterialPhase::Solid;
    // LOG-44: gradual solid fraction (1=fully solid, 0=fully liquid/gas) driven by
    // enthalpy across the fusion plateau — partial freezing/melting (slush), not a
    // binary switch. Updated by AddHeatEnergy from the latent-heat plateau.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    float SolidFraction = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ElectricalConductivity = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float DielectricStrength = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float YoungModulus_GPa = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Plasticity = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ThermalExpansion_1perK = 0.f;
    // F2a (D2): пористость (доля 0..1) и предел прочности на растяжение, МПа —
    // экспортируются из UMaterialData::ToProfile (CSV porosity / tensile_strength).
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Porosity = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float TensileStrength_MPa = 0.f;
    // F2b (LOG-17): энергия активации Arrhenius, Дж/моль (CSV activation_energy).
    // 0 — fallback на дефолт реакции в ChemTuning (пиролиз 120 / окисление 150 кДж/моль).
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ActivationEnergy_Jmol = 0.f;
    // F2b: per-body прогресс контактной реакции (bounded 0..1, интегрируется k(T)*dt).
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float ContactReactionProgress = 0.f;
    // F2b: per-body накопленное время условий трансформации (изоляция тел,
    // заменяет процесс-глобальный таймер MaterialTransform).
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) float TransformProgressSeconds = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float PlasticDeformation = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bIsFlammable = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bIsMagnetic = false;
    // Способность к окислению (металлы). Реакции/трансформации работают по флагу,
    // а не по имени материала.
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bCanOxidize = false;
    // Пиролиз: материал обугливается при длительном нагреве (Wood -> Charcoal)
    // и служит топливом контактного горения в газовой среде.
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bCharsWhenHeated = false;
    // Трескается в контакте с замерзающей жидкостью (Stone).
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bCracksWhenFrozen = false;
    // Жидкость, расширяющаяся при замерзании и способная трескать хрупкие тела (Water).
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bIsFreezable = false;
    // Organic matter decomposes instead of melting (D5/DATA-2): t_melt is the
    // decomposition point; Phase=Liquid is forbidden (same bug class as MAT-H2 air).
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bDecomposesInsteadOfMelting = false;
    // Базовая магическая проводимость, единицы игровой шкалы (0 — не проводит).
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MagicalConductivity = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) EBrittlenessResponse BrittlenessResponse = EBrittlenessResponse::Constant;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MagnetizationLevel = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float OxidationLevel = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float FractureThreshold = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Brittleness = 0.f;

    void ApplyFieldDelta(const FFieldState& Delta, float dt_s, float mass_kg);
    // IMP2-01B: transactional overload (optional stable scope/sequence/generation key).
    MaterialHeatDebitContract::ECommitStatus ApplyFieldDeltaTxn(const FFieldState& Delta, float dt_s, float mass_kg,
        const MaterialHeatDebitContract::FTxnKey& Key, uint64_t ExpectedRevision = 0, bool bCheckRevision = false);
    float GetMagicalConductivity() const;
    float GetEffectiveBrittleness() const;
    float GetEffectiveStrength() const;
    float GetEffectiveConductivity() const
    {
        // IMP-01B candidate: single source of truth for sigma(Ox) lives in the isolated contract.
        // Default model == Alpha05 legacy (EC already mutated by oxidation, then multiplied by
        // (1-Ox) again). Candidate model: sigma = EC_baseline * (1 - 0.1*Ox), path independent.
        // OPEN POLICY (D-2): switching the model is an owner decision; nothing is activated here.
        return MaterialConductivityContract::EffectiveSigma(ElectricalConductivity, OxidationLevel);
    }

    // D2 (I): SI-аксессоры термошока σ = E·α·ΔT. Профиль хранит E в ГПа,
    // tensile в МПа (экспорт CSV F2a); напряжение и сравнение считаются в Па.
    float GetYoungModulusPa() const { return FMath::Max(0.f, YoungModulus_GPa) * 1.0e9f; }
    float GetTensileStrengthPa() const { return FMath::Max(0.f, TensileStrength_MPa) * 1.0e6f; }

    // Энтальпия: удельная теплоёмкость фазы с fallback-цепочкой (gas -> liquid -> solid -> HeatCapacity).
    float GetSpecificHeatForPhase(EMaterialPhase InPhase) const;
    // Удельная энтальпия h, Дж/кг; репер h=0 при 0 K твёрдой фазы; плато плавления/кипения включены.
    float EnthalpyJPerKgAtTemperature(float TemperatureK) const;
    double VaporMassFraction(double SpecificJkg) const;
    // Обратимый расчёт (h -> температура + фаза). На плато температура зафиксирована,
    // фаза — исходная плато (solid на плато плавления, liquid на плато кипения),
    // пока скрытая теплота не поглощена полностью.
    void GetStateFromEnthalpy(float EnthalpyJPerKg, float& OutTemperatureK, EMaterialPhase& OutPhase) const;
    // Signed joules from this body to Other. Conductance integral in J/K.
    double ContactEnergyJ(double MassKg,const FMaterialProfile& Other,double OtherKg,double Gdt) const;
    // Добавляет HeatJoules к InternalEnergy_J (при legacy-состоянии энергия
    // лениво инициализируется из Temperature_K) и перевыводит Temperature_K/Phase.
    float AddHeatEnergy(float HeatJoules, float MassKg);
    // IMP2-01B: write an already-validated committed energy (no second debit/accounting).
    // Re-derives Temperature_K/Phase/SolidFraction exactly like the tail of AddHeatEnergy.
    float ApplyCommittedEnergy(float NewEnergyJ, float MassKg);

    // FIELD-RES-1: объёмный равномерный депозит (полный охват поля);
    // семантика AddHeatEnergy не меняется.
    float AddVolumetricHeatEnergy(float HeatJoules, float MassKg);
};

inline FMaterialProfile MakeStoneProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Stone"));
    P.ThermalConductivity_WmK = 2.f;
    P.bCracksWhenFrozen = true;
    P.MagicalConductivity = 0.7f;
    P.BrittlenessResponse = EBrittlenessResponse::IncreasesWhenHeated;
    return P;
}

inline FMaterialProfile MakeIronProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Iron"));
    P.Density_kgm3 = 7874.f;
    P.HeatCapacity_JkgK = 449.f;
    P.ThermalConductivity_WmK = 80.f;
    P.MeltingPoint_K = 1811.f;
    P.BoilingPoint_K = 3134.f;
    P.ElectricalConductivity = 1.0f;
    P.DielectricStrength = 1.0f;
    P.YoungModulus_GPa = 200.f;
    P.Plasticity = 0.65f;
    P.ThermalExpansion_1perK = 12.0e-6f;
    P.bIsMagnetic = true;
    P.bCanOxidize = true;
    P.MagicalConductivity = 0.3f;
    P.BrittlenessResponse = EBrittlenessResponse::DecreasesWhenHeated;
    return P;
}

inline FMaterialProfile MakeWaterProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Water"));
    // Same generated CSV revision as the packaged liquid profile.
    P.Density_kgm3 = TerraWaterCatalog::density;
    P.HeatCapacity_JkgK = TerraWaterCatalog::specific_heat_liquid;
    P.ThermalConductivity_WmK = TerraWaterCatalog::kth;
    P.MeltingPoint_K = TerraWaterCatalog::t_melt;
    P.BoilingPoint_K = TerraWaterCatalog::t_boil;
    P.SpecificHeatSolid_JkgK = TerraWaterCatalog::specific_heat_solid;
    P.SpecificHeatLiquid_JkgK = TerraWaterCatalog::specific_heat_liquid;
    P.SpecificHeatGas_JPerKgK = TerraWaterCatalog::specific_heat_gas;
    P.LatentHeatFusion_JPerKg = TerraWaterCatalog::latent_fusion;
    P.LatentHeatVaporization_JPerKg = TerraWaterCatalog::latent_vaporization;
    P.DielectricStrength = 0.1f;
    P.bIsFreezable = true;
    P.MagicalConductivity = 1.f;
    return P;
}

inline FMaterialProfile MakeCopperProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Copper"));
    P.Density_kgm3 = 8960.f;
    P.HeatCapacity_JkgK = 385.f;
    P.ThermalConductivity_WmK = 400.f;
    P.MeltingPoint_K = 1357.f;
    P.BoilingPoint_K = 2835.f;
    P.ElectricalConductivity = 5.8f;
    P.YoungModulus_GPa = 110.f;
    P.Plasticity = 0.55f;
    P.ThermalExpansion_1perK = 16.5e-6f;
    P.bCanOxidize = true;
    P.MagicalConductivity = 0.3f;
    P.BrittlenessResponse = EBrittlenessResponse::DecreasesWhenHeated;
    return P;
}

inline FMaterialProfile MakeWoodProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Wood"));
    P.Density_kgm3 = 600.f;
    P.HeatCapacity_JkgK = 1700.f;
    P.ThermalConductivity_WmK = 0.15f;
    P.MeltingPoint_K = 573.f;
    P.BoilingPoint_K = 573.f;
    P.ElectricalConductivity = 0.0001f;
    P.DielectricStrength = 0.2f;
    P.YoungModulus_GPa = 10.f;
    P.Plasticity = 0.75f;
    P.ThermalExpansion_1perK = 30.0e-6f;
    P.bIsFlammable = true;
    P.bCharsWhenHeated = true;
    P.bDecomposesInsteadOfMelting = true;
    return P;
}

inline FMaterialProfile MakeFleshProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Flesh"));
    P.Density_kgm3 = 1060.f;
    P.HeatCapacity_JkgK = 3500.f;
    P.ThermalConductivity_WmK = 0.5f;
    P.MeltingPoint_K = 333.f;
    P.bIsFlammable = true;
    P.bDecomposesInsteadOfMelting = true;
    return P;
}

inline FMaterialProfile MakeCrystalProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Crystal"));
    P.Density_kgm3 = 2500.f;
    P.HeatCapacity_JkgK = 700.f;
    P.ThermalConductivity_WmK = 1.5f;
    P.DielectricStrength = 5.f;
    P.MagicalConductivity = 2.f;
    return P;
}

inline FMaterialProfile MakeAirProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Air"));
    // B2 (SingleSource): SI triplet from EnvNorm (LOG-18: air has no CSV row).
    const EnvNorm::FSiReference& Si = EnvNorm::ReferenceFor(EMaterialType::Air);
    P.Density_kgm3 = Si.DensityKgPerM3;
    P.HeatCapacity_JkgK = Si.SpecificHeatJPerKgK;
    P.ThermalConductivity_WmK = Si.ConductivityWPerMK;
    // Воздух — газ при комнатной температуре: криогенные точки фазовых переходов,
    // иначе энтальпийная модель перевыводит Phase в Solid при первом AddHeatEnergy.
    P.MeltingPoint_K = 63.f;
    P.BoilingPoint_K = 81.f;
    P.Phase = EMaterialPhase::Gas;
    P.DielectricStrength = 3.f;
    P.MagicalConductivity = 1.5f;
    return P;
}

inline FMaterialProfile MakeIceProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Ice"));
    P.Density_kgm3 = 917.f;
    P.HeatCapacity_JkgK = 2090.f;
    P.ThermalConductivity_WmK = 2.2f;
    P.MeltingPoint_K = 273.15f;
    P.BoilingPoint_K = 373.15f;
    P.SpecificHeatSolid_JkgK = 2090.f;
    // B2: liquid-phase cp is water - one source (EnvNorm, materials.csv:3031).
    P.SpecificHeatLiquid_JkgK = EnvNorm::ReferenceFor(EMaterialType::Water).SpecificHeatJPerKgK;
    P.LatentHeatFusion_JPerKg = 334000.f;
    P.LatentHeatVaporization_JPerKg = 2260000.f;
    P.Brittleness = 0.05f;
    return P;
}

inline FMaterialProfile MakeLavaProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Lava"));
    P.Density_kgm3 = 3100.f;
    P.HeatCapacity_JkgK = 1100.f;
    P.ThermalConductivity_WmK = 2.f;
    // Лава — расплав: температура выше точки плавления, иначе Phase=Liquid вручную
    // расходится с энтальпийной моделью при первом AddHeatEnergy.
    P.MeltingPoint_K = 1200.f;
    P.BoilingPoint_K = 3000.f;
    P.Temperature_K = 1500.f;
    P.Phase = EMaterialPhase::Liquid;
    return P;
}

inline FMaterialProfile MakeCharcoalProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Charcoal"));
    P.Density_kgm3 = 180.f;
    P.HeatCapacity_JkgK = 710.f;
    P.ThermalConductivity_WmK = 0.2f;
    P.bIsFlammable = false;
    return P;
}

inline FMaterialProfile MakeGlassProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Glass"));
    P.Density_kgm3 = 2500.f;
    P.HeatCapacity_JkgK = 840.f;
    P.ThermalConductivity_WmK = 1.f;
    P.DielectricStrength = 10.f;
    P.Brittleness = 0.05f;
    return P;
}

inline FMaterialProfile MakeBoneProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Bone"));
    P.Density_kgm3 = 1900.f;
    P.HeatCapacity_JkgK = 1600.f;
    P.ThermalConductivity_WmK = 0.4f;
    P.Brittleness = 0.4f;
    P.bIsFlammable = true;
    P.bDecomposesInsteadOfMelting = true;
    return P;
}


