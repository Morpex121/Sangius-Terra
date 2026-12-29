#include "MaterialStateComponent.h"

#include "WMS/WmsCopperBridge.h"
#include "../Physics/ChemTuning.h"
#include "MaterialContactReactions.h"
#include "ThermalPropagationSubsystem.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

// Unity-блоб: имена с префиксом D2Thermal, чтобы не столкнуться с соседями.
namespace
{
    // D2 (I): поверхностный узел догоняет bulk за один thermal-тик; ядро
    // отстаёт на время диффузии L²/(kth/(rho*cp)) по полутолщине тела.
    constexpr float D2ThermalSurfaceTauSeconds = 0.25f;
    constexpr float D2ThermalDefaultHalfThicknessM = 0.05f;
    constexpr float D2ThermalMinHalfThicknessM = 0.005f;
}

UMaterialStateComponent::UMaterialStateComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UMaterialStateComponent::OnRegister()
{
    Super::OnRegister();
    if (UWorld* World = GetWorld())
    {
        if (UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>())
        {
            Thermal->RegisterMaterial(this);
        }
        if (UMaterialContactReactions* Reactions = World->GetSubsystem<UMaterialContactReactions>())
        {
            Reactions->RegisterMaterial(this);
        }
    }
}

void UMaterialStateComponent::OnUnregister()
{
    if (UWorld* World = GetWorld())
    {
        if (UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>())
        {
            Thermal->UnregisterMaterial(this);
        }
        if (UMaterialContactReactions* Reactions = World->GetSubsystem<UMaterialContactReactions>())
        {
            Reactions->UnregisterMaterial(this);
        }
    }
    Super::OnUnregister();
}

float UMaterialStateComponent::GetMassKg() const
{
    if (MassKg > 0.f)
    {
        return MassKg;
    }
    if (const AActor* Owner = GetOwner())
    {
        if (const UPrimitiveComponent* Primitive = Owner->FindComponentByClass<UPrimitiveComponent>())
        {
            // Границы в сантиметрах, плотность в кг/м³.
            const FVector Extent = Primitive->Bounds.BoxExtent * 2.0f;
            const float VolumeM3 = Extent.X * Extent.Y * Extent.Z * 1.0e-6f;
            const float DerivedMass = VolumeM3 * FMath::Max(Profile.Density_kgm3, 0.f);
            if (DerivedMass > SMALL_NUMBER)
            {
                return DerivedMass;
            }
        }
    }
    return 1.f;
}

void UMaterialStateComponent::ApplyHeat(float DeltaKelvin)
{
    const float Mass = GetMassKg();
    const float H0 = Profile.EnthalpyJPerKgAtTemperature(Profile.Temperature_K);
    const float H1 = Profile.EnthalpyJPerKgAtTemperature(FMath::Max(0.f, Profile.Temperature_K + DeltaKelvin));
    ApplyHeatEnergy(Mass * (H1 - H0));
}

void UMaterialStateComponent::ApplyHeatEnergy(float DeltaJoules)
{
    FWmsWriteScope WmsAdmission(GetOwner());
    if (!WmsAdmission.Allowed()) return;
    const float Mass = GetMassKg();
    Profile.AddHeatEnergy(DeltaJoules, Mass);
    if (GetPhase() != EMaterialPhase::Solid) bThermalShock = false;
    if (DeltaJoules != 0.f) WmsCopperNotifyActor(GetOwner());
}

bool UMaterialStateComponent::CanExchangeHeat(double Joules) const
{
    const double H=Profile.InternalEnergy_J>0.f?Profile.InternalEnergy_J:
        GetMassKg()*Profile.EnthalpyJPerKgAtTemperature(Profile.Temperature_K);
    const double Target=H+(Joules+JouleCarryJ);
    return FMath::IsFinite(Target) && Target>=0. && Target<=MAX_flt;
}

void UMaterialStateComponent::ExchangeHeatJ(double Joules)
{
    if(Joules==0. || !CanExchangeHeat(Joules)) return;
    FWmsWriteScope Admission(GetOwner());
    if(!Admission.Allowed()) return;
    if(Profile.InternalEnergy_J<=0.f) ApplyHeatEnergy(0.f);
    const double Before=Profile.InternalEnergy_J;
    const double Request=JouleCarryJ+Joules;
    if(!(Before+Request>=0.) || Before+Request>MAX_flt) return;
    if(float(Before+Request)!=Profile.InternalEnergy_J)
        ApplyHeatEnergy(float(Request));
    JouleCarryJ=Request-(double(Profile.InternalEnergy_J)-Before);
}

