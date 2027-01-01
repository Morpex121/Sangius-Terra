#include "RuneBuoyancyComponent.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Runes/WaterSphCore.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "World/TerraWorldFrame.h"
#include "Runes/RunePhysicsComponent.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialStateComponent.h"
#include "Physics/PhysicalUnits.h"

// Unity-blob discipline (AGENTS §3): Buoyancy* prefixes, no file-scope using.
const FName URuneBuoyancyComponent::WaterVolumeTag(TEXT("FluidWaterVolume"));

namespace
{
    // UE centimetre gravity from the SI constant (single source, PhysicalUnits).
    constexpr float BuoyancyGravityCmS2 = static_cast<float>(PhysicalUnits::StandardGravity) * 100.f;

    float BuoyancyBodyDensity(const AActor* Owner)
    {
        if (Owner)
        {
            if (const UMaterialStateComponent* Material = Owner->FindComponentByClass<UMaterialStateComponent>())
            {
                if (Material->Profile.Density_kgm3 > 0.f)
                {
                    return Material->Profile.Density_kgm3;
                }
            }
        }
        // No authored profile: canonical stone (sinks), never a name guess.
        return 2600.f;
    }

    float BuoyancyWaterDensity(const AActor* Volume, float Fallback)
    {
        if (Volume)
        {
            if (const UMaterialStateComponent* Material = Volume->FindComponentByClass<UMaterialStateComponent>())
            {
                if (Material->Profile.Density_kgm3 > 0.f)
                {
                    return Material->Profile.Density_kgm3;
                }
            }
        }
        return Fallback;
    }
}

static void BuoyancyExchange(UPrimitiveComponent* Root,const AActor* Lake,float Fraction,
    float Lift,float DragRate,float DeltaSeconds,WaterSph::FCore* Fluid,WaterSph::FNeighborGrid* Grid)
{
    const auto* Owner=Root->GetOwner();
    const FVector Velocity=Root->GetPhysicsLinearVelocity();
    // Static lift balances world gravity. Only dissipative exchange uses
    // pair time, identically for the resolved impulse and coarse drag.
    const auto* WaterClock=Lake?Lake->FindComponentByClass<URunePhysicsComponent>():nullptr;
    const auto* BodyClock=Owner->FindComponentByClass<URunePhysicsComponent>();
    const float ClockScale=RunePhysicsTuning::TimeRatePairClock(
        WaterClock?WaterClock->GetStellarField().TimeRate:1.f,
        BodyClock?BodyClock->GetStellarField().TimeRate:1.f);
    const double Rate=FMath::Max(0.f,DragRate)*Fraction*ClockScale;
    FVector Reaction;
    const bool Resolved=Rate>0. && Fluid && Fluid->CoupleDrag(Root->Bounds.GetBox(),Root->GetCenterOfMass(),
        Velocity,Root->GetMass(),Rate*DeltaSeconds,Reaction,Grid);
    if(Resolved && !Reaction.IsZero()) Root->AddImpulse(Reaction,NAME_None,false);
    const FVector Drag=Resolved ? FVector::ZeroVector : Velocity*Rate;
    Root->AddForce(FVector(0.,0.,Lift)-Drag,NAME_None,true);
}

void URuneBuoyancyComponent::ApplyLakeForces(UPrimitiveComponent* Root,const AActor* Lake,float Fraction,float DeltaSeconds,WaterSph::FCore* Fluid,WaterSph::FNeighborGrid* Grid)
{
    if(!IsValid(Root) || !Root->IsSimulatingPhysics() || !(Fraction>0.f)) return;
    AActor* Owner=Root->GetOwner();
    if(!Owner || Owner->FindComponentByClass<URuneBuoyancyComponent>()) return;
    const auto* Defaults=GetDefault<URuneBuoyancyComponent>();
    const float Lift=ComputeBuoyancyAccelZ(BuoyancyBodyDensity(Owner),
        BuoyancyWaterDensity(Lake,Defaults->WaterDensity_kgm3),Fraction,BuoyancyGravityCmS2);
    BuoyancyExchange(Root,Lake,Fraction,Lift,Defaults->DragRatePerSecond,DeltaSeconds,Fluid,Grid);
}

