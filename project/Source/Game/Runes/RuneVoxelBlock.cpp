// P5b — minimal voxel prototype implementation. See RuneVoxelBlock.h for the
// design rationale. Only engine content is loaded (read-only); nothing is
// written to disk; no existing project file is modified.

#include "RuneVoxelBlock.h"

#include "RunePhysicsComponent.h"
#include "../Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Physics/EMNetworkSubsystem.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace
{
	/** Engine-only cube mesh, loaded read-only (no project asset involved).
	 * LoadObject is safe both during CDO construction and at runtime; the
	 * static cache means every later block reuses one mesh instance. */
	UStaticMesh* LoadEngineCube()
	{
		static UStaticMesh* Cube = LoadObject<UStaticMesh>(
			nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		return Cube;
	}

	/** Scatter tuning: launch velocity per voxel cell, cm/s. */
	constexpr float ScatterSpeedMinCmS = 300.0f;
	constexpr float ScatterSpeedMaxCmS = 600.0f;
	/** Upward bias added to the radial direction so debris visibly bursts. */
	constexpr float ScatterUpBias = 0.35f;
}

ARuneVoxelBlock::ARuneVoxelBlock()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	BuildSolidMesh();
	BuildVoxelCells();
}

void ARuneVoxelBlock::BuildSolidMesh()
{
	SolidMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SolidMesh"));
	SetRootComponent(SolidMesh);
	if (UStaticMesh* Cube = LoadEngineCube())
	{
		SolidMesh->SetStaticMesh(Cube);
	}
	// Intact block: blocks traces (rune casts) and physics, but never simulates.
	SolidMesh->SetCollisionProfileName(TEXT("BlockAll"));
	SolidMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	SolidMesh->SetSimulatePhysics(false);
	// 1.0 scale on the 100 cm engine cube = SolidSizeCm.
	SolidMesh->SetRelativeScale3D(FVector(SolidSizeCm / 100.0f));
}

void ARuneVoxelBlock::BuildVoxelCells()
{
	const float CellScale = CellSizeCm / 100.0f;
	Cells.SetNum(CellCount);
	int32 Index = 0;
	for (int32 X = 0; X < GridEdge; ++X)
	{
		for (int32 Y = 0; Y < GridEdge; ++Y)
		{
			for (int32 Z = 0; Z < GridEdge; ++Z)
			{
				const FName CellName(*FString::Printf(TEXT("Cell_%d"), Index));
				UStaticMeshComponent* Cell = CreateDefaultSubobject<UStaticMeshComponent>(CellName);
				Cell->SetupAttachment(GetRootComponent());
				if (UStaticMesh* Cube = LoadEngineCube())
				{
					Cell->SetStaticMesh(Cube);
				}
				// Grid offsets -1/0/+1 around the block center.
				Cell->SetRelativeLocation(FVector(
					(X - 1) * CellPitchCm, (Y - 1) * CellPitchCm, (Z - 1) * CellPitchCm));
				Cell->SetRelativeScale3D(FVector(CellScale));
				// Debris cells are dormant until the block fractures.
				Cell->SetVisibility(false);
				Cell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Cell->SetSimulatePhysics(false);
				Cells[Index++] = Cell;
			}
		}
	}
}

void ARuneVoxelBlock::BeginPlay()
{
	Super::BeginPlay();

	// Opt-in Step 3B physics: the documented public runtime factory. Exactly
	// one component is created here, in BeginPlay, so repeated spawns can
	// never stack duplicates. Stone is the default destructible profile
	// (brittleness 0.8, fracture threshold 50); SpawnVoxelBlock may override
	// BlockMaterial before FinishSpawning for other profiles.
	PhysicsComp = URunePhysicsComponent::AddToActor(this, BlockMaterial, 0.0f);
	if (!PhysicsComp)
	{
		UE_LOG(LogTemp, Warning, TEXT("[P5b] %s: AddToActor failed"), *GetName());
	}
}

void ARuneVoxelBlock::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateVoxelReaction();
}

void ARuneVoxelBlock::UpdateVoxelReaction()
{
	if (bScattered)
	{
		return;
	}

	// Fracture signal: the production ApplyThermalShock path (no Health on a
	// destructible prop) hides the actor synchronously when the attenuated
	// thermal shock exceeds the profile's fracture threshold. That hide is the
	// documented destructible-prop branch, so it doubles as the voxel trigger.
	if (!IsHidden())
	{
		return;
	}

	bFractured = true;
	ScatterVoxels();
	bScattered = true;
}