void UMaterialStateComponent::ApplyVolumetricHeatEnergy(float DeltaJoules)
{
    FWmsWriteScope WmsAdmission(GetOwner());
    if (!WmsAdmission.Allowed()) return;
    const float Mass = GetMassKg();
    const float TempBeforeK = Profile.Temperature_K;
    if (!bThermalNodesInitialized)
    {
        SurfaceTemperatureK = TempBeforeK;
        CoreTemperatureK = TempBeforeK;
        bThermalNodesInitialized = true;
    }
    Profile.AddVolumetricHeatEnergy(DeltaJoules, Mass);
    const float DeltaT = Profile.Temperature_K - TempBeforeK;
    SurfaceTemperatureK += DeltaT;
    CoreTemperatureK += DeltaT;
    EvaluateThermalShock();
    if (DeltaJoules != 0.f) WmsCopperNotifyActor(GetOwner());
}

void UMaterialStateComponent::UpdateThermal(float DeltaSeconds)
{
    if (DeltaSeconds <= 0.f)
        return;
    const float CoolingRate = DissipationCoefficient * Profile.GetEffectiveConductivity();
    const float TemperatureDifference = Profile.Temperature_K - AmbientTemperatureK;
    const float TargetTemperature = FMath::Max(0.f, Profile.Temperature_K - CoolingRate * TemperatureDifference * DeltaSeconds);
    const float Mass = GetMassKg();
    const float H0 = Profile.EnthalpyJPerKgAtTemperature(Profile.Temperature_K);
    const float H1 = Profile.EnthalpyJPerKgAtTemperature(TargetTemperature);
    ApplyHeatEnergy(Mass * (H1 - H0));
}

void UMaterialStateComponent::UpdateBurning(float DeltaSeconds)
{
    FWmsWriteScope WmsAdmission(GetOwner());
    if (!WmsAdmission.Allowed()) return;
    if (!bIsBurning || DeltaSeconds <= 0.f)
        return;

    // LOG-17/F2b: топливо — бюджет времени горения; потреблённая МАССА за тик
    // = MassKg * (сожжённые секунды / полный бюджет). Тепло выделяется РОВНО
    // ОДИН раз на потреблённую массу через AddHeatEnergy (duplicate fixed heat
    // "до max(T+25, 450K) каждый тик" удалён; контактный дубль убран в
    // MaterialContactReactions::ProcessContacts).
    if (FuelTotalSeconds <= 0.f)
    {
        FuelTotalSeconds = FMath::Max(RemainingFuelSeconds, SMALL_NUMBER);
    }
    // Бюджет фиксируется ДО сброса на тике догорания (последняя порция тоже
    // выделяет тепло ровно один раз на потреблённую массу).
    const float FuelBudgetSeconds = FuelTotalSeconds;
    const float BurnedSeconds = FMath::Min(DeltaSeconds, RemainingFuelSeconds);
    RemainingFuelSeconds = FMath::Max(0.f, RemainingFuelSeconds - BurnedSeconds);
    if (RemainingFuelSeconds <= 0.f)
    {
        bIsBurning = false;
        Profile.bIsFlammable = false;
        FuelTotalSeconds = 0.f;
    }
    if (BurnedSeconds <= 0.f)
    {
        return;
    }
    const float Mass = GetMassKg();
    const float ConsumedMassKg = Mass * (BurnedSeconds / FuelBudgetSeconds);
    // Энтальпийная модель: Temperature_K/Phase/InternalEnergy_J согласованы.
    Profile.AddHeatEnergy(ConsumedMassKg * ChemTuning::ExothermicEnergy, Mass);
    WmsCopperNotifyActor(GetOwner());
}

EMaterialPhase UMaterialStateComponent::GetPhase() const
{
    // Phase follows the enthalpy model (Profile.Phase, maintained by AddHeatEnergy
    // via GetStateFromEnthalpy), not temperature alone: on the fusion plateau T sits
    // at t_melt while the body is still Solid until latent heat is fully absorbed.
    return Profile.Phase;
}

