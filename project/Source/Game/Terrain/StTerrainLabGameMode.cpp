#include "Terrain/StTerrainLabGameMode.h"

#include "WMS/WmsCopperRuntime.h"
#include "Engine/World.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Misc/App.h"
#include "NiagaraSystem.h"
#include "Runes/RuneCasterComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Levels/TestRoomGameMode.h" // ATestRoomPlayerCharacter (production pawn)
#include "Misc/Paths.h"
#include "Playable/PlayableLabDirector.h"
#include "Playable/PlayableLabMapGate.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Terrain/StTerrainWorld.h"

AStTerrainLabGameMode::AStTerrainLabGameMode()
{
	// APlayerCharacter is UCLASS(Abstract); the concrete production pawn used by
	// PlayRoom/Polygon/TestRoom/MaterialLab game modes is ATestRoomPlayerCharacter.
	DefaultPawnClass = ATestRoomPlayerCharacter::StaticClass();
	// GEN-2k: the LOD focus follows the pawn, so the mode needs its tick (the base
	// class ships bCanEverTick=false and is enabled here in the constructor).
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
}

void AStTerrainLabGameMode::StartPlay()
{
	Super::StartPlay();

	UWorld* World = GetWorld();
	if (World == nullptr)
	{
		return;
	}

	if (FApp::CanEverRender() && GetNetMode() != NM_DedicatedServer && !LabVfxWarmup.IsValid())
	{
		TArray<FSoftObjectPath> Effects;
		const auto& Config = GetDefault<URuneCasterComponent>()->RuneCastEffectMap;
		for (ERuneId Id : { ERuneId::Claw, ERuneId::Fehu, ERuneId::Isa })
		{
			if (const auto* Ref = Config.Find(Id); Ref && !Ref->IsNull())
			{
				Effects.AddUnique(Ref->ToSoftObjectPath());
			}
		}
		if (!Effects.IsEmpty())
		{
			LabVfxWarmup = UAssetManager::GetStreamableManager().RequestAsyncLoad(Effects,
				FStreamableDelegate::CreateWeakLambda(this, [this]()
				{
					int32 Loaded = 0, Requested = 0;
					if (LabVfxWarmup.IsValid())
					{
						LabVfxWarmup->GetLoadedCount(Loaded, Requested);
#if WITH_EDITOR
						// Kick deferred Niagara compilation without blocking the first cast.
						TArray<UNiagaraSystem*> Systems;
						LabVfxWarmup->GetLoadedAssets(Systems);
						for (UNiagaraSystem* System : Systems)
						{
							if (System) { System->PollForCompilationComplete(true); }
						}
#endif
					}
					UE_LOG(LogTemp, Display, TEXT("TERRALAB VFX ready %d/%d"), Loaded, Requested);
				}));
		}
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	TerrainWorld = World->SpawnActor<AStTerrainWorld>(
		FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (TerrainWorld == nullptr)
	{
		UE_LOG(LogTemp, Warning, TEXT("AStTerrainLabGameMode: terrain world spawn failed."));
		return;
	}
	// The actor's BeginPlay already built the world when it was spawned into a
	// running world; an explicit first build covers worlds that are not begun.
	if (TerrainWorld->NumChunks() == 0)
	{
		TerrainWorld->BuildWorld();
	}

	// GEN-2m: the one physically reachable lake (S24 contract: one LakeVolume,
	// river/stream stay descriptors). A missing water.csv is a Warning, never a
	// silent skip.
	StTerrain::FLakeDef Lake;
	FString LakeError;
	const FString WaterCsv = FPaths::ProjectDir() / TEXT("docs/data/world/water.csv");
	if (StTerrain::LoadLakeFromWaterCsv(WaterCsv, Lake, LakeError))
	{
		LakeVolume = StTerrain::SpawnLakeVolume(*World, Lake);
		if (LakeVolume == nullptr)
		{
			UE_LOG(LogTemp, Warning, TEXT("AStTerrainLabGameMode: lake volume spawn failed."));
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("AStTerrainLabGameMode: no lake volume (%s)."), *LakeError);
	}

	// GEN-2m: ground height for the void insurance comes from the same zone CSVs
	// the world uses. Failure only disables the rescue (Warning).
	FString RescueError;
	bRescueHeightLoaded = StTerrain::LoadZoneHeightCtx(
		FPaths::ProjectDir() / TEXT("docs/data/world"),
		RescueZoneStorage, RescueHeightCtx, RescueError);
	if (!bRescueHeightLoaded)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("AStTerrainLabGameMode: rescue ground height unavailable (%s)."), *RescueError);
	}

	const FVector SpawnLocationCm = TerrainWorld->GetSpawnLocationCm();

	APlayerController* Controller = World->GetFirstPlayerController();
	if (Controller == nullptr)
	{
		Controller = World->SpawnActor<APlayerController>(
			FVector::ZeroVector, FRotator::ZeroRotator, Params);
	}

	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (Pawn == nullptr && Controller != nullptr)
	{
		UClass* PawnClass = DefaultPawnClass ? DefaultPawnClass.Get() : ATestRoomPlayerCharacter::StaticClass();
		Pawn = World->SpawnActor<APawn>(PawnClass, SpawnLocationCm, FRotator::ZeroRotator, Params);
		if (Pawn != nullptr)
		{
			Controller->Possess(Pawn);
		}
	}
	if (Pawn != nullptr)
	{
		// Engine applies the spawn transform only to a native root.
		Pawn->SetActorLocation(SpawnLocationCm, false, nullptr, ETeleportType::TeleportPhysics);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("AStTerrainLabGameMode: no pawn to place on the spawn platform."));
	}

	// TERRALAB-PLAYABLE-EXPERIENCE-1: only the authored L_TerraLab map gets the
	// playable guide/stations layer. Automation test worlds keep the exact
	// world+pawn actor set asserted by LabNoStrayActors.
	const FString MapName = World->GetMapName();
	if (Pawn != nullptr && PlayableLabMapGate::IsTerraLabMap(MapName))
	{
		APlayableLabDirector* Director = World->SpawnActor<APlayableLabDirector>(
			FVector::ZeroVector, FRotator::ZeroRotator, Params);
		if (Director != nullptr)
		{
			Director->SetupPlayableSlice(SpawnLocationCm, Pawn, this);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("AStTerrainLabGameMode: playable director spawn failed."));
		}
	}
}

void AStTerrainLabGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (UWorld* WmsWorld = GetWorld())
	{
		if (UWmsCopperRuntimeSubsystem* Wms = UWmsCopperRuntimeSubsystem::Get(WmsWorld)) Wms->Poll(WmsWorld);
	}

	FocusAccumulatorSeconds += DeltaSeconds;
	if (FocusAccumulatorSeconds < 0.25f)
	{
		return;
	}
	FocusAccumulatorSeconds = 0.0f;

	if (TerrainWorld == nullptr)
	{
		return;
	}
	UWorld* World = GetWorld();
	APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (Pawn != nullptr)
	{
		TerrainWorld->UpdateFocus(Pawn->GetActorLocation());
		ActivateSpawnGrove(Pawn->GetActorLocation());
		StTerrainLabCheckRescue(*Pawn);
	}
}

void AStTerrainLabGameMode::StTerrainLabCheckRescue(APawn& Pawn)
{
	// Not physics water and no CCD: a frame hitch (>= 125 ms) lets the pawn
	// tunnel through the Near collision, so the insurance is a pure position
	// check against the zone height under the pawn.
	if (!bRescueHeightLoaded || TerrainWorld == nullptr)
	{
		return;
	}
	const FVector Location = Pawn.GetActorLocation();
	const double GroundCm = StTerrain::ZoneHeightM(RescueHeightCtx,
		Location.X / 100.0, Location.Y / 100.0) * 100.0;
	if (Location.Z >= GroundCm - 2000.0)
	{
		return;
	}
	const FVector SpawnLocationCm = TerrainWorld->GetSpawnLocationCm();
	Pawn.SetActorLocation(SpawnLocationCm, false, nullptr, ETeleportType::TeleportPhysics);
	++RescueCount;
	UE_LOG(LogTemp, Warning,
		TEXT("AStTerrainLabGameMode: pawn %.0f cm below the terrain (Z %.1f, ground %.1f); teleported to spawn, RescueCount=%d."),
		GroundCm - Location.Z, Location.Z, GroundCm, RescueCount);
}
