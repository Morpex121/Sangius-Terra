#include "MaterialProfile.h"
#include "Materials/MaterialHeatDebitContract.h"
#include <cmath>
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

double FMaterialProfile::VaporMassFraction(double SpecificJkg) const
{
    if (!FMath::IsFinite(SpecificJkg)) return 0.;
    const auto A = MaterialBuildEnthalpyAnchors(*this);
    if (!A.bBoilValid || SpecificJkg <= A.HBoilStart) return 0.;
    if (SpecificJkg >= A.HBoilEnd) return 1.;
    return (SpecificJkg - A.HBoilStart) / (A.HBoilEnd - A.HBoilStart);
}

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

namespace
{
    // At most four phase boundaries per profile. Traverse in heat-flow order.
    struct FContactCurve
    {
        double Edge[4]={};
        double Slope[5]={};
        int32 Count=0;
        int32 Segment=0;
        void Boundary(double E,double NextSlope)
        {
            Edge[Count++]=E;
            Slope[Count]=NextSlope;
        }
        void Build(const FMaterialProfile& P,double Kg,bool Cooling)
        {
            const auto A=MaterialBuildEnthalpyAnchors(P);
            const double Energy=P.InternalEnergy_J>0?double(P.InternalEnergy_J):Kg*P.EnthalpyJPerKgAtTemperature(P.Temperature_K);
            Slope[0]=1./(Kg*P.GetSpecificHeatForPhase(P.Phase));
            if(A.bMeltValid)
            {
                Slope[0]=1./(Kg*A.CpSolid);
                Boundary(Kg*A.HMeltStart,0.);
                Boundary(Kg*A.HMeltEnd,1./(Kg*(A.bNoLiquid?A.CpGas:A.CpLiquid)));
            }
            if(A.bBoilValid && !A.bNoLiquid)
            {
                if(!A.bMeltValid && P.Phase==EMaterialPhase::Gas) Slope[0]=1./(Kg*A.CpLiquid);
                Boundary(Kg*A.HBoilStart,0.);
                Boundary(Kg*A.HBoilEnd,1./(Kg*A.CpGas));
            }
            for(int32 I=0;I<Count;++I)
            {
                if(Edge[I]<=Energy) ++Segment;
                Edge[I]=Cooling?Energy-Edge[I]:Edge[I]-Energy;
            }
        }
    };
}

double FMaterialProfile::ContactEnergyJ(double MassKg,const FMaterialProfile& Other,double OtherKg,double Gdt) const
{
    if(!(MassKg>0 && OtherKg>0 && Gdt>0) || !FMath::IsFinite(MassKg+OtherKg+Gdt)) return 0.;
    const double Delta=double(Temperature_K)-Other.Temperature_K;
    if(!FMath::IsFinite(Delta) || Delta==0.) return 0.;
    if(Delta<0.) return -Other.ContactEnergyJ(OtherKg,*this,MassKg,Gdt);
    FContactCurve Hot,Cold;
    Hot.Build(*this,MassKg,true);
    Cold.Build(Other,OtherKg,false);
    double Gap=Delta,Q=0.;
    // dQ/d(G*t)=Gap. On a latent plateau dT/dQ is zero, including two plateaux.
    while(Gdt>0 && Gap>0)
    {
        while(Hot.Segment>0 && Hot.Edge[Hot.Segment-1]<=Q) --Hot.Segment;
        while(Cold.Segment<Cold.Count && Cold.Edge[Cold.Segment]<=Q) ++Cold.Segment;
        const double ToHot=Hot.Segment?Hot.Edge[Hot.Segment-1]:MAX_dbl;
        const double ToCold=Cold.Segment<Cold.Count?Cold.Edge[Cold.Segment]:MAX_dbl;
        const double Next=FMath::Min(ToHot,ToCold);
        const double Rate=Hot.Slope[Hot.Segment]+Cold.Slope[Cold.Segment];
        const double Amount=Rate>0?Gap*(-std::expm1(-Rate*Gdt))/Rate:Gap*Gdt;
        const double Step=Next-Q;
        if(Amount<=Step || Next==MAX_dbl) return Q+Amount;
        Gdt-=Rate>0?-std::log1p(-Step*Rate/Gap)/Rate:Step/Gap;
        Gap-=Step*Rate;
        Q=Next;
    }
    return Q;
}

float FMaterialProfile::ApplyCommittedEnergy(float NewEnergyJ, float MassKg)
{
    const float SafeMass = FMath::Max(MassKg, SMALL_NUMBER);
    InternalEnergy_J = NewEnergyJ;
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
    return InternalEnergy_J;
}

