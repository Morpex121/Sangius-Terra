#include "Terrain/StTerrainLakeVolume.h"
#include "Components/PrimitiveComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Terrain/TerraWetContact.h"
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
    const double Fraction=WetFraction(Box);
    if(!(Fraction>0.))
    {
        LakeHeatContacts.Remove(Other);
        return;
    }

    auto& Contact = LakeHeatContacts.FindOrAdd(Other);
    TerraWetContact::Exchange(Hot,Water,Rest.MassKg,LocalHeatCarryJ,Fraction,Dt,
        Contact.Seconds,Contact.FractionJ,[this](double J){ BookReservoirHeat(J); });
}

void TerraWetContact::Exchange(UMaterialStateComponent* Hot, UMaterialStateComponent* Water,
    double WaterKg, double LocalHeatCarryJ, double Fraction, double Dt,
    double& Seconds,double& FractionJ,TFunctionRef<void(double)> Deposit)
{
    if(!(WaterKg>0. && Dt>0. && Fraction>0.) || !FMath::IsFinite(Dt)) return;
    auto& A = Hot->Profile;
    auto& B = Water->Profile;
    const double SignedK = double(A.Temperature_K) - B.Temperature_K;
    const double DeltaK = FMath::Abs(SignedK);
    // Positive flux enters the lake. A stored request is not transferred energy.
    const double Direction=SignedK>0. ? 1. : -1.;
    const double Mass = Hot->GetMassKg();
    const double CpA = A.GetSpecificHeatForPhase(A.Phase), CpB = B.GetSpecificHeatForPhase(B.Phase);
    if (!(DeltaK > 0. && Mass > 0. && CpA > 0. && CpB > 0. && A.Density_kgm3 > 0.f &&
        B.Density_kgm3 > 0.f && A.ThermalConductivity_WmK > 0.f && B.ThermalConductivity_WmK > 0.f)) return;
    // Transient conduction between two half spaces. Integrate the t^-1/2
    // flux over this interval, using a wetted equal-volume sphere as area.
    const double EA = std::sqrt(CpA*A.Density_kgm3*A.ThermalConductivity_WmK);
    const double EB = std::sqrt(CpB*B.Density_kgm3*B.ThermalConductivity_WmK);
    const double Radius = std::cbrt(.75*Mass/(UE_DOUBLE_PI*A.Density_kgm3));
    const double Area = 4.*UE_DOUBLE_PI*Radius*Radius*Fraction;

    const double Integral = Dt/(std::sqrt(Seconds+Dt)+std::sqrt(Seconds));
    Seconds += Dt;
    const double Request = 2.*Area*DeltaK*Integral/(std::sqrt(UE_DOUBLE_PI)*(1./EA+1./EB));
    const double Limit = DeltaK/(1./(Mass*CpA)+1./(WaterKg*CpB));
    if (!(Request > 0.) || !FMath::IsFinite(Request)) return;

    if (A.InternalEnergy_J <= 0.f) Hot->ApplyHeatEnergy(0.f);
    if (B.InternalEnergy_J <= 0.f) Water->ApplyHeatEnergy(0.f);
    const double Before = A.InternalEnergy_J;
    const double Supply=Direction>0. ? Before : double(B.InternalEnergy_J)+LocalHeatCarryJ;
    if(!(Supply>0.) || !FMath::IsFinite(Supply)) return;
    const double Pending=FMath::Max(0.,Direction*FractionJ);
    const double Wanted = FMath::Min(FMath::Min(Supply,Limit),Request+Pending);
    const double Unit = double(std::nextafter(A.InternalEnergy_J,TNumericLimits<float>::Max()))-Before;
    if (!(Unit > 0.)) return;
    const float Q = static_cast<float>(std::floor(Wanted/Unit)*Unit);
    if(!FMath::IsFinite(Q)) return;
    if (!(Q > 0.f))
    {
        FractionJ=Direction*Wanted;
        return;
    }
    const float OldK = A.Temperature_K;
    Hot->ApplyHeatEnergy(Direction>0. ? -Q : Q);
    const double Delivered=Direction*(Before-double(A.InternalEnergy_J));
    if(!(Delivered>0.)) return; // refused by the current material owner
    FractionJ=Direction*FMath::Max(0.,Wanted-Delivered);
    if (!Hot->bThermalNodesInitialized)
    {
        Hot->CoreTemperatureK = Hot->SurfaceTemperatureK = OldK;
        Hot->bThermalNodesInitialized = true;
    }
    Hot->SurfaceTemperatureK += A.Temperature_K-OldK;
    Deposit(Before-double(A.InternalEnergy_J));
    Hot->EvaluateThermalShock();
}

void AStTerrainLakeVolume::DepositContactDissipation(double Joules)
{
    if(Joules>0. && FMath::IsFinite(ContactHeatCreditJ+Joules))
    {
        ContactHeatCreditJ+=Joules;
        BookReservoirHeat(Joules);
    }
}

void AStTerrainLakeVolume::DepositBedDissipation(double Joules)
{
    // Stationary bed: the resolved viscous layer heats the fluid.
    // The cumulative bed counter is an audit value, never a second heat source.
    if(Joules>0. && FMath::IsFinite(BedHeatCreditJ+Joules))
    {
        BedHeatCreditJ+=Joules;
        BookReservoirHeat(Joules);
    }
}

void AStTerrainLakeVolume::BookReservoirHeat(double Joules)
{
    LocalHeatCarryJ+=Joules;
    auto* Water=FindComponentByClass<UMaterialStateComponent>();
    auto* Bridge=URuneShallowWaterSubsystem::Get(GetWorld());
    if(!Water || !Bridge) return;
    auto& Core=Bridge->SphCore();
    auto Rest=Core.GetVolume();
    auto& B=Water->Profile;
    const double BulkBefore=B.InternalEnergy_J;
    if(!(BulkBefore>0.) || !(BulkBefore+LocalHeatCarryJ>0.)) return;
    if (static_cast<float>(BulkBefore+LocalHeatCarryJ) != B.InternalEnergy_J)
    {
        Water->ApplyHeatEnergy(static_cast<float>(LocalHeatCarryJ));
        LocalHeatCarryJ -= double(B.InternalEnergy_J)-BulkBefore;
        Rest.TemperatureK = B.Temperature_K;
        Core.SetLakeBulk(Rest);
    }
}