URuneBuoyancyComponent::URuneBuoyancyComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
}

float URuneBuoyancyComponent::ComputeSubmergedFraction(const FBox& BodyBounds, const FBox& WaterBounds)
{
    if (!BodyBounds.IsValid || !WaterBounds.IsValid)
    {
        return 0.f;
    }
    const FBox Overlap = BodyBounds.Overlap(WaterBounds);
    if (!Overlap.IsValid)
    {
        return 0.f;
    }
    const float BodyHeight = BodyBounds.Max.Z - BodyBounds.Min.Z;
    if (BodyHeight <= KINDA_SMALL_NUMBER)
    {
        return 0.f;
    }
    const float SubmergedHeight = Overlap.Max.Z - Overlap.Min.Z;
    return FMath::Clamp(SubmergedHeight / BodyHeight, 0.f, 1.f);
}

float URuneBuoyancyComponent::ComputeBuoyancyAccelZ(float BodyDensity_kgm3, float WaterDensity_kgm3,
                                                float SubmergedFraction, float GravityCmS2)
{
    if (BodyDensity_kgm3 <= 0.f || SubmergedFraction <= 0.f)
    {
        return 0.f;
    }
    // Archimedes: F = rhoWater * Vsub * g; a = F/m = g * (rhoWater/rhoBody) * fraction.
    return GravityCmS2 * (WaterDensity_kgm3 / BodyDensity_kgm3)
         * FMath::Clamp(SubmergedFraction, 0.f, 1.f);
}

float URuneBuoyancyComponent::ComputeNetAccelZ(float BodyDensity_kgm3, float WaterDensity_kgm3,
                                           float SubmergedFraction, float GravityCmS2)
{
    return ComputeBuoyancyAccelZ(BodyDensity_kgm3, WaterDensity_kgm3, SubmergedFraction, GravityCmS2)
         - GravityCmS2;
}

URuneBuoyancyComponent* URuneBuoyancyComponent::AddToActor(AActor* Target)
{
    if (!IsValid(Target))
    {
        return nullptr;
    }
    URuneBuoyancyComponent* Component = NewObject<URuneBuoyancyComponent>(Target);
    if (!Component)
    {
        return nullptr;
    }
    Target->AddInstanceComponent(Component);
    Component->RegisterComponent();
    return Component;
}

void URuneBuoyancyComponent::BeginPlay()
{
    Super::BeginPlay();
    RefreshWaterVolumes();
}

UPrimitiveComponent* URuneBuoyancyComponent::ResolveBody() const
{
    const AActor* Owner = GetOwner();
    if (!Owner)
    {
        return nullptr;
    }
    UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Owner->GetRootComponent());
    if (!Primitive || !Primitive->IsSimulatingPhysics())
    {
        return nullptr;
    }
    return Primitive;
}

float URuneBuoyancyComponent::ResolveBodyDensity() const
{
    return BuoyancyBodyDensity(GetOwner());
}

void URuneBuoyancyComponent::RefreshWaterVolumes()
{
    WaterVolumes.Reset();
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* Actor = *It;
        if (Actor && Actor != GetOwner() && Actor->Tags.Contains(WaterVolumeTag))
        {
            WaterVolumes.Add(Actor);
        }
    }
}

void URuneBuoyancyComponent::TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaSeconds, TickType, ThisTickFunction);
    StepBuoyancy(DeltaSeconds);
}

