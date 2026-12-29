#include "MaterialLabGameMode.h"

#include "MaterialLabFixture.h"
#include "MaterialLabSliceBody.h"
#include "Runes/CompoundGeometry.h"
#include "Runes/SliceRouter.h"
#include "MaterialLabAssets.h"
#include "TestRoomGameMode.h"
#include "Components/StaticMeshComponent.h"
#include "Data/MaterialData.h"
#include "Data/MaterialVisualResolver.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "MaterialLabHeatPad.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RuneBuoyancyComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RuneShallowWaterSubsystem.h"

AMaterialLabGameMode::AMaterialLabGameMode()
{
	// APlayerCharacter is UCLASS(Abstract); the concrete production pawn used by
	// PlayRoom/Polygon/TestRoom game modes is the empty ATestRoomPlayerCharacter.
	DefaultPawnClass = ATestRoomPlayerCharacter::StaticClass();
	// AGameModeBase ships bCanEverTick=false (engine GameModeBase.cpp:278);
	// the LAB-LIVE activation sweep in Tick needs it enabled.
	PrimaryActorTick.bCanEverTick = true;
}

// LAB-UNIFY: placed editor actors carry baked mobility/collision/BodySetup that
// AttachBody cannot fully override. Respawn a FRESH runtime body at the placed
// transform (same path as the test CopyRoom spawns), then attach. Unity-unique name.
static AActor* LabUnifyRespawnPlaced(UWorld* World, AActor* Placed)
{
	if (!World || !Placed)
	{
		return nullptr;
	}
	UStaticMeshComponent* PlacedMesh = Cast<UStaticMeshComponent>(Placed->GetRootComponent());
	UStaticMesh* Mesh = PlacedMesh ? PlacedMesh->GetStaticMesh() : nullptr;
	if (!Mesh)
	{
		return Placed;
	}
	const FVector Loc = Placed->GetActorLocation();
	const FRotator Rot = Placed->GetActorRotation();
	const FVector Scale = PlacedMesh->GetComponentScale();
	const TArray<FName> Tags = Placed->Tags;
	Placed->Destroy();

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Fresh = World->SpawnActor<AActor>(Loc, Rot, Params);
	if (!Fresh)
	{
		return nullptr;
	}
	UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(Fresh);
	Fresh->SetRootComponent(MeshComp);
	MeshComp->SetStaticMesh(Mesh);
	MeshComp->RegisterComponent();
	MeshComp->SetWorldScale3D(Scale);
	// Engine applies the spawn transform only to a native root; root attached after spawn.
	Fresh->SetActorLocation(Loc);
	Fresh->Tags = Tags;
	return Fresh;
}

