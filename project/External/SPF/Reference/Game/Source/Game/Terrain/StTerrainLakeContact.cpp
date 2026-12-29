#include "Terrain/StTerrainLakeVolume.h"
#include "Components/PrimitiveComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include <cmath>

void AStTerrainLakeVolume::ExchangeLakeHeat(AActor* Other, float DeltaSeconds)
{
    auto* Root = Cast<UPrimitiveComponent>(Other->GetRootComponent());
    auto* Hot = Other->FindComponentByClass<UMaterialStateComponent>();
    auto* Water = FindComponentByClass<UMaterialStateComponent>();
    auto* BodyClock = Other->FindComponentByClass<URunePhysicsComponent>();
    auto* LakeClock = FindComponentByClass<URunePhysicsComponent>();
    auto* Bridge = URuneShallowWaterSubsystem::Get(GetWorld());
    if (!Root || !Hot || !Water || !BodyClock || !LakeClock || !Bridge || !Hot->IsRegistered()) return;
    auto& Core = Bridge->SphCore();
    auto Rest = Core.GetVolume();
    if (Rest.bFrozen || Rest.MassKg <= 0.) return;
    const double Dt = double(DeltaSeconds) * RunePhysicsTuning::TimeRatePairClock(
        BodyClock->GetStellarField().TimeRate, LakeClock->GetStellarField().TimeRate);
    if (!(Dt > 0.) || !FMath::IsFinite(Dt)) return;
    const FBox Box = Root->Bounds.GetBox();
    const double Height = Box.Max.Z - Box.Min.Z;
    const double Wet = FMath::Min(Box.Max.Z, double(StTerrainLakeSurfaceCm)) -
        FMath::Max(Box.Min.Z, double(StTerrainLakeBedCm));
    // The overlap broad phase covers a square. Do not cool dry shore corners.
    if (!(Wet > 0. && Height > 0.) ||
        FVector::DistSquared2D(Box.GetCenter(), StTerrainLakeCenterCm) > FMath::Square(double(StTerrainLakeRadiusCm)))
    {
        LakeHeatContacts.Remove(Other);
        return;
    }

    auto& A = Hot->Profile;
    auto& B = Water->Profile;
    const double DeltaK = double(A.Temperature_K) - B.Temperature_K;
    const double Mass = Hot->GetMassKg();
    const double CpA = A.GetSpecificHeatForPhase(A.Phase), CpB = B.GetSpecificHeatForPhase(B.Phase);
    if (!(DeltaK > 0. && Mass > 0. && CpA > 0. && CpB > 0. && A.Density_kgm3 > 0.f &&
        B.Density_kgm3 > 0.f && A.ThermalConductivity_WmK > 0.f && B.ThermalConductivity_WmK > 0.f)) return;
    // Transient conduction between two half spaces. Integrate the t^-1/2
    // flux over this interval, using a wetted equal-volume sphere as area.
    const double EA = std::sqrt(CpA*A.Density_kgm3*A.ThermalConductivity_WmK);
    const double EB = std::sqrt(CpB*B.Density_kgm3*B.ThermalConductivity_WmK);
    const double Radius = std::cbrt(.75*Mass/(UE_DOUBLE_PI*A.Density_kgm3));
    const double Area = 4.*UE_DOUBLE_PI*Radius*Radius*(Wet/Height);
    auto& Contact = LakeHeatContacts.FindOrAdd(Other);
    const double Integral = Dt/(std::sqrt(Contact.Seconds+Dt)+std::sqrt(Contact.Seconds));
    Contact.Seconds += Dt;
    const double Request = 2.*Area*DeltaK*Integral/(std::sqrt(UE_DOUBLE_PI)*(1./EA+1./EB));
    const double Limit = DeltaK/(1./(Mass*CpA)+1./(Rest.MassKg*CpB));
    if (!(Request > 0.) || !FMath::IsFinite(Request)) return;

    if (A.InternalEnergy_J <= 0.f) Hot->ApplyHeatEnergy(0.f);
    if (B.InternalEnergy_J <= 0.f) Water->ApplyHeatEnergy(0.f);
    const double Before = A.InternalEnergy_J;
    const double Wanted = FMath::Min(FMath::Min(Before,Limit),Request+Contact.FractionJ);
    const double Unit = double(std::nextafter(A.InternalEnergy_J,TNumericLimits<float>::Max()))-Before;
    if (!(Unit > 0.)) return;
    const float Q = static_cast<float>(std::floor(Wanted/Unit)*Unit);
    Contact.FractionJ = Wanted-Q;
    if (!(Q > 0.f)) return;
    const float OldK = A.Temperature_K;
    Hot->ApplyHeatEnergy(-Q);
    if (!Hot->bThermalNodesInitialized)
    {
        Hot->CoreTemperatureK = Hot->SurfaceTemperatureK = OldK;
        Hot->bThermalNodesInitialized = true;
    }
    Hot->SurfaceTemperatureK += A.Temperature_K-OldK;
    Hot->EvaluateThermalShock();

    // Credit the measured debit, including any previous sub-ULP heat left
    // by melting ice. Never attribute physical exchange to the Cast ledger.
    const double Received = Before-A.InternalEnergy_J;
    LocalHeatCarryJ += Received;
    const double BulkBefore = B.InternalEnergy_J;
    if (static_cast<float>(BulkBefore+LocalHeatCarryJ) != B.InternalEnergy_J)
    {
        Water->ApplyHeatEnergy(static_cast<float>(LocalHeatCarryJ));
        LocalHeatCarryJ -= double(B.InternalEnergy_J)-BulkBefore;
        Rest.TemperatureK = B.Temperature_K;
        Core.SetVolume(Rest);
    }
}