void URuneBuoyancyComponent::StepBuoyancy(float DeltaSeconds)
{
    LastSubmergedFraction = 0.f;
    LastBuoyancyAccelZ = 0.f;
    bInWater = false;

    UPrimitiveComponent* Body = ResolveBody();
    if (!Body)
    {
        return;
    }

    RefreshTimerSeconds -= FMath::Max(DeltaSeconds, 0.f);
    if (RefreshTimerSeconds <= 0.f || WaterVolumes.Num() == 0)
    {
        RefreshWaterVolumes();
        RefreshTimerSeconds = 0.5f;
    }

    const FBox BodyBounds = Body->Bounds.GetBox();
    const float BodyDensity = ResolveBodyDensity();
    AStTerrainLakeVolume* SelectedLake=nullptr;
    float BestFraction = 0.f;
    float WaterDensity = WaterDensity_kgm3;
    for (const TWeakObjectPtr<AActor>& VolumePtr : WaterVolumes)
    {
        AActor* Volume = VolumePtr.Get();
        if (!IsValid(Volume))
        {
            continue;
        }
        float Fraction=0.f;
        if(const auto* Lake=Cast<AStTerrainLakeVolume>(Volume))
        {
            Fraction=static_cast<float>(Lake->WetFraction(BodyBounds));
        }
        else
        {
            FVector Origin,Extent;
            Volume->GetActorBounds(false,Origin,Extent);
            Fraction=ComputeSubmergedFraction(BodyBounds,FBox(Origin-Extent,Origin+Extent));
        }
        if (Fraction > BestFraction)
        {
            SelectedLake=Cast<AStTerrainLakeVolume>(Volume);
            BestFraction = Fraction;
            WaterDensity = BuoyancyWaterDensity(Volume, WaterDensity_kgm3);
        }
    }

    LastSubmergedFraction = BestFraction;
    bInWater = BestFraction > 0.f;
    if (!bInWater)
    {
        return;
    }

    // Upward Archimedes acceleration (gravity is applied by the physics scene;
    // the net direction follows density: wood rises, stone sinks slower than g).
    const float BuoyAccelZ = ComputeBuoyancyAccelZ(BodyDensity, WaterDensity, BestFraction, BuoyancyGravityCmS2);
    LastBuoyancyAccelZ = BuoyAccelZ;
    // The overlap batch skips explicit components. Only the winning volume
    // may exchange momentum, and only its own reservoir may receive heat.
    if(SelectedLake)
    {
        const auto* Frame=FTerraWorldFrame::Get(GetWorld());
        const auto* State=SelectedLake->FindComponentByClass<UMaterialStateComponent>();
        if((Frame && !Frame->CanSimulate()) || (State && State->GetPhase()!=EMaterialPhase::Liquid))
        {
            LastBuoyancyAccelZ=LastSubmergedFraction=0.f;
            bInWater=false;
            return;
        }
        auto* Bridge=URuneShallowWaterSubsystem::Get(GetWorld());
        const auto* Clock=Bridge?Bridge->ReservoirClock.Get():nullptr;
        if(Clock && Clock->GetOwner()==SelectedLake && SelectedLake->HasAuthority() &&
           Bridge->IsWorldSimulationActive())
        {
            if(!(DeltaSeconds>0.f) || !FMath::IsFinite(DeltaSeconds)) return;
            auto& Core=Bridge->SphCore();
            const double Before=Core.EntryDissipationJ();
            BuoyancyExchange(Body,SelectedLake,BestFraction,BuoyAccelZ,DragRatePerSecond,
                DeltaSeconds,&Core,nullptr);
            SelectedLake->DepositContactDissipation(Core.EntryDissipationJ()-Before);
            return;
        }
    }
    Body->AddForce(FVector(0.f, 0.f, BuoyAccelZ), NAME_None, /*bAccelChange*/ true);

    // Water drag: settles floating bodies and gives sinking bodies a terminal speed.
    if (DragRatePerSecond > 0.f)
    {
        const FVector Velocity = Body->GetPhysicsLinearVelocity();
        Body->AddForce(-Velocity * (DragRatePerSecond * BestFraction), NAME_None, /*bAccelChange*/ true);
    }
}
