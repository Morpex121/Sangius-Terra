// Minimal catalog row reader + ToProfile mapping adapted from Sangius Terra:
//   Game/Source/Game/Data/MaterialData.h/.cpp (ImportFromRow, ToProfile)
//   Game/Source/Game/Materials/MaterialProfile.h (defaults/fallbacks)
// No physical value is invented: missing CSV fields map through the same
// documented fallback rules as the source implementation.
#pragma once

#include "spf/ThermalMaterial.h"
#include <string>
#include <unordered_map>

namespace spf
{
struct MaterialRecord
{
    std::string Id;
    std::string Name;
    std::string Category;
    std::string PhysicalType;
    std::string Flags;
    std::string ProcessingConstraint;
    std::string Origin;
    int SourceLine = 0;
    std::unordered_map<std::string, std::string> Raw;

    // Raw fields mapped by ImportFromRow (numeric zero means "missing/zero" as in source).
    float Density = 0.f;
    float MeltingPoint = 0.f;
    float BoilingPoint = 0.f;
    float HeatCapacity = 840.f;
    float SpecificHeatSolid = 0.f;
    float SpecificHeatLiquid = 0.f;
    float SpecificHeatGas = 0.f;
    float LatentHeatFusion = 0.f;
    float LatentHeatVaporization = 0.f;
    float ThermalConductivity = 0.f;
    float ElectricalConductivity = 0.f;
    float YoungModulus = 0.f;
    float Plasticity = 0.f;
    float ThermalExpansion = 0.f;
    float DielectricStrength = 0.f;
    float Emissivity = 0.f;
    float Porosity = 0.f;
    float TensileStrength = 0.f;
    float ActivationEnergy = 0.f;
    float CompressiveStrength = 0.f;
    float MagicalConductivity = 0.f;
    float YieldPercent = 0.f;
    float LifeDrain = 0.f;
    float MemoryCapacity = 0.f;
    float TimeResonance = 0.f;
    bool bIsFlammable = false;
    bool bCanOxidize = false;
    bool bCharsWhenHeated = false;
    bool bCracksWhenFrozen = false;
    bool bIsFreezable = false;
    bool bDecomposesInsteadOfMelting = false;
    std::string BrittlenessResponse = "Constant";
};

bool LoadMaterialById(const std::string& CsvPath, const std::string& MaterialId,
    MaterialRecord& Out, std::string& OutError);

FMaterialProfile BuildProfileFromRecord(const MaterialRecord& Record);
}