void ARuneVoxelBlock::ScatterVoxels()
{
	// Un-hide the actor itself: the hidden flag belonged to the intact block;
	// the debris cells are individually visible now.
	SetActorHiddenInGame(false);

	// Retire the intact solid: invisible and non-colliding.
	if (SolidMesh)
	{
		SolidMesh->SetVisibility(false);
		SolidMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	const FVector Center = GetActorLocation();
	if (PhysicsComp)
	{
		FractureSnapshot = FRuneFractureSnapshot::Build(
			PhysicsComp->GetProfile(), FVector(SolidSizeCm * 0.5f), CellCount, CellSizeCm);
	}
	int32 EnergizedCells = 0;
	for (UStaticMeshComponent* Cell : Cells)
	{
		if (!Cell)
		{
			continue;
		}

		// Detach before changing visibility: the intact root is hidden below,
		// and visibility changes on an attached scene component may be inherited
		// from that root during the same frame's render-state update.
		Cell->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		// SetActorHiddenInGame(true) is the production fracture signal.  It can
		// leave a primitive's inherited hidden bit and render state stale for the
		// current frame even after the actor is unhidden, so clear both states on
		// every detached cell and force a fresh render-state update before physics.
		Cell->SetHiddenInGame(false);
		Cell->SetVisibility(true, /*bPropagateToChildren*/ false);
		Cell->MarkRenderStateDirty();
		// Debris must be free bodies; simulation on an attached component is
		// unsupported and can leave the cells visually stuck at the root.
		Cell->SetCollisionProfileName(TEXT("PhysicsActor"));
		Cell->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Cell->SetSimulatePhysics(true);

		// Radial burst from the block center with a fixed upward component.
		// SetPhysicsLinearVelocity (not AddImpulse): the engine evidence chain
		// is UPrimitiveComponent::SetPhysicsLinearVelocity ->
		// FBodyInstance::SetLinearVelocity -> FPhysicsCommand::ExecuteWrite ->
		// FChaosEngineInterface::SetLinearVelocity_AssumesLocked ->
		// GameThreadAPI().SetV(), a direct game-thread state write that a same
		// frame GetPhysicsLinearVelocity (GameThreadAPI().V()) reads back
		// synchronously. AddImpulse(bVelChange) instead accumulates a
		// SetLinearImpulse on the body handle that the solver only folds into
		// velocity on its next tick — invisible to a same-frame verification.
		FVector Direction = Cell->GetComponentLocation() - Center;
		Direction.Z += ScatterUpBias * SolidSizeCm;
		if (!Direction.Normalize())
		{
			Direction = FVector::UpVector; // center cell: straight up
		}
		const float Strength = FMath::FRandRange(ScatterSpeedMinCmS, ScatterSpeedMaxCmS);
		Cell->SetPhysicsLinearVelocity(Direction * Strength, /*bAddToCurrent*/ false);
		++EnergizedCells;
	}

	UE_LOG(LogTemp, Warning,
		TEXT("[P5b] SCATTER: %s fractured into %d voxel cells (simulating, %d..%d cm/s launch velocities)"),
		*GetName(), EnergizedCells,
		static_cast<int32>(ScatterSpeedMinCmS), static_cast<int32>(ScatterSpeedMaxCmS));
}

FVector ARuneVoxelBlock::GetCellVelocity(int32 CellIndex) const
{
	if (!Cells.IsValidIndex(CellIndex) || !Cells[CellIndex])
	{
		return FVector::ZeroVector;
	}
	return Cells[CellIndex]->GetPhysicsLinearVelocity();
}

bool ARuneVoxelBlock::IsSolidHidden() const
{
	return SolidMesh && !SolidMesh->IsVisible();
}

ARuneVoxelBlock* ARuneVoxelBlock::SpawnVoxelBlock(UWorld* World, const FVector& Location,
	EMaterialType Material)
{
	if (!World)
	{
		return nullptr;
	}

	// Deferred spawn so BeginPlay (which creates the physics component) sees
	// the final material choice.
	ARuneVoxelBlock* Block = World->SpawnActorDeferred<ARuneVoxelBlock>(
		ARuneVoxelBlock::StaticClass(), FTransform(FRotator::ZeroRotator, Location), nullptr,
		nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Block)
	{
		return nullptr;
	}
	Block->BlockMaterial = Material;
	Block->FinishSpawning(FTransform(FRotator::ZeroRotator, Location));
	UE_LOG(LogTemp, Warning, TEXT("[P5b] SPAWN: %s (material %d) at %s"),
		*Block->GetName(), static_cast<int32>(Material), *Location.ToCompactString());
	return Block;
}

ARuneVoxelBlock* ARuneVoxelBlock::SpawnFractureDebris(AActor* Target, UWorld* World)
{
	if (!Target || !World)
	{
		return nullptr;
	}

	// Retire the fractured corpse: the production path has already hidden the
	// actor (SetActorHiddenInGame(true) is the documented fracture signal), so
	// only the collision remains. Without this the debris cells would collide
	// with the invisible corpse sitting at the same location.
	if (UPrimitiveComponent* RootPrim = Cast<UPrimitiveComponent>(Target->GetRootComponent()))
	{
		RootPrim->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	// Debris carrier at the target's location. FIX-C: inherit the SOURCE material
	// class (Wood splinters must burn), not a blanket Stone. ScatterVoxels'
	// FractureSnapshot::Build reads GetProfile(), so the cells keep the source
	// material/flammability; Stone heated Wood debris below ignition (450K).
	const URunePhysicsComponent* SourcePhys = Target->FindComponentByClass<URunePhysicsComponent>();
	const EMaterialType DebrisMaterial = SourcePhys ? SourcePhys->GetProfile().Material : EMaterialType::Stone;
	ARuneVoxelBlock* Debris = SpawnVoxelBlock(World, Target->GetActorLocation(), DebrisMaterial);
	if (!Debris)
	{
		UE_LOG(LogTemp, Warning, TEXT("[P5b] DEBRIS: spawn failed at %s"),
			*Target->GetName());
		return nullptr;
	}

	// LOG-44 polygon: debris takes the target's own mesh + material so fragments
	// resemble the object (stone chunks / wood splinters), not generic cubes.
	UStaticMesh* SourceMesh = nullptr;
	UMaterialInterface* SourceMaterial = nullptr;
	if (const UStaticMeshComponent* TargetMesh = Target->FindComponentByClass<UStaticMeshComponent>())
	{
		SourceMesh = TargetMesh->GetStaticMesh();
		SourceMaterial = TargetMesh->GetMaterial(0);
	}
	Debris->SetActorLocation(Target->GetActorLocation());
		Debris->SetDebrisAppearance(SourceMesh, SourceMaterial);
	UE_LOG(LogTemp, Warning, TEXT("[DEBRIS-DIAG] target=%s sourceMesh=%s sourceMat=%s"),
		*Target->GetName(),
		SourceMesh ? *SourceMesh->GetName() : TEXT("NULL"),
		SourceMaterial ? *SourceMaterial->GetName() : TEXT("NULL"));

	// LOG-44 debris inheritance (owner playtest): the carrier spawned with the
	// nominal Stone profile; copy the target's LIVE thermal/charge/material state
	// before the scatter so debris keeps the target's properties. PhysicsComp
	// exists here: SpawnVoxelBlock's FinishSpawning ran BeginPlay (AddToActor).
	// ScatterVoxels' FractureSnapshot::Build reads GetProfile(), so the snapshot
	// inherits the target profile automatically — no scatter logic change.
	if (const URunePhysicsComponent* TargetPhys = Target->FindComponentByClass<URunePhysicsComponent>())
	{
		if (Debris->PhysicsComp)
		{
			Debris->PhysicsComp->InheritThermalState(TargetPhys);
		}
	}
	// Phase/enthalpy live on UMaterialStateComponent; give the debris a copy of
	// the target's material profile so Phase/T persist on the fragments too.
	if (UMaterialStateComponent* TargetMat = Target->FindComponentByClass<UMaterialStateComponent>())
	{
		UMaterialStateComponent* DebrisMat = NewObject<UMaterialStateComponent>(Debris);
		DebrisMat->Profile = TargetMat->Profile;
		Debris->AddInstanceComponent(DebrisMat);
		DebrisMat->RegisterComponent();
        if(auto* Grid=World->GetSubsystem<UEMNetworkSubsystem>())
            Grid->RetireFracturedNode(Target,Debris);
	}

	UMaterialStatePresentationComponent* DebrisPresentation = NewObject<UMaterialStatePresentationComponent>(Debris);
	Debris->AddInstanceComponent(DebrisPresentation);
	DebrisPresentation->RegisterComponent();

	// Immediate scatter: the freshly spawned block is intact (never cast at),
	// so call the production scatter directly instead of waiting for a tick.
	Debris->bFractured = true;
	Debris->ScatterVoxels();
	Debris->bScattered = true;

	UE_LOG(LogTemp, Warning, TEXT("[P5b] DEBRIS: %s fractured into voxel debris at %s"),
		*Target->GetName(), *Target->GetActorLocation().ToCompactString());
	return Debris;
}

void ARuneVoxelBlock::SetDebrisAppearance(UStaticMesh* SourceMesh, UMaterialInterface* SourceMaterial)
{
	// Normalize the cell scale to the source mesh bounds so fragments stay near
	// CellSizeCm regardless of the original object's size (cube fallback keeps
	// the 100 cm engine-cube convention).
	float Scale = CellSizeCm / 100.0f;
	if (SourceMesh)
	{
		const FVector Extent = SourceMesh->GetBounds().BoxExtent;
		const float MaxExtent = FMath::Max3(Extent.X, Extent.Y, Extent.Z);
		if (MaxExtent > KINDA_SMALL_NUMBER)
		{
			Scale = CellSizeCm / (2.0f * MaxExtent);
		}
	}
	for (UStaticMeshComponent* Cell : Cells)
	{
		if (!Cell)
		{
			continue;
		}
		if (SourceMesh)
		{
			Cell->SetStaticMesh(SourceMesh);
			Cell->SetRelativeScale3D(FVector(Scale));
		}
		if (SourceMaterial)
		{
			Cell->SetMaterial(0, SourceMaterial);
		}
	}
}

UStaticMesh* ARuneVoxelBlock::GetDebrisCellMesh(int32 CellIndex) const
{
	if (!Cells.IsValidIndex(CellIndex) || !Cells[CellIndex])
	{
		return nullptr;
	}
	return Cells[CellIndex]->GetStaticMesh();
}

int32 ARuneVoxelBlock::SpawnDemoBlocks(UWorld* World, int32 Count)
{
	if (!World || Count <= 0)
	{
		return 0;
	}

	APlayerController* PC = World->GetFirstPlayerController();
	if (!PC || !PC->GetPawn())
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[P5b] Rune.VoxelDemo.Spawn: no player pawn in world %s"), *GetNameSafe(World));
		return 0;
	}

	const APawn* Pawn = PC->GetPawn();
	const FVector Forward = Pawn->GetActorForwardVector().GetSafeNormal();
	const FVector Right = Pawn->GetActorRightVector().GetSafeNormal();
	const FVector Base = Pawn->GetActorLocation() + Forward * 400.0f + FVector(0, 0, 50.0f);

	int32 Spawned = 0;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		// Row of blocks in front of the player, spaced sideways. Materials
		// vary so the demo shows profile-dependent fracture thresholds.
		const EMaterialType Material = (Index % 3 == 0)
			? EMaterialType::Stone
			: ((Index % 3 == 1) ? EMaterialType::Wood : EMaterialType::Metal);
		const FVector Location = Base + Right * (Index - (Count - 1) * 0.5f) * 250.0f;
		if (SpawnVoxelBlock(World, Location, Material))
		{
			++Spawned;
		}
	}
	UE_LOG(LogTemp, Warning, TEXT("[P5b] Rune.VoxelDemo.Spawn: %d/%d blocks in front of %s"),
		Spawned, Count, *Pawn->GetName());
	return Spawned;
}

// Console command: rune-voxel demo spawn for the PIE/user test.
//   Rune.VoxelDemo.Spawn [Count]     (default 3)
// (UE 5.8: the with-args autocommand is an FAutoConsoleCommand constructor
// taking FConsoleCommandWithArgsDelegate — FAutoConsoleCommandWithArgs as a
// class does not exist there.)
static FAutoConsoleCommand GRuneVoxelDemoSpawnCmd(
	TEXT("Rune.VoxelDemo.Spawn"),
	TEXT("Spawns rune voxel demo blocks (default 3) in front of the first player pawn."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		int32 Count = 3;
		if (Args.Num() > 0)
		{
			Count = FMath::Clamp(FCString::Atoi(*Args[0]), 1, 12);
		}

		UWorld* GameWorld = nullptr;
		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (World && World->IsGameWorld() && World->GetFirstPlayerController())
				{
					GameWorld = World;
					break;
				}
			}
		}
		if (!GameWorld)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[P5b] Rune.VoxelDemo.Spawn: no game world with a player"));
			return;
		}
		ARuneVoxelBlock::SpawnDemoBlocks(GameWorld, Count);
	}));
