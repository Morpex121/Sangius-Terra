// LOG-47 wind layer implementation. Thin reuse: scene wind comes from UE
// (FSceneInterface::GetWindParameters_GameThread, fed by AWindDirectionalSource),
// zone coefficients/pressure/channeling are WorldRules data, thermal breeze is a
// cached hot-body gradient term. No new fluid/air sim is introduced here.
// Unity discipline: RuneWind* prefixes, qualified enums, no file-scope using.

#include "RuneWindSubsystem.h"

#include "RunePhysicsWorldSubsystem.h"
#include "RunePhysicsComponent.h"
#include "RunePhysicsTypes.h"
#include "Materials/MaterialStateComponent.h"
#include "SceneInterface.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Components/PrimitiveComponent.h"
#include "Materials/MaterialParameterCollection.h"
#include "Kismet/KismetMaterialLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RuneWindSubsystem)

namespace
{
	// Matches UMaterialContactReactions' spread cadence (blob-unique name).
	constexpr float RuneWindFireAssistCadenceSeconds = 0.25f;
}

TStatId URuneWindSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(URuneWindSubsystem, STATGROUP_Tickables);
}

void URuneWindSubsystem::Tick(float DeltaTime)
{
	(void)DeltaTime;
	// Visual layer: MPC_Wind_Shared_Data drives foliage/water sway materials.
	RuneWindUpdateMpc();
}

FName URuneWindSubsystem::GetZoneAtPosition(const FVector& Position) const
{
	for (const FZoneSphere& Sphere : ZoneSpheres)
	{
		if (FVector::Dist(Position, Sphere.Center) <= Sphere.RadiusUU)
		{
			return Sphere.ZoneId;
		}
	}
	return FName(TEXT("Default"));
}

void URuneWindSubsystem::SetZoneCoefficients(FName ZoneId, const WorldRules::FWindZoneCoefficients& Coefficients)
{
	ZoneOverrides.FindOrAdd(ZoneId) = Coefficients;
}

void URuneWindSubsystem::AssignZoneSphere(FName ZoneId, const FVector& Center, float RadiusUU)
{
	if (RadiusUU <= 0.f) { return; }
	for (FZoneSphere& Sphere : ZoneSpheres)
	{
		if (Sphere.ZoneId == ZoneId)
		{
			Sphere.Center = Center;
			Sphere.RadiusUU = RadiusUU;
			return;
		}
	}
	FZoneSphere Sphere;
	Sphere.ZoneId = ZoneId;
	Sphere.Center = Center;
	Sphere.RadiusUU = RadiusUU;
	ZoneSpheres.Add(Sphere);
}

FVector URuneWindSubsystem::RuneWindSceneWind(const FVector& Position) const
{
	const UWorld* World = GetWorld();
	if (!World || !World->Scene) { return FVector::ZeroVector; }
	FVector Direction = FVector::ZeroVector;
	float Speed = 0.f, MinGust = 0.f, MaxGust = 0.f;
	World->Scene->GetWindParameters_GameThread(Position, Direction, Speed, MinGust, MaxGust);
	return Direction * Speed;
}

FVector URuneWindSubsystem::RuneWindThermalBreeze(const FVector& Position, const WorldRules::FWindZoneCoefficients& Zone) const
{
	// Thermal breeze: hot bodies push an outflow that falls off linearly to zero
	// at WindThermalBreezeRadiusUU. Sources are cached once per fixed step.
	FVector Breeze = FVector::ZeroVector;
	const float RadiusUU = WorldRules::WindThermalBreezeRadiusUU;
	for (const FHotSource& Source : HotSources)
	{
		const FVector Offset = Position - Source.Location;
		const float DistUU = Offset.Size();
		if (DistUU >= RadiusUU || DistUU < KINDA_SMALL_NUMBER) { continue; }
		const FVector Dir = Offset / DistUU;
		const float Falloff = 1.f - DistUU / RadiusUU;
		Breeze += Dir * (WorldRules::WindThermalBreezeUUPerK * Zone.ThermalBreezeScale * Source.DeltaK * Falloff);
	}
	return Breeze;
}

