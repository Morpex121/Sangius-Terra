#include "Terrain/StTerrainLakeVolume.h"

#include "Components/StaticMeshComponent.h"
#include "ProceduralMeshComponent.h"
#include "Misc/PackageName.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RuneEffectSolver.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneShallowWaterSubsystem.h"

namespace StTerrainLakeThermal
{
    // One cast addresses a one-litre reference volume, not a penetration
    // energy toll. Local ice replaces this mass in REST until it melts.
    constexpr int32 MaxCells = 64;
    constexpr double RadiusCm = 8.;
    // Three homothetic rings form a tapered submerged base, a ridge just
    // above the waterline and a broad asymmetric bevel. All points stay
    // inside the original reservation radius, regardless of rotation.
    constexpr int32 Count = 6;
    constexpr double Outline[Count][2] = {
        {-7.68,-1.70}, {-3.55,-6.50}, {2.60,-6.15}, {7.70,.30}, {4.50,5.60}, {-2.20,6.65}
    };
    constexpr double Lower = .91, Upper = .79, BevelCm = .85;
    constexpr double StTerrainIceArea()
    {
        double Twice = 0.;
        for (int32 I=0; I<Count; ++I)
        {
            const int32 J = (I+1)%Count;
            Twice += Outline[I][0]*Outline[J][1] - Outline[I][1]*Outline[J][0];
        }
        return Twice * .5;
    }
    // Frustum V = A*h*(1+s+s^2)/3. Solve the submerged height rather
    // than rounding the volume or changing the thermal reference mass.
    constexpr double DepthCm = BevelCm +
        (3. * RunePhysicsTuning::CastEnergyReferenceVolumeM3 * 1.e6 / StTerrainIceArea()
        - BevelCm * (1. + Upper + Upper*Upper)) / (1. + Lower + Lower*Lower);

