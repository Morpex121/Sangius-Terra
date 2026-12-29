// Adapted from Sangius Terra @ de595b56 MaterialProfile.cpp.
// The thermodynamic formulas are retained; only UE containers/logging were replaced.
#include "spf/ThermalMaterial.h"

namespace spf
{
namespace
{
    void MaterialProfileWarnOnce(const FMaterialProfile& Profile, const char* Kind, const std::string& Detail)
    {
        const std::string Key = Profile.MaterialName + "|" + Kind;
        for (const std::string& Existing : Profile.Warnings)
        {
            if (Existing.rfind(Key + ": ", 0) == 0)
            {
                return;
            }
        }
        Profile.Warnings.push_back(Key + ": " + Detail);
    }
}

FMaterialEnthalpyAnchors BuildEnthalpyAnchors(const FMaterialProfile& Profile)
{
    FMaterialEnthalpyAnchors A;
    A.CpSolid = Profile.GetSpecificHeatForPhase(EMaterialPhase::Solid);
    A.CpLiquid = Profile.GetSpecificHeatForPhase(EMaterialPhase::Liquid);
    A.CpGas = Profile.GetSpecificHeatForPhase(EMaterialPhase::Gas);
    A.MeltK = Profile.MeltingPoint_K;
    A.BoilK = Profile.BoilingPoint_K;
    A.bNoLiquid = Profile.bDecomposesInsteadOfMelting;

    const float Lf = FMaterialProfile::Max(Profile.LatentHeatFusion_JPerKg, 0.f);
    const float Lv = FMaterialProfile::Max(Profile.LatentHeatVaporization_JPerKg, 0.f);
    A.bMeltValid = A.MeltK > SPF_SMALL_NUMBER;

    if (!A.bMeltValid)
    {
        MaterialProfileWarnOnce(Profile, "missing_t_melt", "t_melt<=0, melting plateau omitted");
    }

    const bool bBoilPositive = A.BoilK > SPF_SMALL_NUMBER;
    if (!A.bNoLiquid && !bBoilPositive)
    {
        MaterialProfileWarnOnce(Profile, "missing_t_boil", "t_boil<=0, boiling plateau omitted");
    }

    if (!A.bNoLiquid && A.bMeltValid && bBoilPositive && A.BoilK <= A.MeltK + SPF_SMALL_NUMBER)
    {
        MaterialProfileWarnOnce(Profile, "degenerate_t_boil",
            "t_boil <= t_melt, boiling segment omitted");
        A.bBoilValid = false;
    }
    else
    {
        A.bBoilValid = !A.bNoLiquid && bBoilPositive;
    }

    A.HMeltStart = A.bMeltValid ? A.CpSolid * A.MeltK : 0.f;
    A.HMeltEnd = A.bMeltValid ? (A.HMeltStart + Lf) : 0.f;

    if (A.bBoilValid && A.bMeltValid)
    {
        A.HBoilStart = A.HMeltEnd + A.CpLiquid * (A.BoilK - A.MeltK);
        A.HBoilEnd = A.HBoilStart + Lv;
    }
    else if (A.bBoilValid && !A.bMeltValid)
    {
        const EMaterialPhase PreBoilPhase = (Profile.Phase == EMaterialPhase::Gas)
            ? EMaterialPhase::Liquid
            : Profile.Phase;
        const float CpPreBoil = Profile.GetSpecificHeatForPhase(PreBoilPhase);
        A.HBoilStart = CpPreBoil * A.BoilK;
        A.HBoilEnd = A.HBoilStart + Lv;
    }
    else
    {
        A.HBoilStart = A.HMeltEnd;
        A.HBoilEnd = A.HMeltEnd;
    }
    return A;
}

float FMaterialProfile::GetSpecificHeatForPhase(EMaterialPhase InPhase) const
{
    const float CpSolid = Max(
        SpecificHeatSolid_JkgK > 0.f ? SpecificHeatSolid_JkgK : HeatCapacity_JkgK, 1.f);
    if (bDecomposesInsteadOfMelting || InPhase == EMaterialPhase::Solid)
    {
        return CpSolid;
    }
    const float CpLiquid = Max(
        SpecificHeatLiquid_JkgK > 0.f ? SpecificHeatLiquid_JkgK : CpSolid, 1.f);
    if (InPhase == EMaterialPhase::Liquid)
    {
        return CpLiquid;
    }
    return Max(
        SpecificHeatGas_JPerKgK > 0.f ? SpecificHeatGas_JPerKgK : CpLiquid, 1.f);
}

float FMaterialProfile::EnthalpyJPerKgAtTemperature(float TemperatureK) const
{
    const FMaterialEnthalpyAnchors A = BuildEnthalpyAnchors(*this);
    const float T = Max(TemperatureK, 0.f);

    if (A.bMeltValid)
    {
        if (T <= A.MeltK)
        {
            return A.CpSolid * T;
        }
        if (A.bNoLiquid)
        {
            return A.HMeltEnd + A.CpGas * (T - A.MeltK);
        }
        if (!A.bBoilValid || T <= A.BoilK)
        {
            return A.HMeltEnd + A.CpLiquid * (T - A.MeltK);
        }
        return A.HBoilEnd + A.CpGas * (T - A.BoilK);
    }

    if (A.bNoLiquid || !A.bBoilValid)
    {
        return GetSpecificHeatForPhase(Phase) * T;
    }

    const EMaterialPhase PreBoilPhase = (Phase == EMaterialPhase::Gas) ? EMaterialPhase::Liquid : Phase;
    const float CpPreBoil = GetSpecificHeatForPhase(PreBoilPhase);
    if (T <= A.BoilK)
    {
        return CpPreBoil * T;
    }
    return A.HBoilEnd + A.CpGas * (T - A.BoilK);
}

void FMaterialProfile::GetStateFromEnthalpy(float EnthalpyJPerKg, float& OutTemperatureK, EMaterialPhase& OutPhase) const
{
    const FMaterialEnthalpyAnchors A = BuildEnthalpyAnchors(*this);
    const float H = Max(EnthalpyJPerKg, 0.f);

    if (A.bMeltValid)
    {
        if (H < A.HMeltStart)
        {
            OutTemperatureK = H / A.CpSolid;
            OutPhase = EMaterialPhase::Solid;
        }
        else if (H < A.HMeltEnd)
        {
            OutTemperatureK = A.MeltK;
            OutPhase = EMaterialPhase::Solid;
        }
        else if (A.bNoLiquid)
        {
            OutTemperatureK = A.MeltK + (H - A.HMeltEnd) / A.CpGas;
            OutPhase = EMaterialPhase::Gas;
        }
        else if (!A.bBoilValid || H < A.HBoilStart)
        {
            OutTemperatureK = A.MeltK + (H - A.HMeltEnd) / A.CpLiquid;
            OutPhase = EMaterialPhase::Liquid;
        }
        else if (H < A.HBoilEnd)
        {
            OutTemperatureK = A.BoilK;
            OutPhase = EMaterialPhase::Liquid;
        }
        else
        {
            OutTemperatureK = A.BoilK + (H - A.HBoilEnd) / A.CpGas;
            OutPhase = EMaterialPhase::Gas;
        }
        return;
    }

    if (A.bNoLiquid || !A.bBoilValid)
    {
        OutPhase = Phase;
        OutTemperatureK = H / GetSpecificHeatForPhase(OutPhase);
        return;
    }

    const EMaterialPhase PreBoilPhase = (Phase == EMaterialPhase::Gas) ? EMaterialPhase::Liquid : Phase;
    const float CpPreBoil = GetSpecificHeatForPhase(PreBoilPhase);
    if (H < A.HBoilStart)
    {
        OutTemperatureK = H / CpPreBoil;
        OutPhase = PreBoilPhase;
    }
    else if (H < A.HBoilEnd)
    {
        OutTemperatureK = A.BoilK;
        OutPhase = PreBoilPhase;
    }
    else
    {
        OutTemperatureK = A.BoilK + (H - A.HBoilEnd) / A.CpGas;
        OutPhase = EMaterialPhase::Gas;
    }
}

float FMaterialProfile::AddHeatEnergy(float HeatJoules, float MassKg)
{
    const float SafeMass = Max(MassKg, SPF_SMALL_NUMBER);
    if (InternalEnergy_J <= 0.f && Temperature_K > 0.f)
    {
        InternalEnergy_J = SafeMass * EnthalpyJPerKgAtTemperature(Temperature_K);
    }
    const float EnergyBefore = InternalEnergy_J;
    InternalEnergy_J = Max(0.f, InternalEnergy_J + HeatJoules);
    const float HPerKg = InternalEnergy_J / SafeMass;
    GetStateFromEnthalpy(HPerKg, Temperature_K, Phase);
    const FMaterialEnthalpyAnchors A = BuildEnthalpyAnchors(*this);
    const float Lf = A.HMeltEnd - A.HMeltStart;
    if (Lf > SPF_SMALL_NUMBER)
    {
        SolidFraction = Clamp((A.HMeltEnd - HPerKg) / Lf, 0.f, 1.f);
    }
    else
    {
        SolidFraction = (Phase == EMaterialPhase::Solid) ? 1.f : 0.f;
    }
    return InternalEnergy_J - EnergyBefore;
}

float FMaterialProfile::AddVolumetricHeatEnergy(float HeatJoules, float MassKg)
{
    return AddHeatEnergy(HeatJoules, MassKg);
}

float FMaterialProfile::GetEffectiveBrittleness() const
{
    const float TemperatureRatio = MeltingPoint_K > SPF_SMALL_NUMBER
        ? Clamp(Temperature_K / MeltingPoint_K, 0.f, 1.f)
        : 0.f;

    switch (BrittlenessResponse)
    {
    case EBrittlenessResponse::IncreasesWhenHeated:
        return Brittleness * (1.f + (1.f - TemperatureRatio));
    case EBrittlenessResponse::DecreasesWhenHeated:
        return Brittleness * (1.f - TemperatureRatio * 0.5f);
    default:
        return Brittleness;
    }
}

float FMaterialProfile::GetEffectiveStrength() const
{
    const float TemperatureRatio = MeltingPoint_K > SPF_SMALL_NUMBER
        ? Clamp(Temperature_K / MeltingPoint_K, 0.f, 1.f)
        : 0.f;
    return YoungModulus_GPa * (1.f - TemperatureRatio * 0.5f);
}

float FMaterialProfile::GetMagicalConductivity() const
{
    return MagicalConductivity * (1.f - 0.5f * Clamp(OxidationLevel, 0.f, 1.f));
}

} // namespace spf