void AMaterialLabGameMode::StartPlay()
{
	Super::StartPlay();

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// LAB-REBUILD: owner-placed tagged actors ARE the physics bodies. Scan first;
	// the legacy SpawnBody fallback below serves only transient test worlds
	// (PhaseTests/LiveTests anchor contracts), never the authored L_MaterialLab.
	AActor* Copper = nullptr;
	AActor* Iron = nullptr;
	AActor* WoodFloat = nullptr;
	AActor* StoneSink = nullptr;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor)
		{
			continue;
		}
		if (Actor->ActorHasTag(FName(TEXT("Metal_Cu")))) { Copper = Actor; }
		else if (Actor->ActorHasTag(FName(TEXT("Metal_Fe")))) { Iron = Actor; }
		else if (Actor->ActorHasTag(FName(TEXT("Wood_Float")))) { WoodFloat = Actor; }
		else if (Actor->ActorHasTag(FName(TEXT("Stone_Sink")))) { StoneSink = Actor; }
	}

	const bool bPlacedRoom = Copper || Iron || WoodFloat || StoneSink;
	if (bPlacedRoom)
	{
		const FName WoodId = UMaterialLabFixture::FirstWoodId();
		// LAB-UNIFY: PIE == test path. Every tagged placed actor is destroyed and
		// respawned fresh at its transform (no double bodies), then attached.
		Copper = LabUnifyRespawnPlaced(World, Copper);
		Iron = LabUnifyRespawnPlaced(World, Iron);
		WoodFloat = LabUnifyRespawnPlaced(World, WoodFloat);
		StoneSink = LabUnifyRespawnPlaced(World, StoneSink);
		// TREE-REBUILD: the placed SM_Tree_Fracture actors are gone from the map.
		// Six procedural compound trees stand on their recorded anchors
		// (Tree_1..6: X -3750..3750 step 1500, Y 0, bottom on the floor at Z 0),
		// 600 cm tall, built and registered as compounds - nothing else.
		for (int32 Index = 0; Index < MaterialLab::LiveWoodRowCount; ++Index)
		{
			const FVector Anchor(
				MaterialLab::LiveWoodRowShiftXcm + Index * MaterialLab::LiveWoodSpacingCm, 0.f, 0.f);
			MaterialLabSliceBody::SpawnProceduralTree(World, Anchor, 600.f, WoodId,
				FName(*FString::Printf(TEXT("Tree_%d"), Index + 1)));
		}
		// Metals melt, never shatter: both fracture thresholds raised.
		UMaterialLabFixture::AttachBody(Copper, FName(TEXT("Copper")), true);
		UMaterialLabFixture::AttachBody(Iron, FName(TEXT("Iron")), true);
		SliceRouter::RegisterSliceable(Copper);
		SliceRouter::RegisterSliceable(Iron);
		UMaterialLabFixture::AttachBody(WoodFloat, WoodId);
		UMaterialLabFixture::AttachBody(StoneSink, UMaterialLabFixture::FirstStoneId());

		// Basin water: a real MaterialState Water body (freezable via enthalpy, Isa),
		// catalog transparent MI applied by AttachBody, overlap volume for buoyancy.
		if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Water = World->SpawnActor<AActor>(FVector(0.f, -1500.f, 60.f), FRotator::ZeroRotator, Params);
			if (Water)
			{
				UStaticMeshComponent* WaterMesh = NewObject<UStaticMeshComponent>(Water);
				Water->SetRootComponent(WaterMesh);
				WaterMesh->SetStaticMesh(Cube);
				WaterMesh->SetWorldScale3D(FVector(20.f, 20.f, 0.8f));
				WaterMesh->RegisterComponent();
				Water->SetActorLocation(FVector(0.f, -1500.f, 60.f));
				UMaterialLabFixture::AttachBody(Water, FName(TEXT("Water")), true);
				// LAB-VISIBLE: basin-scale mass (~400 t) makes one Isa cast (5e5 J)
				// a no-op; 1 kg lets a single cast freeze the whole surface. The
				// ice visual covers the full basin mesh via Presentation SetFrozen.
				if (UMaterialStateComponent* WaterState = Water->FindComponentByClass<UMaterialStateComponent>())
				{
					WaterState->MassKg = 1.f;
				}
				// Volume, not a dynamic body: no sim; overlap for buoyancy, but
				// Visibility blocks so rune casts can target the water surface.
				if (UPrimitiveComponent* WaterRoot = Cast<UPrimitiveComponent>(Water->GetRootComponent()))
				{
					WaterRoot->SetSimulatePhysics(false);
					WaterRoot->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
					WaterRoot->SetCollisionResponseToAllChannels(ECR_Overlap);
					WaterRoot->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
				}
				Water->Tags.Add(URuneBuoyancyComponent::WaterVolumeTag);
				Water->Tags.Add(FName(TEXT("BasinWater")));
				// SPH OFF (LAB-STABLE: stability first, shallow-water sim deferred).
				// if (URuneShallowWaterSubsystem* Shallow = World->GetSubsystem<URuneShallowWaterSubsystem>())
				// {
				// 	Shallow->ConfigureGrid(64, 2000.f);
				// 	Shallow->RegisterPhaseSource(WaterState);
				// }
			}
		}
		if (WoodFloat) { URuneBuoyancyComponent::AddToActor(WoodFloat); }
		if (StoneSink) { URuneBuoyancyComponent::AddToActor(StoneSink); }

		// Heat pad sits on the podium; position-gated: only metals on it are heated.
		if (AMaterialLabHeatPad* HeatPad = World->SpawnActor<AMaterialLabHeatPad>())
		{
			HeatPad->SetActorLocation(FVector(0.f, 500.f, 10.f));
			HeatPad->PadTemperatureK = 1600.f;
			if (UStaticMeshComponent* PadVisual = HeatPad->FindComponentByClass<UStaticMeshComponent>())
			{
				PadVisual->SetHiddenInGame(true);
			}
			const auto OnPodium = [](AActor* Body)
			{
				if (!Body)
				{
					return false;
				}
				const FVector L = Body->GetActorLocation();
				return FMath::Abs(L.X) <= 100.f && FMath::Abs(L.Y - 500.f) <= 100.f
					&& L.Z >= 20.f && L.Z <= 200.f;
			};
			if (OnPodium(Copper)) { HeatPad->AddBody(Copper); }
			if (OnPodium(Iron)) { HeatPad->AddBody(Iron); }
		}
	}
	else
	{
	// SpawnBody attaches its root AFTER SpawnActor, and the engine applies the
	// spawn transform only to a native root (Actor.cpp PostSpawnInitialize), so
	// Desc.Location is lost: every anchor must be set explicitly here.
	TArray<AActor*> Row = UMaterialLabFixture::SpawnWoodRow(
		World, MaterialLab::LiveWoodRowCount, MaterialLab::LiveWoodSpacingCm);
	for (int32 Index = 0; Index < Row.Num(); ++Index)
	{
		if (Row[Index])
		{
			Row[Index]->SetActorLocation(FVector(
				MaterialLab::LiveWoodRowShiftXcm + Index * MaterialLab::LiveWoodSpacingCm,
				0.f, MaterialLab::LiveBodyZcm));
		}
	}

	// LAB-REAL: pad visual is a thin slab (20 cm, top at world Z=20), not the
	// 300 cm block, so the Z=100 metal samples sit ABOVE it and settle onto its
	// top (rest Z~50). HeatPad.cpp untouched: reshaped here from the GameMode.
	// Spawn anchor stays LiveBodyZcm: PhaseTests FindMetalPair matches it exactly.
	constexpr float PadSlabHeightCm = 20.f;

	MaterialLab::FMaterialLabFixtureDesc MetalDesc;
	MetalDesc.SizeCm = 60.f;
	MetalDesc.Location = FVector(-MaterialLab::LiveMetalOffsetXcm,
		MaterialLab::LiveMetalPairYcm, MaterialLab::LiveBodyZcm);
	MetalDesc.MaterialId = FName(TEXT("Copper"));
	MetalDesc.Seed = MaterialLab::LiveCopperSeed;
	AActor* LegacyCopper = UMaterialLabFixture::SpawnBody(World, MetalDesc);
	if (LegacyCopper)
	{
		LegacyCopper->SetActorLocation(MetalDesc.Location);
	}

	MetalDesc.Location = FVector(MaterialLab::LiveMetalOffsetXcm,
		MaterialLab::LiveMetalPairYcm, MaterialLab::LiveBodyZcm);
	MetalDesc.MaterialId = FName(TEXT("Iron"));
	MetalDesc.Seed = MaterialLab::LiveIronSeed;
	AActor* LegacyIron = UMaterialLabFixture::SpawnBody(World, MetalDesc);
	if (LegacyIron)
	{
		LegacyIron->SetActorLocation(MetalDesc.Location);
	}

	if (AMaterialLabHeatPad* HeatPad = World->SpawnActor<AMaterialLabHeatPad>())
	{
		HeatPad->SetActorLocation(FVector(
			MaterialLab::HeatPadCenterXcm,
			MaterialLab::HeatPadCenterYcm,
			MaterialLab::HeatPadCenterZcm));
		if (UStaticMeshComponent* PadVisual = HeatPad->FindComponentByClass<UStaticMeshComponent>())
		{
			PadVisual->SetRelativeScale3D(FVector(
				MaterialLab::HeatPadWidthCm / 100.f,
				MaterialLab::HeatPadDepthCm / 100.f,
				PadSlabHeightCm / 100.f));
			PadVisual->SetRelativeLocation(FVector(0.f, 0.f,
				PadSlabHeightCm * 0.5f - MaterialLab::HeatPadCenterZcm));
			// Static collider so the metal samples rest on the slab, not inside it.
			PadVisual->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		}
		HeatPad->AddBody(LegacyCopper);
		HeatPad->AddBody(LegacyIron);
	}
	}

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 30.f, FColor::White,
			TEXT("Slot 4 + Q = cut | Slot 1 + Q = fire"));
		GEngine->AddOnScreenDebugMessage(-1, 30.f, FColor::White,
			TEXT("Slot 2 + Q = ice | WASD move | Space jump"));
	}
}

void AMaterialLabGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// LAB-LIVE: single activation path, PIE == fixture. The sim-LOD coordinator
	// recomputes tiers by distance and its SetSimLodTier(Near) early-returns on
	// the default-Near tier, so idle bodies and freshly spawned GC shards stay
	// asleep (no burn-out, no live debris) until a cast. Re-wake through the
	// public importance seam; the lab world is small and well under budget.
	UWorld* World = GetWorld();
	URunePhysicsWorldSubsystem* Physics = World ? World->GetSubsystem<URunePhysicsWorldSubsystem>() : nullptr;
	if (!Physics)
	{
		return;
	}
	for (const TWeakObjectPtr<URunePhysicsComponent>& Weak : Physics->GetRegisteredComponents())
	{
		URunePhysicsComponent* Comp = Weak.Get();
		if (Comp && (Comp->IsAsleep() || Comp->GetSimLodTier() != URunePhysicsComponent::ESimLodTier::Near))
		{
			Comp->MarkInteracted();
		}
		// LAB-VISIBLE: fragment/body fixup. Chaos refuses simulate on incompatible
		// collision ("Invalid Simulate Options"): re-enable collision FIRST, then
		// simulate. Hidden owners (retired fracture sources, burned-out debris)
		// are left alone; basin water is a volume, handled below.
		AActor* BodyOwner = Comp ? Comp->GetOwner() : nullptr;
		if (BodyOwner && !BodyOwner->IsHidden() && !BodyOwner->ActorHasTag(FName(TEXT("BasinWater"))))
		{
			if (UGeometryCollectionComponent* Gc = BodyOwner->FindComponentByClass<UGeometryCollectionComponent>())
			{
				if (Gc->GetCollisionEnabled() != ECollisionEnabled::QueryAndPhysics || !Gc->IsSimulatingPhysics())
				{
					Gc->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
					Gc->SetSimulatePhysics(true);
				}
				if (Gc->bHiddenInGame)
				{
					Gc->SetHiddenInGame(false);
				}
			}
			else if (UPrimitiveComponent* BodyRoot = Cast<UPrimitiveComponent>(BodyOwner->GetRootComponent()))
			{
				if (BodyRoot->GetCollisionEnabled() != ECollisionEnabled::QueryAndPhysics || !BodyRoot->IsSimulatingPhysics())
				{
					BodyRoot->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
					BodyRoot->SetSimulatePhysics(true);
				}
			}
		}
		// LAB-UNIFY: frozen basin water is a solid standable block (BlockAll);
		// liquid stays an overlap volume with Visibility block for cast targeting.
		AActor* WaterOwner = Comp ? Comp->GetOwner() : nullptr;
		if (!WaterOwner || !WaterOwner->ActorHasTag(FName(TEXT("BasinWater"))))
		{
			continue;
		}
		UMaterialStateComponent* State = WaterOwner->FindComponentByClass<UMaterialStateComponent>();
		UPrimitiveComponent* WaterRoot = Cast<UPrimitiveComponent>(WaterOwner->GetRootComponent());
		if (!State || !WaterRoot)
		{
			continue;
		}
		if (State->GetPhase() == EMaterialPhase::Solid)
		{
			if (WaterRoot->GetCollisionProfileName() != FName(TEXT("BlockAll")))
			{
				WaterRoot->SetCollisionProfileName(TEXT("BlockAll"));
			}
		}
		else if (WaterRoot->GetCollisionEnabled() != ECollisionEnabled::QueryOnly)
		{
			WaterRoot->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			WaterRoot->SetCollisionResponseToAllChannels(ECR_Overlap);
			WaterRoot->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		}
	}
}