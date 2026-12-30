#include "Terrain/StTerrainLakeVolume.h"
#include "World/TerraSystemsSave.h"
#include "Physics/EMNetworkSubsystem.h"
#include "Runes/RunePhysicsTypes.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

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
    constexpr double Root3 = 1.7320508075688772;

    // Flat-top hexagons in world space. Search adjacent columns at the rim
    // so the entire sheet remains inside the REST volume.
    static bool FordCenter(FVector Point, FVector Lake, double Radius,
        double R, FVector& Result)
    {
        const double Step = Root3 * R;
        const double North = Lake.Y + Radius - R;
        const int32 Col = FMath::RoundToInt((Point.X - Lake.X) / (1.5 * R));
        double Best = FMath::Square(2.5 * R);
        bool Found = false;
        for (int32 X = Col - 2; X <= Col + 2; ++X)
        {
            const double OriginY = North - (X % 2 ? Step * .5 : 0.);
            const int32 Row = FMath::RoundToInt((Point.Y - OriginY) / Step);
            for (int32 Y = Row - 2; Y <= Row + 2; ++Y)
            {
                const FVector Candidate(Lake.X + X * 1.5 * R, OriginY + Y * Step, Point.Z);
                if (FVector::Dist2D(Candidate, Lake) > Radius - R + .001) continue;
                const double D = FVector::DistSquared(Candidate, Point);
                if (D < Best)
                {
                    Best = D;
                    Result = Candidate;
                    Found = true;
                }
            }
        }
        return Found;
    }
    static double Spread()
    {
        static const double Factor = FParse::Param(FCommandLine::Get(), TEXT("TerraFord")) ? 10. : 1.;
        return Factor;
    }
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
        if (Spread() > 1.)
        {
            // Reserve exactly the same litre as the shard. Adjacent upper
            // faces share an edge. The smaller bottom ring is submerged.
            const double Area = 1.5 * Root3 * RadiusCm * RadiusCm;
            const double Volume = RunePhysicsTuning::CastEnergyReferenceVolumeM3 * 1.e6;
            const double Depth = 3. * Volume / (Area * (1. + Lower + Lower*Lower));
            for (int32 Level = 0; Level < 3; ++Level)
            {
                const double T = Level * .5;
                const double R = RadiusCm * (Lower + T * (1. - Lower));
                for (int32 I = 0; I < Count; ++I)
                {
                    const double A = I * UE_DOUBLE_PI / 3.;
                    Hull.Emplace(R * FMath::Cos(A), R * FMath::Sin(A), 1. - (1. - T) * Depth);
                }
            }
        }
        else
        {
            Ring(Lower, 1. - DepthCm);
            Ring(1., 1. - BevelCm);
            Ring(Upper, 1.);
        }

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
        // A magical sheet keeps its one-litre volume. Scale the convex hull and
        // render mesh together, leaving the underlying REST surface query-only.
        const double Sxy = Spread();
        Patch->SetWorldScale3D(FVector(Sxy, Sxy, 1. / (Sxy * Sxy)));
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
    const double Footprint = StTerrainLakeThermal::RadiusCm * StTerrainLakeThermal::Spread();
    if (Rest.bFrozen || StTerrainLakeRadiusCm <= Footprint ||
        StTerrainLakeSurfaceCm - StTerrainLakeBedCm < StTerrainLakeThermal::DepthCm) { return false; }

    // Surface projection includes impacts on the top and rim of an existing
    // tile. A shore tile stays entirely inside the water footprint.
    FVector Radial = Hit - StTerrainLakeCenterCm;
    Radial.Z = 0.;
    if (Radial.Size() > StTerrainLakeRadiusCm + .1) { return false; }
    FVector Center = StTerrainLakeCenterCm +
        Radial.GetClampedToMaxSize(StTerrainLakeRadiusCm - Footprint);
    Center.Z = StTerrainLakeSurfaceCm;
    int32 Index = INDEX_NONE;
    const bool bFord = StTerrainLakeThermal::Spread() > 1.;
    if (bFord && !StTerrainLakeThermal::FordCenter(Center, StTerrainLakeCenterCm,
        StTerrainLakeRadiusCm, Footprint, Center)) return false;
    double Nearest = bFord ? .01 : FMath::Square(2. * Footprint);
    for (int32 I = 0; I < LocalLakeCells.Num(); ++I)
    {
        const double D = FVector::DistSquared(Center, LocalLakeCells[I].Center);
        if (D < Nearest) { Index = I; Nearest = D; }
    }

    if (bFord && Index != INDEX_NONE && Id == ERuneId::Isa && LocalLakeCells[Index].Ice.IsValid())
    {
        // Aim across a frozen edge to grow the path one neighbour per cast.
        const FVector Along = Direction.GetSafeNormal2D();
        if (Along.SizeSquared() > .5 && Direction.GetSafeNormal().SizeSquared2D() > .04)
        {
            const double Pitch = Footprint * StTerrainLakeThermal::Root3;
            // Skip intact neighbours, never jump a gap or heat the bulk on failure.
            for (int32 Step = 0; Step < LocalLakeCells.Num(); ++Step)
            {
                FVector Next;
                if (!StTerrainLakeThermal::FordCenter(Center + Along * Pitch, StTerrainLakeCenterCm,
                    StTerrainLakeRadiusCm, Footprint, Next) ||
                    FMath::Abs(FVector::Dist2D(Center, Next) - Pitch) >= .01 ||
                    ((Next - Center) | Along) <= .8 * Pitch) return false;
                Center = Next;
                Index = LocalLakeCells.IndexOfByPredicate([&](const FLocalLakeCell& C)
                    { return C.Center.Equals(Center, .01); });
                if (Index == INDEX_NONE || !LocalLakeCells[Index].Ice.IsValid()) break;
            }
        }
    }
    const auto Package = URuneEffectSolver::BuildEffectPackage(
        {FRune{Id, Magnitude, FVector::ZeroVector}}, Physics->GetProfile().ToEnvironmentState(),
        Direction, Physics->GetActiveResistance());
    if (!Package.bValid || !Package.bHasHeat || !FMath::IsFinite(Package.TemperatureDelta)) { return false; }

    return DepositLakeEnergy(Index, Center, int32(Id), Package.TemperatureDelta, 0.f);
}