FVector URuneWindSubsystem::GetWindAtPosition(const FVector& Position) const
{
	const FName ZoneId = GetZoneAtPosition(Position);
	const WorldRules::FWindZoneCoefficients* Zone = ZoneOverrides.Find(ZoneId);
	if (!Zone) { Zone = WorldRules::WindZoneTable().Find(ZoneId); }
	if (!Zone) { Zone = &WorldRules::WindZoneDefault(); }

	FVector Wind = (RuneWindSceneWind(Position) + BaseWindOverride) * Zone->SceneWindScale
		+ Zone->BaseWindUU + Zone->PressureGradientUU;
	Wind += RuneWindThermalBreeze(Position, *Zone);
	// Terrain channeling: the component along the authored axis is boosted
	// (valley/corridor acceleration); cross-axis flow is left untouched.
	if (!Zone->TerrainChannelDir.IsNearlyZero())
	{
		const FVector Axis = Zone->TerrainChannelDir.GetSafeNormal();
		Wind += Axis * FVector::DotProduct(Wind, Axis) * Zone->TerrainChannelBoost;
	}
	return Wind;
}

float URuneWindSubsystem::GetFireSpreadBias(const FVector& SourceLocation, const FVector& TargetLocation) const
{
	const FVector Wind = GetWindAtPosition(SourceLocation);
	if (Wind.Size() < WorldRules::WindMinEffectSpeedUU) { return 1.f; }
	const FVector Dir = (TargetLocation - SourceLocation).GetSafeNormal();
	const float Alignment = FVector::DotProduct(Wind.GetSafeNormal(), Dir);
	return FMath::Max(0.f, 1.f + WorldRules::WindFireSpreadBias * Alignment);
}

void URuneWindSubsystem::RuneWindRefreshHotSources()
{
	HotSources.Reset();
	const URunePhysicsWorldSubsystem* Coord = GetWorld() ? GetWorld()->GetSubsystem<URunePhysicsWorldSubsystem>() : nullptr;
	if (!Coord) { return; }
	for (const TWeakObjectPtr<URunePhysicsComponent>& Weak : Coord->GetRegisteredComponents())
	{
		const URunePhysicsComponent* Comp = Weak.Get();
		if (!Comp || !Comp->GetOwner()) { continue; }
		if (Comp->GetSimLodTier() != URunePhysicsComponent::ESimLodTier::Near) { continue; }
		const float DeltaK = Comp->GetTemperature() - Comp->AmbientTemperature;
		if (DeltaK <= RunePhysicsTuning::SleepTemperatureToleranceK) { continue; }
		FHotSource Source;
		Source.Location = Comp->GetOwner()->GetActorLocation();
		Source.DeltaK = DeltaK;
		HotSources.Add(Source);
	}
}

void URuneWindSubsystem::StepWindPhysics(float DeltaSeconds)
{
	(void)DeltaSeconds; // drag coefficient is per-second; force is applied each fixed step
	URunePhysicsWorldSubsystem* Coord = GetWorld() ? GetWorld()->GetSubsystem<URunePhysicsWorldSubsystem>() : nullptr;
	if (!Coord) { return; }
	RuneWindRefreshHotSources();
	for (const TWeakObjectPtr<URunePhysicsComponent>& Weak : Coord->GetRegisteredComponents())
	{
		URunePhysicsComponent* Comp = Weak.Get();
		if (!Comp || !Comp->GetOwner()) { continue; }
		if (Comp->GetSimLodTier() != URunePhysicsComponent::ESimLodTier::Near) { continue; }
		const FVector WindUU = GetWindAtPosition(Comp->GetOwner()->GetActorLocation());
		Comp->SetSimWind(WindUU);
		if (WindUU.Size() < WorldRules::WindMinEffectSpeedUU) { continue; }
		UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Comp->GetOwner()->GetRootComponent());
		if (!Prim || !Prim->IsSimulatingPhysics()) { continue; }
		const float MassKg = Comp->GetBodyMassKg();
		if (MassKg <= 0.f) { continue; }
		const FVector VelocityUU = Prim->GetPhysicsLinearVelocity();
		// Thin drag toward the wind vector (kg * cm/s^2); never a new air sim.
		Prim->AddForce((WindUU - VelocityUU) * (MassKg * WorldRules::WindForceDragCoefficient), NAME_None, false);
	}
}