float FMaterialProfile::AddHeatEnergy(float HeatJoules, float MassKg)
{
    const float SafeMass = FMath::Max(MassKg, SMALL_NUMBER);
    // IMP2-01B: validate and commit atomically on the SAME base the commit uses.
    // The legacy lazy initialisation (U<=0 && T>0) is evaluated as a base value, NOT written
    // before the debit is accepted: a refused debit must leave the profile byte-identical.
    const float BaseEnergy = (InternalEnergy_J <= 0.f && Temperature_K > 0.f)
        ? SafeMass * EnthalpyJPerKgAtTemperature(Temperature_K)
        : InternalEnergy_J;
    const float EnergyBefore = BaseEnergy;
    // IMP-01B/IMP2-01B: candidate macro off -> exact Alpha05 arithmetic max(0, U+Q), bit-identical.
    // Candidate macro on -> a debit that would go below zero is refused atomically (state unchanged).
    {
        const MaterialHeatDebitContract::FCommitResult Commit =
            MaterialHeatDebitContract::CommitAtomic(BaseEnergy, HeatJoules);
        if (Commit.Status != MaterialHeatDebitContract::ECommitStatus::Committed)
        {
            return 0.f;
        }
        InternalEnergy_J = Commit.NewEnergyJ;
    }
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
    // IMP2-02B (R-09): single source of truth in the separate magical contract.
    // Default model == legacy verbatim: MagicalConductivity * (1 - 0.5*FMath::Clamp(Ox,0,1)).
    // Not unified with the electrical contract; D-2/D-6 remain OPEN.
    return MaterialConductivityContract::MagicalConductivityContract::EffectiveSigma(
        MagicalConductivity, OxidationLevel);
}

MaterialHeatDebitContract::ECommitStatus FMaterialProfile::ApplyFieldDeltaTxn(const FFieldState& Delta, float dt_s,
    float mass_kg, const MaterialHeatDebitContract::FTxnKey& Key, uint64_t ExpectedRevision, bool bCheckRevision)
{
    const float dT = Delta.Temperature * dt_s;
    const float dQ = FMath::Max(mass_kg, 0.f) * GetSpecificHeatForPhase(Phase) * dT;
    const float SafeMass = FMath::Max(mass_kg, SMALL_NUMBER);
    // IMP2-01B: one validate+commit transaction on the exact base AddHeatEnergy would use.
    // Units: dQ in J (K/s * s * kg * J/kg/K); base energy in J.
    const float LazyEnergy = (Temperature_K > 0.f)
        ? SafeMass * EnthalpyJPerKgAtTemperature(Temperature_K)
        : InternalEnergy_J;
    const float BaseEnergy = MaterialHeatDebitContract::DebitBaseEnergy(InternalEnergy_J, LazyEnergy);
    const MaterialHeatDebitContract::FCommitResult Commit =
        MaterialHeatDebitContract::CommitAtomic(BaseEnergy, dQ,
            MaterialHeatDebitContract::GActiveModel,
            MaterialHeatDebitContract::ProcessRecord(), &Key, ExpectedRevision, bCheckRevision);
    if (Commit.Status != MaterialHeatDebitContract::ECommitStatus::Committed)
    {
        return Commit.Status; // Refused/Duplicate/Stale: no state write, no heat release
    }
    ApplyCommittedEnergy(Commit.NewEnergyJ, mass_kg);
    return Commit.Status;
}

void FMaterialProfile::ApplyFieldDelta(const FFieldState& Delta, float dt_s, float mass_kg)
{
    // IMP2-01B: untagged call-site path = same atomic transaction with no duplicate/revision key.
    const float dT = Delta.Temperature * dt_s;
    const float dQ = FMath::Max(mass_kg, 0.f) * GetSpecificHeatForPhase(Phase) * dT;
    const float SafeMass = FMath::Max(mass_kg, SMALL_NUMBER);
    const float LazyEnergy = (Temperature_K > 0.f)
        ? SafeMass * EnthalpyJPerKgAtTemperature(Temperature_K)
        : InternalEnergy_J;
    const float BaseEnergy = MaterialHeatDebitContract::DebitBaseEnergy(InternalEnergy_J, LazyEnergy);
    const MaterialHeatDebitContract::FCommitResult Commit =
        MaterialHeatDebitContract::CommitAtomic(BaseEnergy, dQ);
    if (Commit.Status != MaterialHeatDebitContract::ECommitStatus::Committed)
    {
        return;
    }
    ApplyCommittedEnergy(Commit.NewEnergyJ, mass_kg);
}
