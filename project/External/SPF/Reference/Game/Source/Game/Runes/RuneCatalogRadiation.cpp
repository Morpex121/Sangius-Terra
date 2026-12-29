#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Materials/MaterialStateComponent.h"
#include "Physics/PhysicalUnits.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include <cmath>

namespace RuneCatalogRadiation
{
    constexpr int32 CandidateBudget = 256;
    constexpr int32 TraceBudget = 32;
    constexpr float HotK = 600.f;
    struct FEndpoint
    {
        URunePhysicsComponent* Physics;
        UMaterialStateComponent* Material;
        FVector Center;
        double AreaM2;
    };

    // Projected disk of a volume-equivalent sphere. Unlike the full tree
    // bounds, the catalogue mass accounts for sparse leaf fill.
    static double Area(const UMaterialStateComponent& Body)
    {
        if (Body.Profile.Density_kgm3 <= 0.f) return 0.;
        const double Volume = Body.GetMassKg() / double(Body.Profile.Density_kgm3);
        return PI * FMath::Square(std::cbrt(Volume * .75 / PI));
    }

    static double HeatCapacity(const UMaterialStateComponent& Body)
    {
        return double(Body.GetMassKg()) * Body.Profile.GetSpecificHeatForPhase(Body.Profile.Phase);
    }

    static double Quantum(float Energy)
    {
        return double(std::nextafter(Energy, TNumericLimits<float>::Max())) - Energy;
    }

    static void Deposit(UMaterialStateComponent& Body, float Joules)
    {
        const float OldK = Body.Profile.Temperature_K;
        if (!Body.bThermalNodesInitialized)
        {
            Body.SurfaceTemperatureK = Body.CoreTemperatureK = OldK;
            Body.bThermalNodesInitialized = true;
        }
        Body.ApplyHeatEnergy(Joules);
        Body.SurfaceTemperatureK += Body.Profile.Temperature_K - OldK;
        Body.EvaluateThermalShock();
    }
}

void URunePhysicsWorldSubsystem::StepCatalogRadiation(float DeltaSeconds)
{
    using namespace RuneCatalogRadiation;
    TArray<FEndpoint, TInlineAllocator<32>> Bodies;
    TArray<int32, TInlineAllocator<8>> Sources;
    static const FName CatalogTag(TEXT("RuneCatalogBody"));
    for (const auto& Weak : Components)
    {
        auto* P = Weak.Get();
        if (!P || P->GetSimLodTier() != URunePhysicsComponent::ESimLodTier::Near ||
            P->GetStellarState().CosmicPhase == ECosmicState::BlackHole) continue;
        auto* Owner = P->GetOwner();
        if (!Owner || Owner->IsHidden() || !Owner->ActorHasTag(CatalogTag)) continue;
        auto* M = Owner->FindComponentByClass<UMaterialStateComponent>();
        auto* Root = Cast<UPrimitiveComponent>(Owner->GetRootComponent());
        if (!Root || !M || !M->IsRegistered() || M->Profile.Emissivity <= 0.f ||
            M->Profile.Emissivity > 1.f || P->GetStellarField().TimeRate <= 0.f) continue;
        const double AreaM2 = Area(*M);
        if (!(AreaM2 > 0.)) continue;
        if (M->Profile.Temperature_K > HotK) Sources.Add(Bodies.Num());
        Bodies.Add(FEndpoint{P,M,Root->Bounds.Origin,AreaM2});
    }
    if (Sources.IsEmpty() || Bodies.Num() < 2)
    {
        RadiationRemainders.Reset();
        RadiationCursor = 0;
        return;
    }

    // Rotate across ordered pairs. Only the hotter endpoint emits to the
    // colder one. Under saturation skipped pairs do not accumulate debt.
    const int32 Count = Sources.Num()*Bodies.Num();
    int32 Rays = 0;
    for (int32 I=0; I<FMath::Min(Count,CandidateBudget) && Rays<TraceBudget; ++I)
    {
        const int32 Index = RadiationCursor % Count;
        RadiationCursor = (Index+1) % Count;
        auto& A = Bodies[Sources[Index/Bodies.Num()]];
        auto& B = Bodies[Index%Bodies.Num()];
        const double Hot = A.Material->Profile.Temperature_K;
        const double Cold = B.Material->Profile.Temperature_K;
        if (Hot <= HotK || Hot <= Cold) continue;
        const double D2 = FVector::DistSquared(A.Center,B.Center)*1.e-4;
        const double AreaFactor = A.AreaM2*B.AreaM2 / FMath::Max(PI*D2, FMath::Max(A.AreaM2,B.AreaM2));
        const double Clock = RunePhysicsTuning::TimeRatePairClock(A.Physics->GetStellarField().TimeRate,
            B.Physics->GetStellarField().TimeRate);
        const double Flux = PhysicalUnits::StefanBoltzmann * (Hot-Cold)*(Hot+Cold)*(Hot*Hot+Cold*Cold);
        const double Request = Flux * AreaFactor * A.Material->Profile.Emissivity *
            B.Material->Profile.Emissivity * DeltaSeconds * Clock;
        if (!FMath::IsFinite(Request) || Request <= 0.) continue;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(RuneCatalogRadiation),false,A.Physics->GetOwner());
        Params.AddIgnoredActor(B.Physics->GetOwner());
        ++Rays;
        if (GetWorld()->LineTraceTestByChannel(A.Center,B.Center,ECC_Visibility,Params)) continue;

        // Bootstrap legacy temperature-only profiles before measuring energy.
        auto& EA = A.Material->Profile.InternalEnergy_J;
        auto& EB = B.Material->Profile.InternalEnergy_J;
        if (EA <= 0.f) A.Material->ApplyHeatEnergy(0.f);
        if (EB <= 0.f) B.Material->ApplyHeatEnergy(0.f);
        const double CA = HeatCapacity(*A.Material), CB = HeatCapacity(*B.Material);
        if (!(CA > 0. && CB > 0. && EA > 0.f)) continue;
        const double Limit = FMath::Min(double(EA), (Hot-Cold)/(1./CA+1./CB));
        // A joule can be smaller than one float ULP on a tonne-scale body.
        // Transfer representable increments at both ends, retaining only
        // the fractional request, never subtracting uncredited energy.
        const FRadiationKey Key(A.Physics,B.Physics);
        const double Wanted = FMath::Min(Limit,Request + RadiationRemainders.FindRef(Key));
        const double Unit = FMath::Max(Quantum(EA),Quantum(float(EB+Wanted)));
        if (!(Unit>0.)) continue;
        const float Q = float(std::floor(Wanted/Unit)*Unit);
        if (RadiationRemainders.Num() < CandidateBudget || RadiationRemainders.Contains(Key))
            RadiationRemainders.Add(Key,Wanted-Q);
        if (Q <= 0.f) continue;
        Deposit(*A.Material,-Q);
        Deposit(*B.Material,Q);
    }
    for (auto It=RadiationRemainders.CreateIterator();It;++It)
    {
        const auto& K = It.Key();
        if (!K.Key.IsValid() || !K.Value.IsValid() || K.Key->GetOwner()->IsHidden() ||
            K.Value->GetOwner()->IsHidden()) It.RemoveCurrent();
    }
}