float URuneWindSubsystem::DownwindHeatK(const FVector& UnitWind,const FVector& Offset)
{
    if(Offset.SizeSquared()>FMath::Square(double(WorldRules::WindFireSpreadAssistRadiusUU))) return 0.f;
    const double Alignment=FVector::DotProduct(UnitWind,Offset.GetSafeNormal());
    if(!(Alignment>0.)) return 0.f;
    if(FireSpreadAssistCount<MAX_int32) ++FireSpreadAssistCount;
    return float(WorldRules::WindFireSpreadAssistHeatK*Alignment);
}

void URuneWindSubsystem::StepFireSpreadAssist(float DeltaSeconds)
{
	FireSpreadAccumulator += DeltaSeconds;
	if (FireSpreadAccumulator < RuneWindFireAssistCadenceSeconds) { return; }
	FireSpreadAccumulator = 0.f;
	URunePhysicsWorldSubsystem* Coord = GetWorld() ? GetWorld()->GetSubsystem<URunePhysicsWorldSubsystem>() : nullptr;
	if (!Coord) { return; }

	// Gather rune-physics bodies carrying a material state (the burning state
	// machine itself stays owned by UMaterialContactReactions; this layer only
	// adds DIRECTIONAL assist heat on top of its isotropic spread).
	struct FWindFireBody { UMaterialStateComponent* Material = nullptr; FVector Location = FVector::ZeroVector; };
	TArray<FWindFireBody> Bodies;
	for (const TWeakObjectPtr<URunePhysicsComponent>& Weak : Coord->GetRegisteredComponents())
	{
		URunePhysicsComponent* Comp = Weak.Get();
		AActor* Owner = Comp ? Comp->GetOwner() : nullptr;
		if (!Owner || Owner->IsHidden()) { continue; }
		UMaterialStateComponent* Material = Owner->FindComponentByClass<UMaterialStateComponent>();
		if (!Material) { continue; }
		FWindFireBody Body;
		Body.Material = Material;
		Body.Location = Owner->GetActorLocation();
		Bodies.Add(Body);
	}
	for (const FWindFireBody& Src : Bodies)
	{
		if (!Src.Material->bIsBurning) { continue; }
		const FVector WindUU = GetWindAtPosition(Src.Location);
		if (WindUU.Size() < WorldRules::WindMinEffectSpeedUU) { continue; }
		const FVector WindDir = WindUU.GetSafeNormal();
		for (const FWindFireBody& Dst : Bodies)
		{
			if (Dst.Material == Src.Material || Dst.Material->bIsBurning) { continue; }
			if (!Dst.Material->Profile.bIsFlammable || Dst.Material->RemainingFuelSeconds <= 0.f) { continue; }
			const FVector Offset = Dst.Location - Src.Location;
			if (Offset.Size() > WorldRules::WindFireSpreadAssistRadiusUU) { continue; }
            const float Heat=DownwindHeatK(WindDir,Offset);
            if(Heat>0.f) Dst.Material->ApplyHeat(Heat);
		}
	}
}

void URuneWindSubsystem::RuneWindUpdateMpc()
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	if (!bMpcLoadAttempted)
	{
		bMpcLoadAttempted = true;
		WindMpc = LoadObject<UMaterialParameterCollection>(nullptr,
			TEXT("/Game/Advanced_Auto_Material/Material_Parameters/MPC_Wind_Shared_Data.MPC_Wind_Shared_Data"));
	}
	if (!WindMpc) { return; }
	FVector Reference = FVector::ZeroVector;
	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		if (const APawn* Pawn = PC->GetPawn()) { Reference = Pawn->GetActorLocation(); }
	}
	const FVector WindUU = GetWindAtPosition(Reference);
	UKismetMaterialLibrary::SetVectorParameterValue(World, WindMpc, FName(TEXT("Wind")),
		FLinearColor(WindUU.X, WindUU.Y, WindUU.Z, 0.f));
	UKismetMaterialLibrary::SetScalarParameterValue(World, WindMpc, FName(TEXT("Speed")), WindUU.Size());
}