bool AStTerrainLakeVolume::FrameLake(UTerraSystemsSave& S,bool Loading)
{
    auto* Bridge=URuneShallowWaterSubsystem::Get(GetWorld());
    auto* State=FindComponentByClass<UMaterialStateComponent>();
    auto* Clock=FindComponentByClass<URunePhysicsComponent>();
    if(!Bridge || !State || !Clock) return false;
    auto* Grid=GetWorld()->GetSubsystem<UEMNetworkSubsystem>();
    auto& Electrical=S.LakeElectrical;
    if(!Loading)
    {
        Clock->CaptureTierClock(Electrical);
        Electrical.StoredCharge=Clock->GetStoredCharge();
        Electrical.InjectionJBySource=Clock->GetMagicInjectionJBySource();
        Electrical.JouleCarryJ=State->JouleCarryJ;
        if(Grid)
        {
            Electrical.NetworkChargeC=Grid->GetNodeCharge(this);
            Grid->ReadInjection(this,Electrical.InjectionA,Electrical.InjectionRemainingS,&Electrical.ContactWaitS);
        }
    }
    if(!FMath::IsFinite(Electrical.StoredCharge) ||
        FMath::Abs(Electrical.StoredCharge)>RunePhysicsTuning::ChargeMax ||
        !FMath::IsFinite(Electrical.NetworkChargeC) || !FMath::IsFinite(Electrical.JouleCarryJ) ||
        !URunePhysicsComponent::ValidTierClock(Electrical) ||
        !UEMNetworkSubsystem::ValidInjection(Electrical.InjectionA,Electrical.InjectionRemainingS,Electrical.ContactWaitS)) return false;
    if((Electrical.NetworkChargeC!=0.f || Electrical.InjectionRemainingS>0.f) &&
        (!Grid || !Grid->AcceptsCurrent(this))) return false;
    for(const auto& Pair:Electrical.InjectionJBySource)
        if(!FMath::IsFinite(Pair.Value)) return false;
    if(!Loading)
    {
        S.LakeProcessRate=Clock->GetStellarField().TimeRate;
        S.LakeActorRate=CustomTimeDilation;
    }
    if(!URunePhysicsComponent::ValidClockRates(S.LakeProcessRate,S.LakeActorRate)) return false;
    auto& Core=Bridge->SphCore();
    auto Rest=Core.GetVolume();
    if(Loading && (Rest.bFrozen || !Core.IceCells().IsEmpty() || Core.ParticleCount()!=0)) return false;
    if(!Loading)
    {
        if(State->GetPhase()!=(Rest.bFrozen ? EMaterialPhase::Solid : EMaterialPhase::Liquid)) return false;
        S.LakePatchCenter=LastPatchCm;
        S.InjectedJ=LocalInjectedJ; S.ReturnedJ=LocalReturnedJ; S.CarryJ=LocalHeatCarryJ;
        S.LakeMass=State->GetMassKg(); S.LakeEnergy=State->Profile.InternalEnergy_J;
        S.LakeK=State->Profile.Temperature_K;
        for(const auto& C:LocalLakeCells)
        {
            auto& V=S.Ice.AddDefaulted_GetRef();
            V.Center=C.Center; V.EnergyJ=C.EnergyJ; V.ReferenceJ=C.ReferenceJ;
            V.MassKg=C.MassKg; V.TemperatureK=C.TemperatureK;
        }
    }
    if(!FMath::IsFinite(S.InjectedJ) || !FMath::IsFinite(S.ReturnedJ) || !FMath::IsFinite(S.CarryJ) ||
       S.Ice.Num()>StTerrainLakeThermal::MaxCells || S.LakeMass!=State->GetMassKg() ||
       !FMath::IsFinite(S.LakeEnergy) || S.LakeEnergy<=0 || !FMath::IsFinite(S.LakeK) || S.LakeK<=0) return false;
    TArray<FLocalLakeCell> Next;
    TArray<int32> Support;
    double Kg=0;
    for(const auto& V:S.Ice)
    {
        if(V.Center.ContainsNaN() || FMath::Abs(V.Center.Z-StTerrainLakeSurfaceCm)>.01 ||
          FVector::Dist2D(V.Center,StTerrainLakeCenterCm)>StTerrainLakeRadiusCm ||
          !FMath::IsFinite(V.TemperatureK) || !FMath::IsFinite(V.EnergyJ) || !FMath::IsFinite(V.ReferenceJ) ||
          V.MassKg!=RunePhysicsTuning::CastPhysReferenceMassKg(State->Profile) || V.MassKg<=0 ||
          Next.ContainsByPredicate([&](const FLocalLakeCell& C){return C.Center.Equals(V.Center,.01);})) return false;
        auto P=State->Profile;
        P.Temperature_K=V.TemperatureK; P.InternalEnergy_J=V.EnergyJ;
        P.AddHeatEnergy(0.f,V.MassKg);
        if(P.Phase!=EMaterialPhase::Solid) return false;
        if(P.SolidFraction>=1.f) Support.Add(Next.Num());
        auto& C=Next.AddDefaulted_GetRef();
        C.Center=V.Center; C.MassKg=V.MassKg; C.EnergyJ=V.EnergyJ;
        C.ReferenceJ=V.ReferenceJ; C.TemperatureK=V.TemperatureK;
        Kg+=C.MassKg;
    }
    double WaterKg=0.;
    double PendingKg=Bridge->PendingThawKg();
    if(!Loading)
    {
        S.bHasImmersionSnapshot=true;
        S.LakeInside=PendingImmersion;
        for(const auto& Weak:StTerrainLakeInsideBodies)
        {
            const auto* Actor=Weak.Get();
            if(!Actor || Actor->IsHidden()) continue;
            const auto Id=ZoneBodyPersistence::ExchangeId(Actor);
            if(Id.IsNone()) continue;
            if(S.LakeInside.Contains(Id)) return false;
            S.LakeInside.Add(Id);
        }
        S.LakeContacts=PendingLakeContacts;
        for(const auto& P:LakeHeatContacts)
        {
            const auto* Actor=P.Key.Get();
            if(!IsValid(Actor) || Actor->IsHidden()) continue;
            const auto Id=ZoneBodyPersistence::ExchangeId(Actor);
            if(Id.IsNone()) continue;
            if(S.LakeContacts.Contains(Id)) return false;
            S.LakeContacts.Add(Id,FVector2D(P.Value.Seconds,P.Value.FractionJ));
        }
    }
    if(S.LakeInside.Contains(NAME_None) || (!S.bHasImmersionSnapshot && !S.LakeInside.IsEmpty())) return false;
    for(const auto& P:S.LakeContacts)
        // Y is the signed sub-ULP request. Older frames only have positive requests.
        if(P.Key.IsNone() || !(P.Value.X>=0.) || !FMath::IsFinite(P.Value.Y) ||
           !FMath::IsFinite(P.Value.X+P.Value.Y)) return false;
    if(!Loading)
    {
        S.LakeBedHeatJ=FMath::Min(BedHeatCreditJ,Core.BedDissipationJ());
        S.LakeContactHeatJ=FMath::Min(ContactHeatCreditJ,Core.EntryDissipationJ());
        S.LiquidPatch.Reset();
        FMemoryWriter Writer(S.LiquidPatch,true);
        Writer<<PendingKg;
        if(!Core.SerializeLiquid(Writer,WaterKg) || !(PendingKg>=0. && PendingKg<=Rest.MassKg)) return false;
        double WholeKg=WaterKg+Kg;
        Writer<<WholeKg;
        return !Writer.IsError();
    }
    auto Candidate=Core;
    if(!S.LiquidPatch.IsEmpty())
    {
        if(S.LiquidPatch.Num()>1024*1024) return false;
        FMemoryReader Reader(S.LiquidPatch,true);
        Reader<<PendingKg;
        if(!Candidate.SerializeLiquid(Reader,WaterKg)) return false;
        double WholeKg=0.;
        Reader<<WholeKg;
        if(Reader.IsError() || Reader.Tell()!=Reader.TotalSize() ||
            !(PendingKg>=0. && PendingKg<=Candidate.GetVolume().MassKg) ||
            !FMath::IsFinite(WholeKg) || FMath::Abs(WholeKg-WaterKg-Kg)>1.e-6 ||
            FMath::Abs(WholeKg-Rest.MassKg)>FMath::Max(1.e-6,Rest.MassKg*1.e-12)) return false;
    }
    if(!(S.LakeContactHeatJ>=0. && S.LakeContactHeatJ<=Candidate.EntryDissipationJ())) return false;
    if(!(S.LakeBedHeatJ>=0. && S.LakeBedHeatJ<=Candidate.BedDissipationJ())) return false;
    if(LocalLakeCells.Num() || Rest.MassKg<Kg || S.LakePatchCenter.ContainsNaN()) return false;
    auto Profile=State->Profile;
    Profile.InternalEnergy_J=S.LakeEnergy;
    Profile.Temperature_K=S.LakeK;
    Profile.AddHeatEnergy(0.f,S.LakeMass);
    if(Profile.Phase!=(Candidate.GetVolume().bFrozen ? EMaterialPhase::Solid : EMaterialPhase::Liquid)) return false;
    if(FParse::Param(FCommandLine::Get(),TEXT("TerraFreeSlipBed"))) Candidate.Params.bViscousBed=false;
    else if(FParse::Param(FCommandLine::Get(),TEXT("TerraViscousBed"))) Candidate.Params.bViscousBed=true;
    for(int32 I:Support)
    {
        Next[I].Ice=StTerrainLakeThermal::StTerrainMakeLakeIce(this,Next[I].Center);
        if(!Next[I].Ice.IsValid())
        {
            for(auto& C:Next) if(C.Ice.IsValid()) C.Ice->DestroyComponent();
            return false;
        }
    }
    if(!Clock->RestoreTierClock(Electrical) || !Clock->RestoreStoredCharge(Electrical.StoredCharge)) return false;
    Clock->SetMagicInjectionJBySource(Electrical.InjectionJBySource);
    State->JouleCarryJ=Electrical.JouleCarryJ;
    if(Grid && Grid->AcceptsCurrent(this))
    {
        if(!Grid->RestoreInjection(this,Electrical.InjectionA,Electrical.InjectionRemainingS,Electrical.ContactWaitS)) return false;
        Grid->RestoreNodeCharge(this,Electrical.NetworkChargeC);
    }
    State->Profile.InternalEnergy_J=S.LakeEnergy;
    State->Profile.Temperature_K=S.LakeK;
    State->ApplyHeatEnergy(0.f);
    if(S.LiquidPatch.IsEmpty())
    {
        Rest.MassKg-=Kg;
        Rest.TemperatureK=State->Profile.Temperature_K;
        Candidate.SetVolume(Rest);
    }
    if(!Clock->RestoreClockRates(S.LakeProcessRate,S.LakeActorRate)) return false;
    Bridge->ReservoirClock=Clock;
    BedHeatCreditJ=S.LakeBedHeatJ;
    ContactHeatCreditJ=S.LakeContactHeatJ;
    Core=MoveTemp(Candidate);
    LastPatchCm=S.LakePatchCenter;
    Bridge->RestoreThawKg(PendingKg);
    LakeHeatContacts.Reset();
    PendingLakeContacts=S.LakeContacts;
    PendingImmersion=S.LakeInside;
    bHasImmersionSnapshot=S.bHasImmersionSnapshot;
    if(!bHasImmersionSnapshot)
        for(const auto& Pair:PendingLakeContacts) PendingImmersion.Add(Pair.Key);
    StTerrainLakeInsideBodies.Reset();
    bLakeEntriesPrimed=false;
    LocalLakeCells=MoveTemp(Next);
    LocalInjectedJ=S.InjectedJ; LocalReturnedJ=S.ReturnedJ; LocalHeatCarryJ=S.CarryJ;
    SyncLakePhase();
    return true;
}