bool UMaterialStateComponent::ShouldFracture(float ThermalShock) const
{
    return GetPhase() == EMaterialPhase::Solid && Profile.SolidFraction > 0.f
        && ThermalShock > Profile.FractureThreshold;
}

float UMaterialStateComponent::GetMagicalConductivity() const
{
    return Profile.GetMagicalConductivity();
}

float UMaterialStateComponent::GetThermalGradientK() const
{
    return FMath::Abs(SurfaceTemperatureK - CoreTemperatureK);
}

float UMaterialStateComponent::GetThermalShockStressPa() const
{
    // σ = E·α·ΔT в СИ: E Па (профиль хранит ГПа), α 1/К, ΔT К -> Па.
    // E/α читаются из профиля ассета (CSV young_modulus/thermal_expansion, F2a).
    // A liquid or gas cannot support solid tensile stress. Retain the
    // canonical stress law throughout the partially solid plateau.
    if (GetPhase() != EMaterialPhase::Solid || Profile.SolidFraction <= 0.f) return 0.f;
    return Profile.GetYoungModulusPa() * Profile.ThermalExpansion_1perK * GetThermalGradientK();
}

bool UMaterialStateComponent::EvaluateThermalShock()
{
    FWmsWriteScope WmsAdmission(GetOwner());
    if (!WmsAdmission.Allowed()) return bThermalShock;
    // CANON §5/§7: сравнение против tensile_strength (растяжение), НЕ против
    // strength (сжатие). Гранит: tensile 15.78 МПа, сжатие 150 МПа.
    const float TensilePa = Profile.GetTensileStrengthPa();
    bThermalShock = TensilePa > 0.f && GetThermalShockStressPa() > TensilePa;
    return bThermalShock;
}

void UMaterialStateComponent::UpdateThermalNodes(float DeltaSeconds)
{
    FWmsWriteScope WmsAdmission(GetOwner());
    if (!WmsAdmission.Allowed()) return;
    if (DeltaSeconds <= 0.f)
    {
        return;
    }
    if (!bThermalNodesInitialized)
    {
        SurfaceTemperatureK = Profile.Temperature_K;
        CoreTemperatureK = Profile.Temperature_K;
        bThermalNodesInitialized = true;
    }

    // Постоянная времени ядра из температуропроводности kth/(rho*cp) по
    // наименьшей полутолщине тела (bounds см -> м); fallback 5 см без примитива.
    float HalfThicknessM = D2ThermalDefaultHalfThicknessM;
    if (const AActor* Owner = GetOwner())
    {
        if (const UPrimitiveComponent* Primitive = Owner->FindComponentByClass<UPrimitiveComponent>())
        {
            const FVector Extent = Primitive->Bounds.BoxExtent;
            const float MinHalfExtentCm = static_cast<float>(FMath::Min3(Extent.X, Extent.Y, Extent.Z));
            HalfThicknessM = FMath::Max(MinHalfExtentCm * 0.01f, D2ThermalMinHalfThicknessM);
        }
    }
    const float Density = FMath::Max(Profile.Density_kgm3, 1.f);
    const float SpecificHeat = FMath::Max(Profile.GetSpecificHeatForPhase(Profile.Phase), 1.f);
    const float Conductivity = FMath::Max(Profile.ThermalConductivity_WmK, 0.001f);
    const float DiffusivityM2s = Conductivity / (Density * SpecificHeat);
    const float CoreTauSeconds = FMath::Max(HalfThicknessM * HalfThicknessM / DiffusivityM2s, D2ThermalSurfaceTauSeconds);

    // Экспоненциальная релаксация: устойчива при любом DeltaSeconds. Энергией
    // владеет энтальпийная bulk-модель (Profile.Temperature_K); узлы только
    // оценивают градиент по толщине и не трогают InternalEnergy_J.
    const float SurfaceFactor = 1.f - FMath::Exp(-DeltaSeconds / D2ThermalSurfaceTauSeconds);
    const float CoreFactor = 1.f - FMath::Exp(-DeltaSeconds / CoreTauSeconds);
    SurfaceTemperatureK += (Profile.Temperature_K - SurfaceTemperatureK) * SurfaceFactor;
    CoreTemperatureK += (SurfaceTemperatureK - CoreTemperatureK) * CoreFactor;

    EvaluateThermalShock();
}
