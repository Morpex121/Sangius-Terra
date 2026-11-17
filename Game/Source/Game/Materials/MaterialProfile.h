#pragma once

#include "CoreMinimal.h"
#include "Runes/FieldState.h"
#include "MaterialProfile.generated.h"

UENUM(BlueprintType)
enum class EMaterialPhase : uint8
{
    Solid = 0,
    Liquid = 1,
    Gas = 2,
    Plasma = 3
};

USTRUCT(BlueprintType)
struct GAME_API FMaterialProfile
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    FName MaterialName = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float Density_kgm3 = 2600.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float HeatCapacity_JkgK = 840.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float MeltingPoint_K = 1700.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float BoilingPoint_K = 3000.f;

    // Authored кривая сжатия — static array не может быть UPROPERTY в Blueprint
    float CompressionCurve[10] = {0.f,0.05f,0.12f,0.22f,0.35f,0.5f,0.67f,0.8f,0.92f,1.f};
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    float InternalEnergy_J = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    float Temperature_K = 293.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    EMaterialPhase Phase = EMaterialPhase::Solid;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ElectricalConductivity = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float DielectricStrength = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float YoungModulus_GPa = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Plasticity = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ThermalExpansion_1perK = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float PlasticDeformation = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bIsFlammable = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bIsMagnetic = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MagnetizationLevel = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float OxidationLevel = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float FractureThreshold = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Brittleness = 0.f;

    void ApplyFieldDelta(const FFieldState& Delta, float dt_s, float mass_kg);
    float GetMagicalConductivity() const;
    float GetEffectiveBrittleness() const;
    float GetEffectiveStrength() const;
    float GetEffectiveConductivity() const { return FMath::Max(0.f, ElectricalConductivity * (1.f - FMath::Clamp(OxidationLevel, 0.f, 1.f))); }
};

inline FMaterialProfile MakeStoneProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Stone"));
    return P;
}

inline FMaterialProfile MakeIronProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Iron"));
    P.Density_kgm3 = 7874.f;
    P.HeatCapacity_JkgK = 449.f;
    P.MeltingPoint_K = 1811.f;
    P.BoilingPoint_K = 3134.f;
    P.ElectricalConductivity = 1.0f;
    P.DielectricStrength = 1.0f;
    P.YoungModulus_GPa = 200.f;
    P.Plasticity = 0.65f;
    P.ThermalExpansion_1perK = 12.0e-6f;
    P.bIsMagnetic = true;
    return P;
}

inline FMaterialProfile MakeWaterProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Water"));
    P.Density_kgm3 = 1000.f;
    P.HeatCapacity_JkgK = 4186.f;
    P.MeltingPoint_K = 273.15f;
    P.BoilingPoint_K = 373.15f;
    P.DielectricStrength = 0.1f;
    return P;
}

inline FMaterialProfile MakeCopperProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Copper"));
    P.Density_kgm3 = 8960.f;
    P.HeatCapacity_JkgK = 385.f;
    P.MeltingPoint_K = 1357.f;
    P.BoilingPoint_K = 2835.f;
    P.ElectricalConductivity = 5.8f;
    P.YoungModulus_GPa = 110.f;
    P.Plasticity = 0.55f;
    P.ThermalExpansion_1perK = 16.5e-6f;
    return P;
}

inline FMaterialProfile MakeWoodProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Wood"));
    P.Density_kgm3 = 600.f;
    P.HeatCapacity_JkgK = 1700.f;
    P.MeltingPoint_K = 573.f;
    P.BoilingPoint_K = 573.f;
    P.ElectricalConductivity = 0.0001f;
    P.DielectricStrength = 0.2f;
    P.YoungModulus_GPa = 10.f;
    P.Plasticity = 0.75f;
    P.ThermalExpansion_1perK = 30.0e-6f;
    P.bIsFlammable = true;
    return P;
}

inline FMaterialProfile MakeFleshProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Flesh"));
    P.Density_kgm3 = 1060.f;
    P.HeatCapacity_JkgK = 3500.f;
    P.MeltingPoint_K = 333.f;
    P.bIsFlammable = true;
    return P;
}

inline FMaterialProfile MakeCrystalProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Crystal"));
    P.Density_kgm3 = 2500.f;
    P.HeatCapacity_JkgK = 700.f;
    P.DielectricStrength = 5.f;
    return P;
}

inline FMaterialProfile MakeAirProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Air"));
    P.Density_kgm3 = 1.2f;
    P.HeatCapacity_JkgK = 1005.f;
    P.Phase = EMaterialPhase::Gas;
    P.DielectricStrength = 3.f;
    return P;
}

inline FMaterialProfile MakeIceProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Ice"));
    P.Density_kgm3 = 917.f;
    P.HeatCapacity_JkgK = 2090.f;
    P.MeltingPoint_K = 273.15f;
    P.Brittleness = 0.05f;
    return P;
}

inline FMaterialProfile MakeLavaProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Lava"));
    P.Density_kgm3 = 3100.f;
    P.HeatCapacity_JkgK = 1100.f;
    P.Phase = EMaterialPhase::Liquid;
    return P;
}

inline FMaterialProfile MakeCharcoalProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Charcoal"));
    P.Density_kgm3 = 180.f;
    P.HeatCapacity_JkgK = 710.f;
    P.bIsFlammable = false;
    return P;
}

inline FMaterialProfile MakeGlassProfile()
{
    FMaterialProfile P;
    P.MaterialName = FName(TEXT("Glass"));
    P.Density_kgm3 = 2500.f;
    P.HeatCapacity_JkgK = 840.f;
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
    P.Brittleness = 0.4f;
    P.bIsFlammable = true;
    return P;
}