void AStTerrainLakeVolume::ApplyStellarHeat(const FVector& Center, float RadiusCm, float HeatK)
{
    if (!HasAuthority() || !(HeatK > 0.f) || !(RadiusCm > 0.f) || ActorHasTag(TEXT("Indestructible"))) return;
    auto* State = FindComponentByClass<UMaterialStateComponent>();
    if (!State || State->GetPhase() != EMaterialPhase::Liquid) return;
    // Reverse iteration because a melted cell leaves by RemoveAtSwap.
    for (int32 I = LocalLakeCells.Num() - 1; I >= 0; --I)
    {
        const auto Cell = LocalLakeCells[I];
        const double Falloff = 1. - FVector::Dist(Center, Cell.Center) / RadiusCm;
        if (Falloff <= 0.) continue;
        const float HeatJ = Cell.MassKg * State->Profile.GetSpecificHeatForPhase(EMaterialPhase::Solid)
            * HeatK * Falloff;
        if (FMath::IsFinite(HeatJ) && HeatJ > 0.f)
            DepositLakeEnergy(I, Cell.Center, INDEX_NONE, 0.f, HeatJ);
    }
}

bool AStTerrainLakeVolume::DepositLakeEnergy(int32 Index, const FVector& Center, int32 Source,
    float DeltaK, float StellarJ)
{
    auto* State = FindComponentByClass<UMaterialStateComponent>();
    auto* Physics = FindComponentByClass<URunePhysicsComponent>();
    auto* Bridge = URuneShallowWaterSubsystem::Get(GetWorld());
    if (!State || !Physics || !Bridge) return false;
    auto& Core = Bridge->SphCore();
    WaterSph::FVolume Rest = Core.GetVolume();
    if (Rest.bFrozen) return false;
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
    const float TargetK = FMath::Max(0.f, Cell.TemperatureK + DeltaK);
    // Keep the actual enthalpy through repeat hits, including the melt plateau.
    const float RequestedJ = StellarJ > 0.f ? StellarJ : Cell.MassKg * Local.EnthalpyJPerKgAtTemperature(TargetK) - Cell.EnergyJ;
    Local.AddHeatEnergy(RequestedJ, Cell.MassKg);
    const double AddedJ = static_cast<double>(Local.InternalEnergy_J) - Cell.EnergyJ;
    if (AddedJ == 0. || !FMath::IsFinite(AddedJ) || Local.Phase == EMaterialPhase::Gas) { return false; }
    const bool bHadIce = Cell.Ice.IsValid();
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
    Core.SetLakeBulk(Rest);
    if (StellarJ > 0.f && bKeep && bHadIce == bBlock) return true;
    if (StTerrainLakeThermal::Spread() > 1.)
        UE_LOG(LogTemp, Display, TEXT("FORD source=%d xy=(%.2f,%.2f) support=%d cells=%d iceKg=%.3f"),
            Source, Cell.Center.X, Cell.Center.Y, bBlock, LocalLakeCells.Num(), GetLocalIceMassKg());
    // Only the live, liquid lake may change representation. The temperature
    // and sub-ULP heat already belong to this reservoir. No second heater,
    // injected velocity or visual splash is produced by a sampling change.
    const float FieldJ=static_cast<float>(FMath::Abs(AddedJ));
    if(!bKeep && Bridge->IsWorldSimulationActive() && FieldJ>=Core.Params.WakeFieldEnergyJ)
    {
        const double Dx=Core.Params.GrainRadiusNearCm;
        // Inscribe a square surface sample inside the physical footprint,
        // never the inflated visual ford mesh. Respect the existing work cap.
        if(Core.ParticleCount()==0 && Bridge->PendingThawKg()==0. && Core.IceCells().IsEmpty() &&
            Dx>0. && FMath::IsFinite(Dx) && Rest.Bounds.IsValid &&
            Rest.Bounds.IsInsideOrOn(Cell.Center))
        {
            const int32 Cap=FMath::Min(Core.Params.ActiveCapLocal,Core.Params.ActiveCapGlobal);
            const int32 Side=1+FMath::FloorToInt(FMath::Min(63.,FMath::Sqrt(2.)*StTerrainLakeThermal::RadiusCm/Dx));
            if(Cap>0) Core.WakeFromVolume(Cell.Center,StTerrainLakeThermal::RadiusCm,
                FMath::Min(Cap,Side*Side),Cell.MassKg);
        }
        Bridge->WakeOnFieldDeposit(GetWorld(),Cell.Center,FieldJ);
    }
    else Core.NotifyFieldDeposit(FieldJ,Cell.Center);
    PulseSurface(TEXT("ThermalXYT"), Cell.Center, AddedJ < 0.);
    Physics->MarkCastTarget();
    UE_LOG(LogTemp, Display, TEXT("LAKE-THERMAL id=%d added=%.3f J T=%.3f K solid=%.4f reserved=%.6f kg"),
        Source, AddedJ, Cell.TemperatureK, Local.SolidFraction, GetLocalThermalMassKg());
    return true;
}
