#include "MaterialProfile.h"
#include "HAL/CriticalSection.h"
#include "Misc/ScopeLock.h"

namespace
{
    void MaterialProfileWarnOnce(const FMaterialProfile& Profile, const TCHAR* Kind, const FString& Detail)
    {
        static FCriticalSection WarnLock;
        static TSet<FString> WarnedKeys;
        const FString Key = FString::Printf(TEXT("%s|%s"), *Profile.MaterialName.ToString(), Kind);
        FScopeLock Guard(&WarnLock);
        if (!WarnedKeys.Contains(Key))
        {
            WarnedKeys.Add(Key);
            UE_LOG(LogTemp, Warning, TEXT("MaterialProfile [%s]: %s (%s)"),
                *Profile.MaterialName.ToString(), Kind, *Detail);
        }
    }

    // Якоря кусочно-линейной энтальпии. Все значения cp берутся ТОЛЬКО из
    // FMaterialProfile::GetSpecificHeatForPhase (единый источник cp).
    struct FMaterialEnthalpyAnchors
    {
        float CpSolid;
        float CpLiquid;
        float CpGas;
        float MeltK;
        float BoilK;
        float HMeltStart;
        float HMeltEnd;
        float HBoilStart;
        float HBoilEnd;
        bool bMeltValid;
        bool bBoilValid;
        // D5/DATA-2: органика разлагается вместо плавления — жидкий интервал запрещён.
        bool bNoLiquid;
    };

    FMaterialEnthalpyAnchors MaterialBuildEnthalpyAnchors(const FMaterialProfile& Profile)
    {
        FMaterialEnthalpyAnchors A;
        A.CpSolid = Profile.GetSpecificHeatForPhase(EMaterialPhase::Solid);
        A.CpLiquid = Profile.GetSpecificHeatForPhase(EMaterialPhase::Liquid);
        A.CpGas = Profile.GetSpecificHeatForPhase(EMaterialPhase::Gas);
        A.MeltK = Profile.MeltingPoint_K;
        A.BoilK = Profile.BoilingPoint_K;
        A.bNoLiquid = Profile.bDecomposesInsteadOfMelting;

        const float Lf = FMath::Max(Profile.LatentHeatFusion_JPerKg, 0.f);
        const float Lv = FMath::Max(Profile.LatentHeatVaporization_JPerKg, 0.f);
        A.bMeltValid = A.MeltK > SMALL_NUMBER;

        if (!A.bMeltValid)
        {
            MaterialProfileWarnOnce(Profile, TEXT("missing_t_melt"), TEXT("t_melt<=0, melting plateau omitted"));
        }

        const bool bBoilPositive = A.BoilK > SMALL_NUMBER;
        if (!A.bNoLiquid && !bBoilPositive)
        {
            MaterialProfileWarnOnce(Profile, TEXT("missing_t_boil"), TEXT("t_boil<=0, boiling plateau omitted"));
        }

        if (!A.bNoLiquid && A.bMeltValid && bBoilPositive && A.BoilK <= A.MeltK + SMALL_NUMBER)
        {
            MaterialProfileWarnOnce(Profile, TEXT("degenerate_t_boil"),
                FString::Printf(TEXT("t_boil=%.2f <= t_melt=%.2f, boiling segment omitted"), A.BoilK, A.MeltK));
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
} // namespace

float FMaterialProfile::GetSpecificHeatForPhase(EMaterialPhase InPhase) const
{
    const float CpSolid = FMath::Max(
        SpecificHeatSolid_JkgK > 0.f ? SpecificHeatSolid_JkgK : HeatCapacity_JkgK, 1.f);
    if (bDecomposesInsteadOfMelting || InPhase == EMaterialPhase::Solid)
    {
        return CpSolid;
    }
    const float CpLiquid = FMath::Max(
        SpecificHeatLiquid_JkgK > 0.f ? SpecificHeatLiquid_JkgK : CpSolid, 1.f);
    if (InPhase == EMaterialPhase::Liquid)
    {
        return CpLiquid;
    }
    return FMath::Max(
        SpecificHeatGas_JPerKgK > 0.f ? SpecificHeatGas_JPerKgK : CpLiquid, 1.f);
}

float FMaterialProfile::EnthalpyJPerKgAtTemperature(float TemperatureK) const
{
    const FMaterialEnthalpyAnchors A = MaterialBuildEnthalpyAnchors(*this);
    const float T = FMath::Max(TemperatureK, 0.f);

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
    const FMaterialEnthalpyAnchors A = MaterialBuildEnthalpyAnchors(*this);
    const float H = FMath::Max(EnthalpyJPerKg, 0.f);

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
            OutPhase = EMaterialPhase::Solid; // плавление в процессе
        }
        else if (A.bNoLiquid)
        {
            OutTemperatureK = A.MeltK + (H - A.HMeltEnd) / A.CpGas;
            OutPhase = EMaterialPhase::Gas; // разложение: жидкого интервала нет
        }
        else if (!A.bBoilValid || H < A.HBoilStart)
        {
            OutTemperatureK = A.MeltK + (H - A.HMeltEnd) / A.CpLiquid;
            OutPhase = EMaterialPhase::Liquid;
        }
        else if (H < A.HBoilEnd)
        {
            OutTemperatureK = A.BoilK;
            OutPhase = EMaterialPhase::Liquid; // кипение в процессе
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
    const float SafeMass = FMath::Max(MassKg, SMALL_NUMBER);
    if (InternalEnergy_J <= 0.f && Temperature_K > 0.f)
    {
        // Legacy-состояние: энергия не инициализирована, температура — да.
        // Берём энтальпию из температуры, чтобы старые данные продолжали работать.
        InternalEnergy_J = SafeMass * EnthalpyJPerKgAtTemperature(Temperature_K);
    }
    const float EnergyBefore = InternalEnergy_J;
    InternalEnergy_J = FMath::Max(0.f, InternalEnergy_J + HeatJoules);
    const float HPerKg = InternalEnergy_J / SafeMass;
    GetStateFromEnthalpy(HPerKg, Temperature_K, Phase);
    // LOG-44: gradual solid fraction across the fusion plateau (partial phase).
    const FMaterialEnthalpyAnchors A = MaterialBuildEnthalpyAnchors(*this);
    const float Lf = A.HMeltEnd - A.HMeltStart;
    if (Lf > SMALL_NUMBER)
    {
        SolidFraction = FMath::Clamp((A.HMeltEnd - HPerKg) / Lf, 0.f, 1.f);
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
    const float TemperatureRatio = MeltingPoint_K > SMALL_NUMBER
        ? FMath::Clamp(Temperature_K / MeltingPoint_K, 0.f, 1.f)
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
    const float TemperatureRatio = MeltingPoint_K > SMALL_NUMBER
        ? FMath::Clamp(Temperature_K / MeltingPoint_K, 0.f, 1.f)
        : 0.f;
    return YoungModulus_GPa * (1.f - TemperatureRatio * 0.5f);
}

float FMaterialProfile::GetMagicalConductivity() const
{
    return MagicalConductivity * (1.f - 0.5f * FMath::Clamp(OxidationLevel, 0.f, 1.f));
}

void FMaterialProfile::ApplyFieldDelta(const FFieldState& Delta, float dt_s, float mass_kg)
{
    const float dT = Delta.Temperature * dt_s;
    const float dQ = FMath::Max(mass_kg, 0.f) * GetSpecificHeatForPhase(Phase) * dT;
    AddHeatEnergy(dQ, mass_kg);
}