    static UProceduralMeshComponent* StTerrainMakeLakeIce(AStTerrainLakeVolume* Lake, const FVector& Center)
    {
        UMaterialInterface* Ice = nullptr;
        if (FPackageName::DoesPackageExist(TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_LakeShard")))
        {
            Ice = LoadObject<UMaterialInterface>(nullptr,
                TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_LakeShard.MI_ST_LakeShard"));
        }
        if (!Ice)
        {
            Ice = LoadObject<UMaterialInterface>(nullptr,
                TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_GlacierIce.MI_ST_GlacierIce"));
        }
        if (!Ice) { return nullptr; }
        TArray<FVector> Hull, Vertices, Normals;
        TArray<int32> Indices;
        TArray<FVector2D> UV;
        Hull.Reserve(3*Count);
        const double Angle = FMath::Fmod(Center.X*.047 + Center.Y*.133, 2.*UE_DOUBLE_PI);
        const double C = FMath::Cos(Angle), S = FMath::Sin(Angle);
        const auto Ring = [&](double Scale, double Z)
        {
            for (const auto& XY : Outline)
            {
                Hull.Emplace(Scale*(C*XY[0] - S*XY[1]), Scale*(S*XY[0] + C*XY[1]), Z);
            }
        };
        Ring(Lower, 1. - DepthCm);
        Ring(1., 1. - BevelCm);
        Ring(Upper, 1.);

        // Hard edge normals require render duplicates only. Every position
        // comes from the same 18 points as the single simple Chaos hull.
        Vertices.Reserve(60);
        Normals.Reserve(60);
        UV.Reserve(60);
        Indices.Reserve(96);
        const auto Face = [&](const int32* Corners, int32 Num)
        {
            const int32 Base = Vertices.Num();
            const FVector& A = Hull[Corners[0]];
            const FVector N = ((Hull[Corners[1]] - A) ^ (Hull[Corners[2]] - A)).GetSafeNormal();
            for (int32 K=0; K<Num; ++K)
            {
                const FVector& P = Hull[Corners[K]];
                Vertices.Add(P);
                Normals.Add(N);
                UV.Emplace(.5 + P.X/(2.*RadiusCm), .5 + P.Y/(2.*RadiusCm));
                if (K >= 2)
                {
                    Indices.Add(Base);
                    Indices.Add(Base+K);
                    Indices.Add(Base+K-1);
                }
            }
        };
        int32 Bottom[Count], Top[Count];
        for (int32 I=0; I<Count; ++I)
        {
            Bottom[I] = Count-1-I;
            Top[I] = 2*Count+I;
            for (int32 Level=0; Level<2; ++Level)
            {
                const int32 A = Level*Count+I, B = Level*Count+(I+1)%Count;
                const int32 Quad[] = {A, B, B+Count, A+Count};
                Face(Quad, 4);
            }
        }
        Face(Bottom, Count);
        Face(Top, Count);

        auto* Patch = NewObject<UProceduralMeshComponent>(Lake);
        Lake->AddInstanceComponent(Patch);
        Patch->SetupAttachment(Lake->GetWaterCollider());
        Patch->SetAbsolute(true, true, true);
        Patch->SetMobility(EComponentMobility::Movable);
        Patch->PrimaryComponentTick.bCanEverTick = false;
        Patch->bUseComplexAsSimpleCollision = false;
        Patch->SetGenerateOverlapEvents(false);
        Patch->SetCanEverAffectNavigation(false);
        Patch->SetCastShadow(false);
        Patch->ComponentTags.Add(TEXT("LocalLakeIce"));
        Patch->SetWorldLocation(Center);
        Patch->CreateMeshSection(0, Vertices, Indices, Normals, UV,
            TArray<FColor>(), TArray<FProcMeshTangent>(), false);
        Patch->SetMaterial(0, Ice);
        Patch->AddCollisionConvexMesh(Hull);
        Patch->SetCollisionProfileName(TEXT("BlockAllDynamic"));
        Patch->RegisterComponent();
        if (!Patch->IsRegistered())
        {
            Patch->DestroyComponent();
            return nullptr;
        }
        return Patch;
    }
}

double AStTerrainLakeVolume::GetLocalIceMassKg() const
{
    double Total = 0.;
    for (const auto& Cell : LocalLakeCells) { if (Cell.Ice.IsValid()) { Total += Cell.MassKg; } }
    return Total;
}

double AStTerrainLakeVolume::GetLocalThermalMassKg() const
{
    double Total = 0.;
    for (const auto& Cell : LocalLakeCells) { Total += Cell.MassKg; }
    return Total;
}

bool AStTerrainLakeVolume::ApplyLocalThermalRune(ERuneId Id, const FVector& Hit, const FVector& Direction,
    float Magnitude)
{
    if ((Id != ERuneId::Isa && Id != ERuneId::Fehu) || !HasAuthority() || Hit.ContainsNaN()
        || Direction.ContainsNaN() || ActorHasTag(TEXT("Indestructible"))) { return false; }
    auto* State = FindComponentByClass<UMaterialStateComponent>();
    auto* Physics = FindComponentByClass<URunePhysicsComponent>();
    auto* Bridge = URuneShallowWaterSubsystem::Get(GetWorld());
    if (!State || !Physics || !Bridge || State->GetPhase() != EMaterialPhase::Liquid) { return false; }

    auto& Core = Bridge->SphCore();
    WaterSph::FVolume Rest = Core.GetVolume();
    if (Rest.bFrozen || StTerrainLakeRadiusCm <= StTerrainLakeThermal::RadiusCm ||
        StTerrainLakeSurfaceCm - StTerrainLakeBedCm < StTerrainLakeThermal::DepthCm) { return false; }

    // Surface projection includes impacts on the top and rim of an existing
    // tile. A shore tile stays entirely inside the water footprint.
    FVector Radial = Hit - StTerrainLakeCenterCm;
    Radial.Z = 0.;
    if (Radial.Size() > StTerrainLakeRadiusCm + .1) { return false; }
    FVector Center = StTerrainLakeCenterCm +
        Radial.GetClampedToMaxSize(StTerrainLakeRadiusCm - StTerrainLakeThermal::RadiusCm);
    Center.Z = StTerrainLakeSurfaceCm;
    int32 Index = INDEX_NONE;
    double Nearest = FMath::Square(2. * StTerrainLakeThermal::RadiusCm);
    for (int32 I = 0; I < LocalLakeCells.Num(); ++I)
    {
        const double D = FVector::DistSquared(Center, LocalLakeCells[I].Center);
        if (D < Nearest) { Index = I; Nearest = D; }
    }

    const auto Package = URuneEffectSolver::BuildEffectPackage(
        {FRune{Id, Magnitude, FVector::ZeroVector}}, Physics->GetProfile().ToEnvironmentState(),
        Direction, Physics->GetActiveResistance());
    if (!Package.bValid || !Package.bHasHeat || !FMath::IsFinite(Package.TemperatureDelta)) { return false; }

    FMaterialProfile Local = State->Profile;
    FLocalLakeCell Cell;
    const bool bNew = Index == INDEX_NONE;
    if (bNew)
    {
        Cell.Center = Center;
        Cell.MassKg = RunePhysicsTuning::CastPhysReferenceMassKg(Local);
        if (Cell.MassKg <= 0.f || Rest.MassKg < Cell.MassKg) { return false; }
        Cell.TemperatureK = Local.Temperature_K;
        Cell.ReferenceJ = Cell.MassKg * Local.EnthalpyJPerKgAtTemperature(Cell.TemperatureK);
        Cell.EnergyJ = Cell.ReferenceJ;
    }
    else { Cell = LocalLakeCells[Index]; }

    Local.Temperature_K = Cell.TemperatureK;
    Local.InternalEnergy_J = Cell.EnergyJ;
    const float TargetK = FMath::Max(0.f, Cell.TemperatureK + Package.TemperatureDelta);
    // Keep the actual enthalpy through repeat hits, including the melt plateau.
    const float RequestedJ = Cell.MassKg * Local.EnthalpyJPerKgAtTemperature(TargetK) - Cell.EnergyJ;
    Local.AddHeatEnergy(RequestedJ, Cell.MassKg);
    const double AddedJ = static_cast<double>(Local.InternalEnergy_J) - Cell.EnergyJ;
    if (AddedJ == 0. || !FMath::IsFinite(AddedJ) || Local.Phase == EMaterialPhase::Gas) { return false; }
    const bool bKeep = Local.Phase == EMaterialPhase::Solid;
    const bool bBlock = bKeep && Local.SolidFraction >= 1.f;
    if (bNew && bKeep && LocalLakeCells.Num() >= StTerrainLakeThermal::MaxCells) { return false; }
    if (bBlock && !Cell.Ice.IsValid())
    {
        Cell.Ice = StTerrainLakeThermal::StTerrainMakeLakeIce(this, Cell.Center);
        if (!Cell.Ice.IsValid()) { return false; }
    }
    if (!bBlock && Cell.Ice.IsValid())
    {
        Cell.Ice->DestroyComponent();
        Cell.Ice.Reset();
    }

    Cell.EnergyJ = Local.InternalEnergy_J;
    Cell.TemperatureK = Local.Temperature_K;
    LocalInjectedJ += AddedJ;
    if (bKeep)
    {
        if (bNew) { Rest.MassKg -= Cell.MassKg; LocalLakeCells.Add(Cell); }
        else { LocalLakeCells[Index] = Cell; }
    }
    else
    {
        if (!bNew) { Rest.MassKg += Cell.MassKg; LocalLakeCells.RemoveAtSwap(Index); }
        // The bulk state is float and ~1e14 J. Retain all sub-ULP heat in
        // double until representable. Never pay latent fusion a second time.
        const double ExcessJ = static_cast<double>(Cell.EnergyJ) - Cell.ReferenceJ;
        LocalReturnedJ += ExcessJ;
        LocalHeatCarryJ += ExcessJ;
        const double Before = State->Profile.InternalEnergy_J;
        if (Before > 0. && static_cast<float>(Before + LocalHeatCarryJ) != State->Profile.InternalEnergy_J)
        {
            State->ApplyHeatEnergy(static_cast<float>(LocalHeatCarryJ));
            LocalHeatCarryJ -= static_cast<double>(State->Profile.InternalEnergy_J) - Before;
            Rest.TemperatureK = State->Profile.Temperature_K;
        }
    }
    Core.SetVolume(Rest);
    Core.NotifyFieldDeposit(static_cast<float>(FMath::Abs(AddedJ)), Cell.Center);
    PulseSurface(TEXT("ThermalXYT"), Cell.Center, AddedJ < 0.);
    Physics->MarkCastTarget();
    UE_LOG(LogTemp, Display, TEXT("LAKE-THERMAL id=%d added=%.3f J T=%.3f K solid=%.4f reserved=%.6f kg"),
        static_cast<int32>(Id), AddedJ, Cell.TemperatureK, Local.SolidFraction, GetLocalThermalMassKg());
    return true;
}
