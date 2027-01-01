#include "Terrain/StTerrainWorld.h"
#include "World/TerraWorldFrame.h"
#include "WorldSimNative/WorldSimNativeWorldgen.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Terrain/StTerrainLakePatch.h"
#include "Terrain/StTerrainMaterial.h"
#include "Terrain/TerraVisualContract.h"
#include "Terrain/StTerrainInstances.h"
#include "Terrain/StTerrainTreeAim.h"
#include "Terrain/TerraFirebreak.h"
#include "Terrain/StTerrainForestSave.h"

// Unity discipline: file-prefixed helpers, no file-scope using namespace.
namespace
{
	constexpr float StTerrainWorldChunkSizeM = 32.0f;
	// ClassifyChunk already treats chunks up to 528 m as in-disc (16 m slack);
	// the candidate grid must reach that far so the border ring is not clipped.
	constexpr float StTerrainWorldBorderSlackM = 16.0f;
	constexpr int32 StTerrainWorldMaxCollisionChunks = 40;
	constexpr int32 StTerrainWorldMaxFocusVerts = 45000;
	// Physical support residency derives collision from the real heightfield.
	// Swept support covers velocity for this lookahead plus a boundary margin so
	// an active body crossing a chunk seam has support ready before it arrives.
	constexpr double StTerrainWorldSupportLookaheadSeconds = 1.0;
	constexpr double StTerrainWorldSupportBoundaryMarginCm = 100.0;
}

AStTerrainWorld::AStTerrainWorld()
{
	// TERRAIN-SUPPORT-1: physical support residency follows active/dormant
	// simulated bodies independently of the visual focus cadence.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("StTerrainWorldRoot"));
}

void AStTerrainWorld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
    if(Firebreak) Firebreak->Tick(DeltaSeconds);
	UpdatePhysicalSupport();
}

void AStTerrainWorld::BeginPlay()
{
	Super::BeginPlay();
	if ((FTerraWorldFrame::Get(GetWorld()) || FParse::Param(FCommandLine::Get(), TEXT("TerraForestRestore"))) && !LoadForest())
	{
		bForestLoadFailed = true;
		UE_LOG(LogTemp, Warning, TEXT("FOREST_RESTORE failed, preserving slot"));
	}
	BuildWorld();
    if(!bForestLoadFailed && FTerraFirebreak::Enabled() && HasAuthority())
    {
        if(auto* Frame=FTerraWorldFrame::Get(GetWorld()))
        {
            const auto* From=Cast<UStTerrainForestSave>(Frame->Read(FTerraWorldFrame::Forest));
            const TArray<uint8> Empty;
            auto Plot=MakeShared<FTerraFirebreak>();
            if((Frame->Revision() && !From) || !Plot->Setup(*this,From?From->FirebreakV1:Empty))
            {
                bForestLoadFailed=true;
                UE_LOG(LogTemp,Error,TEXT("FIREBREAK restore failed, preserving world"));
            }
            else Firebreak=MoveTemp(Plot);
        }
    }
}

void AStTerrainWorld::BuildWorld()
{
	ClearWorld();
	LoadZoneData();
	const StTerrain::FZoneHeightCtx* HeightPtr = bZoneDataLoaded ? &HeightCtx : nullptr;

	// Same candidate span as CountChunksByRing: the classifier decides membership.
	const int32 Range = FMath::CeilToInt((RadiusM + StTerrainWorldBorderSlackM) / StTerrainWorldChunkSizeM);

	int32 RingCounts[3] = {0, 0, 0};
	for (int32 X = -Range; X <= Range; ++X)
	{
		for (int32 Y = -Range; Y <= Range; ++Y)
		{
			const FIntPoint Coord(X, Y);
			const StTerrain::ELodRing Ring = StTerrain::ClassifyChunk(Coord);
			if (Ring == StTerrain::ELodRing::Outside)
			{
				continue;
			}

			const StTerrain::FChunkMesh Mesh = StTerrain::BuildLodChunkMesh(Seed, Coord, HeightPtr);
			const StTerrain::FChunkParams Params = StTerrain::MakeLodParams(Seed, Coord, Ring, HeightPtr);
			const float ChunkWidthCm = static_cast<float>(Params.Cells) * Params.CellSizeCm;

			UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(this,
				*FString::Printf(TEXT("StTerrainChunk_%d_%d"), Coord.X, Coord.Y));
			Component->SetMobility(EComponentMobility::Movable);
			Component->SetupAttachment(RootComponent);
			Component->SetRelativeLocation(FVector(
				static_cast<float>(Coord.X - CenterChunk.X) * ChunkWidthCm,
				static_cast<float>(Coord.Y - CenterChunk.Y) * ChunkWidthCm,
				0.0f));

			if (StTerrain::RingHasCollision(Ring))
			{
				ApplyChunkMesh(*Component, Mesh, Coord, /*bCollision*/ true);
				Component->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
				Component->SetCollisionObjectType(ECC_WorldStatic);
				Component->SetCollisionResponseToAllChannels(ECR_Block);
			}
			else
			{
				// Visual-only rings: no body setup, no collision at all.
				ApplyChunkMesh(*Component, Mesh, Coord, /*bCollision*/ false);
				Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Component->SetGenerateOverlapEvents(false);
			}
			Component->RegisterComponent();

			ChunkComponents.Add(Component);
			ChunkByCoord.Add(Coord, Component);
			ChunkRings.Add(Coord, Ring);
			ChunkHashes.Add(Coord, StTerrain::HashChunk(Mesh));
			ChunkVertCounts.Add(Coord, Mesh.Verts.Num());
			TotalVerts += Mesh.Verts.Num();
			++RingCounts[static_cast<int32>(Ring)];

			// GEN-2g scatter: data only in the actor; GEN-2j adds ISM layers on top.
			if (bZoneDataLoaded && ScatterRules.Num() > 0)
			{
				RefreshScatterChunk(Coord, Ring);
			}

			// GEN-1 path keeps water Near-only. With zone heights water lives where
			// zones.csv puts it (the lake and river mouth sit in Mid/Far), so every
			// chunk is scanned and a descriptor survives only when the dominant zone
			// at its centre is Liquid+Water from the data (a data filter, no clamp).
			if (bZoneDataLoaded || Ring == StTerrain::ELodRing::Near)
			{
				const TArray<StTerrain::FWaterVolumeDescriptor> Descs =
					StTerrain::BuildWaterDescriptors(Params, Mesh, SeaLevelCm);
				WaterDescriptorsRaw += Descs.Num();
				TArray<StTerrain::FWaterVolumeDescriptor> Kept;
				if (bZoneDataLoaded)
				{
					Kept.Reserve(Descs.Num());
					for (const StTerrain::FWaterVolumeDescriptor& Desc : Descs)
					{
						const FVector2D CentreCm = Desc.BoundsCm.GetCenter();
						const int32 ZoneIndex = StTerrain::DominantZoneIndex(ZoneStorage,
							CentreCm.X * 0.01, CentreCm.Y * 0.01);
						if (ZoneIndex == INDEX_NONE)
						{
							continue;
						}
						const StTerrain::FZoneDef& Zone = ZoneStorage[ZoneIndex];
						if (Zone.Phase == TEXT("Liquid") && Zone.MaterialName == TEXT("Water"))
						{
							Kept.Add(Desc);
						}
					}
				}
				else
				{
					Kept = Descs;
				}
				WaterDescriptorsFiltered += Kept.Num();
				if (Kept.Num() > 0)
				{
					WaterBodies.Append(StTerrain::BuildWaterBodies(Kept, Mesh, WaterDepthFloorCm));
					++WaterChunks;
				}
			}
		}
	}

	// GEN-2j: ISM layers are built once per full (re)build from the scatter data
	// and the current ring map.
	RebuildIsmLayers();

	if (WaterBodies.Num() == 0)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("AStTerrainWorld: zero FWaterBody after BuildWorld (SeaLevelCm=%.1f is at or below every Near-chunk cell) - explicit zero, not a failure."),
			SeaLevelCm);
	}

	// GEN-2k: the build uses the GEN-2b classification = focus at the origin.
	bHasFocus = true;
	LastFocusM = FVector2D(0.0, 0.0);
	PendingFocusRebuilds.Reset();
	PendingFocusSet.Reset();

	UE_LOG(LogTemp, Log,
		TEXT("AStTerrainWorld: built %d chunks (Near %d, Mid %d, Far %d), %d verts, %d collision, %d water bodies over %d water chunks (seed %d)."),
		ChunkRings.Num(), RingCounts[0], RingCounts[1], RingCounts[2], TotalVerts,
		NumCollisionChunks(), WaterBodies.Num(), WaterChunks, Seed);
	UE_LOG(LogTemp, Log,
		TEXT("AStTerrainWorld: height=%s scatter=%d instances over %d chunks, water descriptors raw=%d filtered=%d (seed %d)."),
		bZoneDataLoaded ? TEXT("zones") : TEXT("noise-fallback"), ScatterTotal,
		ScatterByChunk.Num(), WaterDescriptorsRaw, WaterDescriptorsFiltered, Seed);
	int32 IsmInstances = 0;
	for (const TPair<FString, TObjectPtr<UInstancedStaticMeshComponent>>& Pair : IsmByKey)
	{
		if (IsValid(Pair.Value.Get()))
		{
			IsmInstances += Pair.Value->GetInstanceCount();
		}
	}
	UE_LOG(LogTemp, Log,
		TEXT("AStTerrainWorld: zone materials=%d, ISM components=%d instances=%d free=%d (seed %d)."),
		ZoneMaterials.Num(), IsmLayerRefs.Num(), IsmInstances, NumIsmFreeComponents(), Seed);

	ApplyLakeIfAvailable();
	UpdatePhysicalSupport();
}

void AStTerrainWorld::ClearWorld()
{
	for (const TObjectPtr<UProceduralMeshComponent>& Component : ChunkComponents)
	{
		if (IsValid(Component.Get()))
		{
			Component->ClearAllMeshSections();
			Component->DestroyComponent();
		}
	}
	SupportByCoord.Reset();
	RequiredSupportChunks.Reset();
	PendingSinceSeconds.Reset();
	SupportSerial = 0;
	VisualSerial = 0;
	TotalSupportCreates = 0;
	TotalSupportReleases = 0;
	SupportBudgetConflicts = 0;
	MaxSupportBuildMs = 0.0;
	MaxSupportUpdateMs = 0.0;
	MaxObservedCollisionChunks = 0;
	MaxPendingAgeSeconds = 0.0;
	ChunkComponents.Reset();
	ChunkByCoord.Reset();
	ChunkRings.Reset();
	ChunkHashes.Reset();
	ChunkVertCounts.Reset();
	PendingFocusRebuilds.Reset();
	PendingFocusSet.Reset();
	bHasFocus = false;
	LastFocusM = FVector2D(0.0, 0.0);
	TotalFocusRebuilds = 0;
	MaxFocusRebuildMs = 0.0;
	WaterBodies.Reset();
	TotalVerts = 0;
	WaterChunks = 0;
	ScatterByChunk.Reset();
	ScatterZMByChunk.Reset();
	ScatterTotal = 0;
	WaterDescriptorsRaw = 0;
	WaterDescriptorsFiltered = 0;

	// GEN-2j / PERF-ISM: zone material cache and every ISM component (active and
	// pooled) are rebuilt from scratch.
	ZoneMaterials.Reset();
	ChunkSectionZones.Reset();
	for (const TPair<FString, TObjectPtr<UInstancedStaticMeshComponent>>& Pair : IsmByKey)
	{
		if (UInstancedStaticMeshComponent* Component = Pair.Value.Get())
		{
			Component->ClearInstances();
			Component->DestroyComponent();
		}
	}
	for (const TObjectPtr<UInstancedStaticMeshComponent>& Pooled : IsmFreePool)
	{
		if (UInstancedStaticMeshComponent* Component = Pooled.Get())
		{
			Component->ClearInstances();
			Component->DestroyComponent();
		}
	}
	IsmByKey.Reset();
	IsmRefByKey.Reset();
	IsmFreePool.Reset();
	IsmKeysByChunk.Reset();
	IsmLayerRefs.Reset();
	bIsmRefsDirty = false;
	PendingIsmChunks.Reset();
	PendingIsmSet.Reset();
	LastIsmRebuiltCoords.Reset();
	LastIsmAddCalls = 0;
	LastIsmAddedInstances = 0;
	IsmStepMs = 0.0;
}

void AStTerrainWorld::LoadZoneData()
{
	bZoneDataLoaded = false;
	ZoneStorage.Reset();
	HeightCtx = StTerrain::FZoneHeightCtx();
	ScatterRules.Reset();
	ZoneMaterials.Reset();

	const FString WorldDir = FPaths::ProjectDir() / TEXT("docs/data/world");
	FString Error;
	if (!StTerrain::LoadZoneHeightCtx(WorldDir, ZoneStorage, HeightCtx, Error))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("AStTerrainWorld: zone height data unavailable (%s) - GEN-1 noise fallback."),
			*Error);
		ZoneStorage.Reset();
		HeightCtx = StTerrain::FZoneHeightCtx();
		return;
	}
	FString ScatterError;
	if (!StTerrain::LoadScatterRulesCsv(FPaths::Combine(WorldDir, TEXT("props.csv")),
		ScatterRules, ScatterError))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("AStTerrainWorld: scatter rules unavailable (%s) - zero instances."),
			*ScatterError);
		ScatterRules.Reset();
	}
	bZoneDataLoaded = true;

	// GEN-2j: one material per zones.csv material_name through the shared resolver
	// (MI_ST_<name> chain); a miss is a Warning and keeps the default grey.
	const TMap<FString, UMaterialInterface*> Resolved = StTerrain::ResolveZoneMaterials(ZoneStorage);
	for (const TPair<FString, UMaterialInterface*>& Pair : Resolved)
	{
		ZoneMaterials.Add(Pair.Key, Pair.Value);
	}
}

int32 AStTerrainWorld::NumChunks() const
{
	return ChunkRings.Num();
}

int32 AStTerrainWorld::NumByRing(StTerrain::ELodRing Ring) const
{
	int32 Count = 0;
	for (const TPair<FIntPoint, StTerrain::ELodRing>& Pair : ChunkRings)
	{
		if (Pair.Value == Ring)
		{
			++Count;
		}
	}
	return Count;
}

int32 AStTerrainWorld::NumCollisionChunks() const
{
	int32 Count = 0;
	for (const TObjectPtr<UProceduralMeshComponent>& Component : ChunkComponents)
	{
		if (IsValid(Component.Get()) &&
			Component->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
		{
			++Count;
		}
	}
	return Count;
}

uint64 AStTerrainWorld::GetChunkHash(FIntPoint Coord) const
{
	return ChunkHashes.FindRef(Coord);
}

int32 AStTerrainWorld::GetTotalVerts() const
{
	return TotalVerts;
}

int32 AStTerrainWorld::NumWaterChunks() const
{
	return WaterChunks;
}

const TArray<StTerrain::FWaterBody>& AStTerrainWorld::GetWaterBodies() const
{
	return WaterBodies;
}

const TMap<FIntPoint, StTerrain::ELodRing>& AStTerrainWorld::GetChunkRings() const
{
	return ChunkRings;
}

UProceduralMeshComponent* AStTerrainWorld::GetChunkComponent(FIntPoint Coord) const
{
	return ChunkByCoord.FindRef(Coord).Get();
}

bool AStTerrainWorld::HasZoneData() const
{
	return bZoneDataLoaded;
}

const TArray<StTerrain::FScatterRule>& AStTerrainWorld::GetScatterRules() const
{
	return ScatterRules;
}

const TMap<FIntPoint, TArray<StTerrain::FScatterInstance>>& AStTerrainWorld::GetScatterByChunk() const
{
	return ScatterByChunk;
}

int32 AStTerrainWorld::NumInstances(const FString& Kind) const
{
	int32 Count = 0;
	for (const TPair<FIntPoint, TArray<StTerrain::FScatterInstance>>& Pair : ScatterByChunk)
	{
		for (const StTerrain::FScatterInstance& Instance : Pair.Value)
		{
			if (ScatterRules.IsValidIndex(Instance.RuleIndex)
				&& ScatterRules[Instance.RuleIndex].Kind == Kind)
			{
				++Count;
			}
		}
	}
	return Count;
}

bool AStTerrainWorld::GetInstanceZM(FIntPoint Coord, int32 Index, double& OutZM) const
{
	const TArray<double>* Zs = ScatterZMByChunk.Find(Coord);
	if (Zs == nullptr || !Zs->IsValidIndex(Index))
	{
		return false;
	}
	OutZM = (*Zs)[Index];
	return true;
}

int32 AStTerrainWorld::NumScatterInstances() const
{
	return ScatterTotal;
}

uint64 AStTerrainWorld::GetInstanceHash() const
{
	TArray<FIntPoint> Coords;
	ScatterByChunk.GetKeys(Coords);
	Coords.Sort([](const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	});

	auto Feed = [](uint64& Hash, const void* Data, int32 NumBytes)
	{
		const uint8* Ptr = static_cast<const uint8*>(Data);
		for (int32 i = 0; i < NumBytes; ++i)
		{
			Hash ^= static_cast<uint64>(Ptr[i]);
			Hash *= 1099511628211ull;
		}
	};

	uint64 Hash = 1469598103934665603ull;
	for (const FIntPoint& Coord : Coords)
	{
		Feed(Hash, &Coord.X, sizeof(int32));
		Feed(Hash, &Coord.Y, sizeof(int32));
		const TArray<StTerrain::FScatterInstance>& Instances = ScatterByChunk.FindChecked(Coord);
		const int32 Count = Instances.Num();
		Feed(Hash, &Count, sizeof(int32));
		const uint64 ScatterHash = StTerrain::HashScatter(Instances);
		Feed(Hash, &ScatterHash, sizeof(uint64));
		const TArray<double>* Zs = ScatterZMByChunk.Find(Coord);
		for (int32 i = 0; i < Count; ++i)
		{
			const int32 Mm = (Zs != nullptr && Zs->IsValidIndex(i))
				? static_cast<int32>(FMath::RoundToDouble((*Zs)[i] * 1000.0))
				: 0;
			Feed(Hash, &Mm, sizeof(int32));
		}
	}
	return Hash;
}

void AStTerrainWorld::GetWaterDescriptorCounts(int32& OutRaw, int32& OutFiltered) const
{
	OutRaw = WaterDescriptorsRaw;
	OutFiltered = WaterDescriptorsFiltered;
}

bool AStTerrainWorld::ApplyLakeIfAvailable()
{
	UWorld* World = GetWorld();
	if (World == nullptr)
	{
		UE_LOG(LogTemp, Warning, TEXT("AStTerrainWorld: lake not applied - no world."));
		return false;
	}

	StTerrain::FLakeDef Lake;
	FString Error;
	const FString WaterCsv = FPaths::ProjectDir() / TEXT("docs/data/world/water.csv");
	if (!StTerrain::LoadLakeFromWaterCsv(WaterCsv, Lake, Error))
	{
		UE_LOG(LogTemp, Warning, TEXT("AStTerrainWorld: lake not applied (%s)."), *Error);
		return false;
	}

	URuneShallowWaterSubsystem* Subsystem = URuneShallowWaterSubsystem::Get(World);
	if (Subsystem == nullptr)
	{
		UE_LOG(LogTemp, Warning, TEXT("AStTerrainWorld: lake not applied - no water subsystem."));
		return false;
	}

	StTerrain::ApplyLakeToSubsystem(*Subsystem, Lake);
	return true;
}

FVector2D AStTerrainWorld::TerrainMeters(const FVector& WorldCm) const
{
    const FVector Local=GetActorTransform().InverseTransformPosition(WorldCm);
    return FVector2D(Local.X*.01+double(CenterChunk.X)*StTerrainWorldChunkSizeM,
        Local.Y*.01+double(CenterChunk.Y)*StTerrainWorldChunkSizeM);
}

FIntPoint AStTerrainWorld::RegionAt(const FVector& WorldCm) const
{
    const auto M=TerrainMeters(WorldCm);
    if(M.ContainsNaN() || FMath::Max(FMath::Abs(M.X),FMath::Abs(M.Y))>1.e10)
        return FIntPoint(MAX_int32,MAX_int32);
    return FIntPoint(FMath::FloorToInt(M.X/StTerrainWorldChunkSizeM),FMath::FloorToInt(M.Y/StTerrainWorldChunkSizeM));
}

bool AStTerrainWorld::LandCenter(FIntPoint Coord,FVector& WorldCm,double& HeightM) const
{
    if(!ChunkRings.Contains(Coord)) return false;
    const double X=(Coord.X+.5)*StTerrainWorldChunkSizeM;
    const double Y=(Coord.Y+.5)*StTerrainWorldChunkSizeM;
    if(!SampleRegionHeightM(X,Y,HeightM)) return false;
    const int32 Index=StTerrain::DominantZoneIndex(ZoneStorage,X,Y);
    if(!ZoneStorage.IsValidIndex(Index) || ZoneStorage[Index].Phase==TEXT("Liquid")) return false;
    WorldCm=GetActorTransform().TransformPosition(FVector(
        (X-double(CenterChunk.X)*StTerrainWorldChunkSizeM)*100.,
        (Y-double(CenterChunk.Y)*StTerrainWorldChunkSizeM)*100.,HeightM*100.));
    return !WorldCm.ContainsNaN() && RegionAt(WorldCm)==Coord;
}

bool AStTerrainWorld::SampleRegionHeightM(double XM,double YM,double& OutM) const
{
    if(!bZoneDataLoaded || !FMath::IsFinite(XM) || !FMath::IsFinite(YM)) return false;
    OutM=StTerrain::ZoneHeightM(HeightCtx,XM,YM);
    return FMath::IsFinite(OutM);
}

FVector AStTerrainWorld::GetSpawnLocationCm() const
{
	const double HeightM = bZoneDataLoaded
		? StTerrain::ZoneHeightM(HeightCtx, 0.0, 0.0)
		: 0.0;
	return FVector(0.0, 0.0, HeightM * 100.0 + 200.0);
}

int32 AStTerrainWorld::UpdateFocus(FVector LocationCm)
{
	// PERF-ISM: the step counters cover the whole call (chunk rebuilds and the
	// deferred ISM queue), so a test can price one focus move.
	LastIsmRebuiltCoords.Reset();
	LastIsmAddCalls = 0;
	LastIsmAddedInstances = 0;
	IsmStepMs = 0.0;

	MaxPendingAgeSeconds = FMath::Max(MaxPendingAgeSeconds, GetOldestPendingAgeSeconds());
	// Support residency must be known before a ring change can queue support
	// release/replacement; active bodies also request swept support every scan.
	UpdatePhysicalSupport();

	const FVector2D NewFocusM=TerrainMeters(LocationCm);
	const double HysteresisSq = static_cast<double>(FocusHysteresisM) * static_cast<double>(FocusHysteresisM);
	if (!bHasFocus || FVector2D::DistSquared(NewFocusM, LastFocusM) >= HysteresisSq)
	{
		bHasFocus = true;
		LastFocusM = NewFocusM;
		EnqueueFocusRebuilds();
	}
	const int32 Rebuilt = DrainFocusQueue();
	MaxPendingAgeSeconds = FMath::Max(MaxPendingAgeSeconds, GetOldestPendingAgeSeconds());
	DrainPendingIsm();
	if (bIsmRefsDirty)
	{
		RefreshIsmRefs();
	}
	return Rebuilt;
}

void AStTerrainWorld::EnqueueFocusRebuilds()
{
	const double NowSeconds = FPlatformTime::Seconds();
	auto QueueCoord = [this, NowSeconds](const FIntPoint& Coord)
	{
		if (!ChunkRings.Contains(Coord) || PendingFocusSet.Contains(Coord))
		{
			return;
		}
		PendingFocusSet.Add(Coord);
		PendingFocusRebuilds.Add(Coord);
		PendingSinceSeconds.Add(Coord, NowSeconds);
	};

	// Re-ring every in-disc chunk for the new focus. Disc membership is anchored at
	// the origin and never changes here, so a chunk cannot leave the registry.
	TArray<FIntPoint> Changed;
	for (TPair<FIntPoint, StTerrain::ELodRing>& Pair : ChunkRings)
	{
		const StTerrain::ELodRing NewRing = StTerrain::ClassifyChunk(Pair.Key, LastFocusM);
		if (NewRing == StTerrain::ELodRing::Outside || NewRing == Pair.Value)
		{
			continue;
		}
		Pair.Value = NewRing;
		Changed.Add(Pair.Key);
	}

	// A ring change also re-stitches the shared borders, so the four neighbours of
	// every changed chunk are rebuilt too (welded seams).
	for (const FIntPoint& Coord : Changed)
	{
		QueueCoord(Coord);
		QueueCoord(FIntPoint(Coord.X - 1, Coord.Y));
		QueueCoord(FIntPoint(Coord.X + 1, Coord.Y));
		QueueCoord(FIntPoint(Coord.X, Coord.Y - 1));
		QueueCoord(FIntPoint(Coord.X, Coord.Y + 1));
	}

	// LAKE-CONTACT-1A: collision flags follow the rebuilt mesh, not the target
	// ring. A chunk leaving Near keeps its existing cooked collision until its
	// Mid/Far rebuild replaces it; a chunk entering Near gets collision only
	// after the queued Near mesh is applied in RebuildChunkAt. Switching flags
	// here exposed collisionless chunks as colliding and stripped support early.

	if (Changed.Num() > 0)
	{
		UE_LOG(LogTemp, Log,
			TEXT("AStTerrainWorld: focus (%.1f, %.1f) m re-ringed %d chunks, %d queued (seams included)."),
			LastFocusM.X, LastFocusM.Y, Changed.Num(), PendingFocusRebuilds.Num());
	}
}

int32 AStTerrainWorld::DrainFocusQueue()
{
	// Vertex delta of a queued chunk against its target ring.
	auto DeltaVertsFor = [this](const FIntPoint& Coord) -> int32
	{
		const StTerrain::FChunkParams Params = StTerrain::MakeLodParams(Seed, Coord,
			ChunkRings.FindRef(Coord));
		const int32 TargetVerts = (Params.Cells + 1) * (Params.Cells + 1);
		return TargetVerts - ChunkVertCounts.FindRef(Coord);
	};
	// LAKE-CONTACT-1A: support-first selection inside both hard budgets.
	// A chunk entering Near gains collision only after its rebuild, so Near targets
	// must not starve behind the seam backlog; a chunk leaving Near keeps its old
	// collision until its rebuild replaces it, so collision count cannot exceed 40.
	// Near targets are picked near-focus first; when collision headroom is gone, a
	// leaving-Near rebuild releases a slot first. Visual-only targets keep the
	// most-negative-delta order. Vertex total never exceeds 45000.
	constexpr int32 MaxFocusVerts = StTerrainWorldMaxFocusVerts;
	constexpr int32 MaxCollisionChunks = StTerrainWorldMaxCollisionChunks;
	auto DistSqToFocus = [this](const FIntPoint& Coord) -> double
	{
		const double Dx = static_cast<double>(Coord.X) * 32.0 - LastFocusM.X;
		const double Dy = static_cast<double>(Coord.Y) * 32.0 - LastFocusM.Y;
		return Dx * Dx + Dy * Dy;
	};
	auto IsCollidingNow = [this](const FIntPoint& Coord) -> bool
	{
		const TObjectPtr<UProceduralMeshComponent> Component = ChunkByCoord.FindRef(Coord);
		return IsValid(Component.Get())
			&& Component->GetCollisionEnabled() != ECollisionEnabled::NoCollision;
	};

	int32 Rebuilt = 0;
	const int32 Budget = FMath::Max(MaxChunkRebuildsPerCall, 1);
	int32 CollisionCount = NumTotalCollisionChunks();
	while (Rebuilt < Budget && PendingFocusRebuilds.Num() > 0)
	{
		int32 BestNearIndex = -1;
		double BestNearDistSq = 0.0;
		int32 BestReleaseIndex = -1;
		int32 BestOtherIndex = -1;
		int32 BestOtherDelta = 0;
		for (int32 Index = 0; Index < PendingFocusRebuilds.Num(); ++Index)
		{
			const FIntPoint& Candidate = PendingFocusRebuilds[Index];
			const StTerrain::ELodRing TargetRing = ChunkRings.FindRef(Candidate);
			const bool bTargetNear = StTerrain::RingHasCollision(TargetRing);
			const bool bCollidingNow = IsCollidingNow(Candidate);
			const int32 DeltaCollision = (bTargetNear ? 1 : 0) - (bCollidingNow ? 1 : 0);
			if (CollisionCount + DeltaCollision > MaxCollisionChunks)
			{
				continue;
			}
			if (TotalVerts + DeltaVertsFor(Candidate) > MaxFocusVerts)
			{
				continue;
			}
			if (bTargetNear)
			{
				const double DistSq = DistSqToFocus(Candidate);
				const bool bBetter = BestNearIndex < 0
					|| DistSq < BestNearDistSq
					|| (DistSq == BestNearDistSq
						&& (Candidate.X < PendingFocusRebuilds[BestNearIndex].X
							|| (Candidate.X == PendingFocusRebuilds[BestNearIndex].X
								&& Candidate.Y < PendingFocusRebuilds[BestNearIndex].Y)));
				if (bBetter)
				{
					BestNearIndex = Index;
					BestNearDistSq = DistSq;
				}
			}
			else if (bCollidingNow)
			{
				if (BestReleaseIndex < 0
					|| (Candidate.X < PendingFocusRebuilds[BestReleaseIndex].X
						|| (Candidate.X == PendingFocusRebuilds[BestReleaseIndex].X
							&& Candidate.Y < PendingFocusRebuilds[BestReleaseIndex].Y)))
				{
					BestReleaseIndex = Index;
				}
			}
			else
			{
				const int32 CandidateDelta = DeltaVertsFor(Candidate);
				const bool bBetter = BestOtherIndex < 0
					|| CandidateDelta < BestOtherDelta
					|| (CandidateDelta == BestOtherDelta
						&& (Candidate.X < PendingFocusRebuilds[BestOtherIndex].X
							|| (Candidate.X == PendingFocusRebuilds[BestOtherIndex].X
								&& Candidate.Y < PendingFocusRebuilds[BestOtherIndex].Y)));
				if (bBetter)
				{
					BestOtherIndex = Index;
					BestOtherDelta = CandidateDelta;
				}
			}
		}
		int32 BestIndex = -1;
		if (CollisionCount >= MaxCollisionChunks && BestReleaseIndex >= 0)
		{
			BestIndex = BestReleaseIndex;
		}
		else if (BestNearIndex >= 0)
		{
			BestIndex = BestNearIndex;
		}
		else if (BestReleaseIndex >= 0)
		{
			BestIndex = BestReleaseIndex;
		}
		else
		{
			BestIndex = BestOtherIndex;
		}
		if (BestIndex < 0)
		{
			// Every remaining chunk would exceed a budget this step; leave them
			// for the next call instead of breaking the invariant.
			break;
		}
		const FIntPoint Coord = PendingFocusRebuilds[BestIndex];
		PendingFocusRebuilds.RemoveAtSwap(BestIndex);
		PendingFocusSet.Remove(Coord);
		PendingSinceSeconds.Remove(Coord);
		RebuildChunkAt(Coord);
		// A support proxy can replace a leaving-Near collision 1:1; recompute
		// the measured total so the 40-chunk cap stays exact.
		CollisionCount = NumTotalCollisionChunks();
		++Rebuilt;
	}

	// PERF-ISM: ISM follows per chunk inside RebuildChunkAt; nothing to drain here.

	if (Rebuilt > 0)
	{
		const int32 CollisionChunks = NumTotalCollisionChunks();
		if (CollisionChunks > StTerrainWorldMaxCollisionChunks)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("AStTerrainWorld: focus rebuild left %d collision chunks (budget %d)."),
				CollisionChunks, StTerrainWorldMaxCollisionChunks);
		}
		if (TotalVerts > StTerrainWorldMaxFocusVerts)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("AStTerrainWorld: focus rebuild left %d verts (budget %d)."),
				TotalVerts, StTerrainWorldMaxFocusVerts);
		}
	}
	return Rebuilt;
}

void AStTerrainWorld::RebuildChunkAt(FIntPoint Coord)
{
	const StTerrain::ELodRing Ring = ChunkRings.FindRef(Coord);
	UProceduralMeshComponent* Component = ChunkByCoord.FindRef(Coord).Get();
	if (!IsValid(Component) || Ring == StTerrain::ELodRing::Outside)
	{
		return;
	}

	const double StartSeconds = FPlatformTime::Seconds();
	const StTerrain::FChunkMesh Mesh = StTerrain::BuildLodChunkMesh(Seed, Coord,
		ActiveHeightCtx(), LastFocusM);

	const int32 OldVerts = ChunkVertCounts.FindRef(Coord);
	ChunkVertCounts.Add(Coord, Mesh.Verts.Num());
	TotalVerts += Mesh.Verts.Num() - OldVerts;
	ChunkHashes.Add(Coord, StTerrain::HashChunk(Mesh));

	const bool bNeedsSupport = RequiredSupportChunks.Contains(Coord);
	if (bNeedsSupport)
	{
		bool bNewVisual = false;
		if (!SupportByCoord.Contains(Coord))
		{
			if (VisualChunkCollisionReady(Coord))
			{
				// A1: preserve the existing terrain collider identity while it is
				// physically necessary. The old combined visual+collision PMC
				// becomes a hidden collision-only support collider; visual LOD is
				// published on a new visual-only PMC without mutating collision.
				SupportByCoord.Add(Coord, Component);
				Component->SetVisibility(false);
				Component->SetHiddenInGame(true);
				Component->SetCastShadow(false);
				UProceduralMeshComponent* NewVisual = CreateVisualChunkComponent(Coord);
				ChunkByCoord.Add(Coord, NewVisual);
				Component = NewVisual;
				bNewVisual = true;
				++TotalSupportCreates;
				MaxObservedCollisionChunks = FMath::Max(MaxObservedCollisionChunks, NumCollisionChunks());
				UE_LOG(LogTemp, Log,
					TEXT("AStTerrainWorld: support collider preserved chunk (%d,%d) visualVerts=%d totalCollision=%d/%d."),
					Coord.X, Coord.Y, Mesh.Verts.Num(), NumTotalCollisionChunks(),
					StTerrainWorldMaxCollisionChunks);
			}
			else if (NumTotalCollisionChunks() < StTerrainWorldMaxCollisionChunks)
			{
				if (!EnsureSupportComponent(Coord))
				{
					++SupportBudgetConflicts;
					UE_LOG(LogTemp, Warning,
						TEXT("AStTerrainWorld: support budget conflict at chunk (%d,%d): total collision %d/%d."),
						Coord.X, Coord.Y, NumTotalCollisionChunks(), StTerrainWorldMaxCollisionChunks);
				}
			}
			else
			{
				++SupportBudgetConflicts;
				UE_LOG(LogTemp, Warning,
					TEXT("AStTerrainWorld: support budget conflict at chunk (%d,%d): total collision %d/%d."),
					Coord.X, Coord.Y, NumTotalCollisionChunks(), StTerrainWorldMaxCollisionChunks);
			}
		}
		// Visual component is always collisionless while a support collider owns
		// physical support for this chunk.
		ApplyChunkMesh(*Component, Mesh, Coord, /*bCollision*/ false);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetVisibility(true);
		Component->SetHiddenInGame(false);
		Component->SetCastShadow(true);
		if (bNewVisual)
		{
			Component->RegisterComponent();
		}
	}
	else
	{
		if (SupportByCoord.Contains(Coord))
		{
			// Rebuild is already happening; release held collider without a
			// recursive rebuild, then normal visual path owns collision.
			const TObjectPtr<UProceduralMeshComponent> Held = SupportByCoord.FindRef(Coord);
			SupportByCoord.Remove(Coord);
			if (UProceduralMeshComponent* HeldComp = Held.Get())
			{
				HeldComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				ChunkComponents.Remove(HeldComp);
				HeldComp->ClearAllMeshSections();
				HeldComp->DestroyComponent();
			}
			++TotalSupportReleases;
		}
		if (StTerrain::RingHasCollision(Ring))
		{
			ApplyChunkMesh(*Component, Mesh, Coord, /*bCollision*/ true);
			Component->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Component->SetCollisionObjectType(ECC_WorldStatic);
			Component->SetCollisionResponseToAllChannels(ECR_Block);
		}
		else
		{
			ApplyChunkMesh(*Component, Mesh, Coord, /*bCollision*/ false);
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Component->SetGenerateOverlapEvents(false);
		}
		Component->SetVisibility(true);
		Component->SetHiddenInGame(false);
		Component->SetCastShadow(true);
	}
	MaxObservedCollisionChunks = FMath::Max(MaxObservedCollisionChunks, NumCollisionChunks());

	// GEN-2j: the ring changed, so the chunk's scatter (density multiplier) and
	// its ISM instances follow the new ring.
	if (bZoneDataLoaded && ScatterRules.Num() > 0)
	{
		RefreshScatterChunk(Coord, Ring);
	}

	// PERF-ISM: only this chunk's components are refilled; work beyond the step
	// budget waits for the next UpdateFocus instead of stretching this one.
	if (IsmStepMs < static_cast<double>(IsmStepBudgetMs))
	{
		RebuildIsmForChunk(Coord);
	}
	else if (!PendingIsmSet.Contains(Coord))
	{
		PendingIsmSet.Add(Coord);
		PendingIsmChunks.Add(Coord);
	}

	MaxFocusRebuildMs = FMath::Max(MaxFocusRebuildMs,
		(FPlatformTime::Seconds() - StartSeconds) * 1000.0);
	++TotalFocusRebuilds;
}

void AStTerrainWorld::ApplyChunkMesh(UProceduralMeshComponent& Component,
	const StTerrain::FChunkMesh& Mesh, FIntPoint Coord, bool bCollision)
{
	static const TArray<StTerrain::FZoneDef> StTerrainWorldNoZones;
	const TArray<StTerrain::FZoneDef>& Zones = bZoneDataLoaded ? ZoneStorage : StTerrainWorldNoZones;

	TArray<StTerrain::FZoneSectionGroup> Groups;
	StTerrain::BuildZoneSectionGroups(Mesh, Coord, Zones, Groups);

	TArray<int32> SectionZones;
	SectionZones.Reserve(Groups.Num());
	for (const StTerrain::FZoneSectionGroup& Group : Groups)
	{
		SectionZones.Add(Group.ZoneIndex);
	}
	ChunkSectionZones.Add(Coord, MoveTemp(SectionZones));

	// The resolver map is UPROPERTY-held; this raw view is for the apply call only.
	TMap<FString, UMaterialInterface*> Materials;
	for (const TPair<FString, TObjectPtr<UMaterialInterface>>& Pair : ZoneMaterials)
	{
		Materials.Add(Pair.Key, Pair.Value.Get());
	}
	TArray<FColor> BlendColors;
	StTerrain::BuildZoneEdgeBlendColors(Mesh, Coord, Zones, TerraVisual::ZoneEdgeBlendWidthM, BlendColors);
	const TArray<FColor>* BlendPtr = BlendColors.Num() == Mesh.Verts.Num() ? &BlendColors : nullptr;
	StTerrain::ApplyZoneSections(Component, Mesh, Groups, Zones, Materials, bCollision, BlendPtr);
}

void AStTerrainWorld::RefreshScatterChunk(FIntPoint Coord, StTerrain::ELodRing Ring)
{
	TArray<StTerrain::FScatterInstance> Instances;
	StTerrain::BuildScatterForChunk(Seed, Coord, Ring, ZoneStorage, ScatterRules, Instances);

	const TArray<StTerrain::FScatterInstance>* Old = ScatterByChunk.Find(Coord);
	const int32 OldCount = Old ? Old->Num() : 0;
	ScatterTotal += Instances.Num() - OldCount;

	if (Instances.Num() > 0)
	{
		TArray<double>& Zs = ScatterZMByChunk.FindOrAdd(Coord);
		Zs.Reset(Instances.Num());
		for (const StTerrain::FScatterInstance& Instance : Instances)
		{
			Zs.Add(StTerrain::ZoneHeightM(HeightCtx, Instance.PosM.X, Instance.PosM.Y));
		}
		ScatterByChunk.Add(Coord, MoveTemp(Instances));
	}
	else
	{
		ScatterByChunk.Remove(Coord);
		ScatterZMByChunk.Remove(Coord);
	}
}

void AStTerrainWorld::RebuildIsmLayers()
{
	// PERF-ISM: full pass over the registry. Every chunk refills its own components
	// (created lazily from the pool); keys whose chunk left the registry are released.
	TArray<FIntPoint> Coords;
	ChunkRings.GetKeys(Coords);
	Coords.Sort([](const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	});

	LastIsmRebuiltCoords.Reset();
	LastIsmAddCalls = 0;
	LastIsmAddedInstances = 0;
	IsmStepMs = 0.0;

	for (const FIntPoint& Coord : Coords)
	{
		RebuildIsmForChunk(Coord);
	}

	TArray<FString> Stale;
	for (const TPair<FString, TObjectPtr<UInstancedStaticMeshComponent>>& Pair : IsmByKey)
	{
		const FIsmLayerRef* Ref = IsmRefByKey.Find(Pair.Key);
		if (Ref == nullptr || !ChunkRings.Contains(Ref->Coord))
		{
			Stale.Add(Pair.Key);
		}
	}
	for (const FString& Key : Stale)
	{
		ReleaseIsmComponent(Key);
	}
	PendingIsmChunks.Reset();
	PendingIsmSet.Reset();
	RefreshIsmRefs();
}

void AStTerrainWorld::RebuildIsmForChunk(FIntPoint Coord)
{
	const double StartSeconds = FPlatformTime::Seconds();
	LastIsmRebuiltCoords.Add(Coord);

	const StTerrain::ELodRing Ring = ChunkRings.FindRef(Coord);
	TArray<StTerrain::FIsmLayerData> ChunkLayers;
	const TArray<StTerrain::FScatterInstance>* Instances = ScatterByChunk.Find(Coord);
	if (bZoneDataLoaded && ScatterRules.Num() > 0
		&& Ring != StTerrain::ELodRing::Outside
		&& Instances != nullptr && Instances->Num() > 0)
	{
		// One climate sample per resident chunk. Bias only non-colliding cover
		// within the catalog range. Preserve scatter identities and sample counts.
		const double MidX=(Coord.X+.5)*StTerrain::StTerrainScatterChunkM;
		const double MidY=(Coord.Y+.5)*StTerrain::StTerrainScatterChunkM;
		const double Wet=WorldSimNative::WsWorldgenMoistureAtM(MidX,MidY,Seed);
		const auto Biome=WorldSimNative::WsWorldgenBiome(StTerrain::ZoneHeightM(HeightCtx,MidX,MidY),Wet);
		const auto Resource=WorldSimNative::WsResourcesAt(Seed,Coord.X,Coord.Y);
		const double Cover=Wet*(.5+.5*Resource.Fertility);
		const double Growth=Biome=="water" ? 0. : Biome=="tundra" || Biome=="highland" ? Cover*.5 : Cover;
		StTerrain::StTerrainIsmBuildChunkLayers(Coord, Ring, *Instances,
			ScatterZMByChunk.Find(Coord), ScatterRules, CenterChunk, ChunkLayers, Growth, Wet, Resource.Wood, Resource.Ore);
	}

	TSet<FString> Wanted;
	for (StTerrain::FIsmLayerData& Layer : ChunkLayers)
	{
		if (Layer.Transforms.Num() == 0)
		{
			continue;
		}
		const FString Key = StTerrain::StTerrainIsmLayerKey(Layer);
		Wanted.Add(Key);

		UInstancedStaticMeshComponent* Component = IsmByKey.FindRef(Key).Get();
		if (!IsValid(Component))
		{
			Component = AcquireIsmComponent(Layer);
			if (!IsValid(Component))
			{
				continue; // missing mesh: Warning already logged, no layer
			}
			IsmByKey.Add(Key, Component);
			IsmRefByKey.Add(Key, FIsmLayerRef{Key, Layer.Pool, Layer.Ring, Coord});
			IsmKeysByChunk.FindOrAdd(Coord).AddUnique(Key);
			bIsmRefsDirty = true;
		}
		else
		{
			StTerrain::StTerrainIsmApplyPlacement(*Component, Layer);
		}

		// The catalog scatter height is continuous. The rendered slope is a
		// stitched triangle grid (2/4/8 m cells). Seat decorative rocks on that
		// exact surface without changing scatter seeds, budgets or physical bodies.
		if (Layer.Pool == TEXT("rock") || Layer.Pool == TEXT("boulder"))
		{
			UProceduralMeshComponent* Ground = GetChunkComponent(Coord);
			const FProcMeshSection* Surface = Ground ? Ground->GetProcMeshSection(0) : nullptr;
			const UStaticMesh* Stone = Component->GetStaticMesh();
			if (Surface && Stone)
			{
				const auto& Grid = Surface->ProcVertexBuffer;
				const int32 Width = FMath::RoundToInt(FMath::Sqrt(static_cast<double>(Grid.Num())));
				if (Width > 1 && Width * Width == Grid.Num())
				{
					const double Step = StTerrain::StTerrainIsmChunkSizeCm / (Width - 1);
					const FBox Bounds = Stone->GetBoundingBox();
					FVector Seat = Bounds.GetCenter();
					Seat.Z = Bounds.Min.Z + .25 * Bounds.GetSize().Z;
					for (FTransform& Instance : Layer.Transforms)
					{
						FVector Point = Instance.GetLocation();
						const int32 X = FMath::Clamp(FMath::FloorToInt(Point.X / Step), 0, Width - 2);
						const int32 Y = FMath::Clamp(FMath::FloorToInt(Point.Y / Step), 0, Width - 2);
						const int32 A = Y * Width + X;
						const FVector& B = Grid[A + 1].Position;
						const FVector& C = Grid[A + Width].Position;
						const bool bFirst = Point.X + Point.Y <= (X + Y + 1) * Step;
						const FVector& Corner = Grid[bFirst ? A : A + Width + 1].Position;
						FVector Normal = FVector::CrossProduct(B - Corner, C - Corner).GetSafeNormal();
						if (Normal.Z < 0.) { Normal = -Normal; }
						if (Normal.Z <= UE_SMALL_NUMBER) { continue; }
						Point.Z = Corner.Z - ((Point.X - Corner.X) * Normal.X
							+ (Point.Y - Corner.Y) * Normal.Y) / Normal.Z;
						Instance.SetRotation(FQuat::FindBetweenNormals(FVector::UpVector, Normal) * Instance.GetRotation());
						Instance.SetTranslation(Point - Instance.TransformVector(Seat));
						const FBox Placed = Bounds.TransformBy(Instance);
						Layer.LocalBox.Min.Z = FMath::Min(Layer.LocalBox.Min.Z, Placed.Min.Z);
						Layer.LocalBox.Max.Z = FMath::Max(Layer.LocalBox.Max.Z, Placed.Max.Z);
					}
					if (auto* Chunk = Cast<UStTerrainIsmChunkComponent>(Component))
					{
						Chunk->LocalBox = Layer.LocalBox;
					}
				}
			}
		}
		Component->ClearInstances();
		if (Layer.Pool == TEXT("tree") && !ActivatedTreeIds.IsEmpty())
		{
			Layer.Transforms.RemoveAll([this, Coord](const FTransform& X)
			{
				return ActivatedTreeIds.Contains(StTerrainTreeAim::Key(Seed, Coord, X.GetLocation()));
			});
		}
		Component->AddInstances(Layer.Transforms, /*bShouldReturnIndices*/ false);
		++LastIsmAddCalls;
		LastIsmAddedInstances += Layer.Transforms.Num();
	}

	// Keys of this chunk that the new ring/pool set no longer wants (the ring is
	// part of the key, so a re-ringed chunk releases its old component here).
	if (const TArray<FString>* ChunkKeys = IsmKeysByChunk.Find(Coord))
	{
		TArray<FString> Stale;
		for (const FString& Key : *ChunkKeys)
		{
			if (!Wanted.Contains(Key))
			{
				Stale.Add(Key);
			}
		}
		for (const FString& Key : Stale)
		{
			ReleaseIsmComponent(Key);
		}
	}

	IsmStepMs += (FPlatformTime::Seconds() - StartSeconds) * 1000.0;
}

UInstancedStaticMeshComponent* AStTerrainWorld::AcquireIsmComponent(
	const StTerrain::FIsmLayerData& Layer)
{
	for (int32 Index = 0; Index < IsmFreePool.Num(); ++Index)
	{
		UInstancedStaticMeshComponent* Component = IsmFreePool[Index].Get();
		if (!IsValid(Component))
		{
			IsmFreePool.RemoveAtSwap(Index);
			--Index;
			continue;
		}
		const UStTerrainIsmChunkComponent* ChunkComponent = Cast<UStTerrainIsmChunkComponent>(Component);
		if (ChunkComponent == nullptr || ChunkComponent->Pool != Layer.Pool)
		{
			continue;
		}
		IsmFreePool.RemoveAtSwap(Index);
		StTerrain::StTerrainIsmApplyPlacement(*Component, Layer);
		return Component;
	}
	return StTerrain::StTerrainIsmCreateComponent(*this, *RootComponent, Layer);
}

void AStTerrainWorld::ReleaseIsmComponent(const FString& Key)
{
	const FIsmLayerRef* Ref = IsmRefByKey.Find(Key);
	const FIntPoint Coord = Ref ? Ref->Coord : FIntPoint(0, 0);
	UInstancedStaticMeshComponent* Component = IsmByKey.FindRef(Key).Get();

	IsmByKey.Remove(Key);
	IsmRefByKey.Remove(Key);
	bIsmRefsDirty = true;
	if (TArray<FString>* ChunkKeys = IsmKeysByChunk.Find(Coord))
	{
		ChunkKeys->Remove(Key);
		if (ChunkKeys->Num() == 0)
		{
			IsmKeysByChunk.Remove(Coord);
		}
	}
	if (!IsValid(Component))
	{
		return;
	}

	// Pooled := hidden and empty, never destroyed on a routine ring change.
	Component->ClearInstances();
	Component->SetVisibility(false, true);
	if (IsmFreePool.Num() >= StTerrain::StTerrainIsmFreePoolMax)
	{
		Component->DestroyComponent();
		return;
	}
	IsmFreePool.Add(Component);
}

void AStTerrainWorld::DrainPendingIsm()
{
	while (PendingIsmChunks.Num() > 0 && IsmStepMs < static_cast<double>(IsmStepBudgetMs))
	{
		const FIntPoint Coord = PendingIsmChunks[0];
		PendingIsmChunks.RemoveAt(0);
		PendingIsmSet.Remove(Coord);
		RebuildIsmForChunk(Coord);
	}
}

void AStTerrainWorld::RefreshIsmRefs()
{
	IsmLayerRefs.Reset();
	IsmLayerRefs.Reserve(IsmRefByKey.Num());
	for (const TPair<FString, FIsmLayerRef>& Pair : IsmRefByKey)
	{
		IsmLayerRefs.Add(Pair.Value);
	}
	IsmLayerRefs.Sort([](const FIsmLayerRef& A, const FIsmLayerRef& B)
	{
		return A.Key.Compare(B.Key, ESearchCase::CaseSensitive) < 0;
	});
	bIsmRefsDirty = false;
}

FIntPoint AStTerrainWorld::GetIsmChunkCoord(int32 Index) const
{
	return IsmLayerRefs.IsValidIndex(Index)
		? IsmLayerRefs[Index].Coord
		: FIntPoint(INDEX_NONE, INDEX_NONE);
}

int32 AStTerrainWorld::NumIsmFreeComponents() const
{
	return IsmFreePool.Num();
}

int32 AStTerrainWorld::GetChunkSectionCount(FIntPoint Coord) const
{
	const TArray<int32>* Zones = ChunkSectionZones.Find(Coord);
	return Zones ? Zones->Num() : 0;
}

int32 AStTerrainWorld::GetChunkSectionZone(FIntPoint Coord, int32 SectionIndex) const
{
	const TArray<int32>* Zones = ChunkSectionZones.Find(Coord);
	return (Zones && Zones->IsValidIndex(SectionIndex))
		? (*Zones)[SectionIndex] : INDEX_NONE;
}

int32 AStTerrainWorld::NumZoneMaterials() const
{
	return ZoneMaterials.Num();
}

bool AStTerrainWorld::HasZoneMaterial(const FString& MaterialName) const
{
	return ZoneMaterials.Contains(MaterialName);
}

UMaterialInterface* AStTerrainWorld::GetZoneMaterial(const FString& MaterialName) const
{
	return ZoneMaterials.FindRef(MaterialName).Get();
}

int32 AStTerrainWorld::NumIsmLayers() const
{
	return IsmLayerRefs.Num();
}

bool AStTerrainWorld::GetIsmLayerInfo(int32 Index, FString& OutPool,
	StTerrain::ELodRing& OutRing, int32& OutCount) const
{
	if (!IsmLayerRefs.IsValidIndex(Index))
	{
		return false;
	}
	const FIsmLayerRef& Ref = IsmLayerRefs[Index];
	OutPool = Ref.Pool;
	OutRing = Ref.Ring;
	const UInstancedStaticMeshComponent* Component = IsmByKey.FindRef(Ref.Key).Get();
	OutCount = Component ? Component->GetInstanceCount() : 0;
	return true;
}

UInstancedStaticMeshComponent* AStTerrainWorld::GetIsmComponent(int32 Index) const
{
	if (!IsmLayerRefs.IsValidIndex(Index))
	{
		return nullptr;
	}
	return IsmByKey.FindRef(IsmLayerRefs[Index].Key).Get();
}

const StTerrain::FZoneHeightCtx* AStTerrainWorld::ActiveHeightCtx() const
{
	return bZoneDataLoaded ? &HeightCtx : nullptr;
}

bool AStTerrainWorld::VisualChunkCollisionReady(FIntPoint Coord) const
{
	const UProceduralMeshComponent* Component = ChunkByCoord.FindRef(Coord).Get();
	return IsValid(Component)
		&& Component->GetCollisionEnabled() != ECollisionEnabled::NoCollision;
}

UProceduralMeshComponent* AStTerrainWorld::CreateVisualChunkComponent(FIntPoint Coord)
{
	const StTerrain::FChunkParams Params = StTerrain::MakeLodParams(
		Seed, Coord, StTerrain::ELodRing::Near, ActiveHeightCtx());
	const float ChunkWidthCm = static_cast<float>(Params.Cells) * Params.CellSizeCm;
	UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(this,
		*FString::Printf(TEXT("StTerrainVisual_%d_%d_%d"), Coord.X, Coord.Y, ++VisualSerial));
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetupAttachment(RootComponent);
	Component->SetRelativeLocation(FVector(
		static_cast<float>(Coord.X - CenterChunk.X) * ChunkWidthCm,
		static_cast<float>(Coord.Y - CenterChunk.Y) * ChunkWidthCm,
		0.0f));
	// A visual-only replacement must never contribute a transient collision
	// chunk between construction and its first mesh application.
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetGenerateOverlapEvents(false);
	ChunkComponents.Add(Component);
	return Component;
}

bool AStTerrainWorld::EnsureSupportComponent(FIntPoint Coord)
{
	if (!ChunkRings.Contains(Coord))
	{
		return false;
	}
	if (SupportByCoord.Contains(Coord))
	{
		return true;
	}

	const double StartSeconds = FPlatformTime::Seconds();
	const StTerrain::FZoneHeightCtx* HeightPtr = ActiveHeightCtx();
	// Focus at this chunk's own centre classifies it (and its immediate
	// neighbours) as Near, so the support mesh is the canonical 17x17 terrain
	// heightfield independent of the player's visual LOD ring.
	const FVector2D SelfFocusM(
		(static_cast<double>(Coord.X) + 0.5) * StTerrainWorldChunkSizeM,
		(static_cast<double>(Coord.Y) + 0.5) * StTerrainWorldChunkSizeM);
	const StTerrain::FChunkMesh Mesh = StTerrain::BuildLodChunkMesh(
		Seed, Coord, HeightPtr, SelfFocusM);
	const StTerrain::FChunkParams Params = StTerrain::MakeLodParams(
		Seed, Coord, StTerrain::ELodRing::Near, HeightPtr);
	const float ChunkWidthCm = static_cast<float>(Params.Cells) * Params.CellSizeCm;

	UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(this,
		*FString::Printf(TEXT("StTerrainSupport_%d_%d_%d"), Coord.X, Coord.Y, ++SupportSerial));
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetupAttachment(RootComponent);
	Component->SetRelativeLocation(FVector(
		static_cast<float>(Coord.X - CenterChunk.X) * ChunkWidthCm,
		static_cast<float>(Coord.Y - CenterChunk.Y) * ChunkWidthCm,
		0.0f));
	Component->bUseComplexAsSimpleCollision = true;
	Component->CreateMeshSection(0, Mesh.Verts, Mesh.Tris, Mesh.Normals,
		TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), /*bCreateCollision*/ true);
	Component->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Component->SetCollisionObjectType(ECC_WorldStatic);
	Component->SetCollisionResponseToAllChannels(ECR_Block);
	Component->SetGenerateOverlapEvents(false);
	Component->SetVisibility(false);
	Component->SetHiddenInGame(true);
	Component->SetCastShadow(false);
	Component->RegisterComponent();
	ChunkComponents.Add(Component);

	SupportByCoord.Add(Coord, Component);
	++TotalSupportCreates;
	MaxObservedCollisionChunks = FMath::Max(MaxObservedCollisionChunks, NumTotalCollisionChunks());
	const double BuildMs = (FPlatformTime::Seconds() - StartSeconds) * 1000.0;
	MaxSupportBuildMs = FMath::Max(MaxSupportBuildMs, BuildMs);
	UE_LOG(LogTemp, Log,
		TEXT("AStTerrainWorld: support proxy created chunk (%d,%d) verts=%d totalCollision=%d/%d buildMs=%.3f."),
		Coord.X, Coord.Y, Mesh.Verts.Num(), NumTotalCollisionChunks(),
		StTerrainWorldMaxCollisionChunks, BuildMs);
	return true;
}

void AStTerrainWorld::ReleaseSupportComponent(FIntPoint Coord)
{
	const TObjectPtr<UProceduralMeshComponent> Found = SupportByCoord.FindRef(Coord);
	if (SupportByCoord.Remove(Coord) == 0)
	{
		return;
	}
	UProceduralMeshComponent* Component = Found.Get();
	if (IsValid(Component))
	{
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ChunkComponents.Remove(Component);
		Component->ClearAllMeshSections();
		Component->DestroyComponent();
	}
	++TotalSupportReleases;
	// Physical necessity is gone; if the visual ring is Near now, the visual
	// component takes over terrain collision. The support collider is already
	// removed above, so total collision chunks never transiently exceed budget.
	if (ChunkRings.FindRef(Coord) == StTerrain::ELodRing::Near)
	{
		RebuildChunkAt(Coord);
	}
	MaxObservedCollisionChunks = FMath::Max(MaxObservedCollisionChunks, NumCollisionChunks());
	UE_LOG(LogTemp, Log,
		TEXT("AStTerrainWorld: support collider released chunk (%d,%d), remaining=%d totalCollision=%d/%d."),
		Coord.X, Coord.Y, NumSupportChunks(), NumTotalCollisionChunks(),
		StTerrainWorldMaxCollisionChunks);
}

void AStTerrainWorld::UpdatePhysicalSupport()
{
	const double StartSeconds = FPlatformTime::Seconds();
	RequiredSupportChunks.Reset();
	UWorld* World = GetWorld();
	if (!World || ChunkRings.Num() == 0)
	{
		MaxSupportUpdateMs = FMath::Max(MaxSupportUpdateMs,
			(FPlatformTime::Seconds() - StartSeconds) * 1000.0);
		return;
	}

	const FTransform& TerrainTransform = GetActorTransform();
	const double ChunkCm = static_cast<double>(StTerrainWorldChunkSizeM) * 100.0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor || Actor == this)
		{
			continue;
		}
		TArray<UPrimitiveComponent*> Primitives;
		Actor->GetComponents<UPrimitiveComponent>(Primitives);
		for (UPrimitiveComponent* Prim : Primitives)
		{
			if (!IsValid(Prim) || !Prim->IsSimulatingPhysics())
			{
				continue;
			}
			// Character capsules are kinematically driven by CharacterMovement,
			// not terrain-supported rigid bodies; do not reserve terrain for them.
			if (Prim->GetCollisionObjectType() == ECC_Pawn)
			{
				continue;
			}
			if (Prim->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
			{
				continue;
			}
			const FBox Box = Prim->Bounds.GetBox();
			const FVector Velocity = Prim->GetPhysicsLinearVelocity();
			const FVector Expand(
				FMath::Abs(Velocity.X) * StTerrainWorldSupportLookaheadSeconds
					+ StTerrainWorldSupportBoundaryMarginCm,
				FMath::Abs(Velocity.Y) * StTerrainWorldSupportLookaheadSeconds
					+ StTerrainWorldSupportBoundaryMarginCm,
				0.0);
			const FBox Swept = Box.ExpandBy(Expand);
			const FVector MinLocal = TerrainTransform.InverseTransformPosition(Swept.Min);
			const FVector MaxLocal = TerrainTransform.InverseTransformPosition(Swept.Max);
			const int32 MinX = CenterChunk.X + FMath::FloorToInt(MinLocal.X / ChunkCm);
			const int32 MaxX = CenterChunk.X + FMath::FloorToInt(MaxLocal.X / ChunkCm);
			const int32 MinY = CenterChunk.Y + FMath::FloorToInt(MinLocal.Y / ChunkCm);
			const int32 MaxY = CenterChunk.Y + FMath::FloorToInt(MaxLocal.Y / ChunkCm);
			for (int32 X = MinX; X <= MaxX; ++X)
			{
				for (int32 Y = MinY; Y <= MaxY; ++Y)
				{
					const FIntPoint Coord(X, Y);
					if (ChunkRings.Contains(Coord))
					{
						RequiredSupportChunks.Add(Coord);
					}
				}
			}
		}
	}

	// Reclaim obsolete proxies before allocating this frame's required support.
	TArray<FIntPoint> ToRelease;
	for (const TPair<FIntPoint, TObjectPtr<UProceduralMeshComponent>>& Pair : SupportByCoord)
	{
		if (!RequiredSupportChunks.Contains(Pair.Key))
		{
			ToRelease.Add(Pair.Key);
		}
	}
	for (const FIntPoint& Coord : ToRelease)
	{
		ReleaseSupportComponent(Coord);
	}
	int32 CollisionCount = NumTotalCollisionChunks();
	int32 MissedThisUpdate = 0;
	FIntPoint FirstMiss = FIntPoint::ZeroValue;
	TArray<FIntPoint> RequiredSorted;
	RequiredSorted.Reserve(RequiredSupportChunks.Num());
	for (const FIntPoint& Coord : RequiredSupportChunks)
	{
		RequiredSorted.Add(Coord);
	}
	RequiredSorted.Sort([](const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	});
	for (const FIntPoint& Coord : RequiredSorted)
	{
		if (SupportByCoord.Contains(Coord))
		{
			// A1: held collider identity stays untouched while physical support
			// is required; visual LOD is independent and made collisionless on
			// rebuild. Do not release it just because a visual ring becomes Near.
			continue;
		}
		if (!VisualChunkCollisionReady(Coord))
		{
			// No existing terrain collider to preserve (e.g. body crossed into a
			// Far/Mid chunk). Create a hidden collision-only proxy from the real
			// heightfield, within the 40-chunk cap.
			if (CollisionCount < StTerrainWorldMaxCollisionChunks && EnsureSupportComponent(Coord))
			{
				++CollisionCount;
			}
			else
			{
				if (MissedThisUpdate == 0) FirstMiss = Coord;
				++MissedThisUpdate;
				++SupportBudgetConflicts;
			}
		}
	}
	// Count every miss without scanning all chunks and logging per miss.
	if (MissedThisUpdate > 0)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("AStTerrainWorld: support budget conflict at chunk (%d,%d): total collision %d/%d required=%d missed=%d cumulative=%d."),
			FirstMiss.X, FirstMiss.Y, CollisionCount, StTerrainWorldMaxCollisionChunks,
			RequiredSupportChunks.Num(), MissedThisUpdate, SupportBudgetConflicts);
	}
	MaxObservedCollisionChunks = FMath::Max(MaxObservedCollisionChunks, NumCollisionChunks());
	MaxSupportUpdateMs = FMath::Max(MaxSupportUpdateMs,
		(FPlatformTime::Seconds() - StartSeconds) * 1000.0);
}

int32 AStTerrainWorld::NumSupportChunks() const
{
	int32 Count = 0;
	for (const TPair<FIntPoint, TObjectPtr<UProceduralMeshComponent>>& Pair : SupportByCoord)
	{
		const UProceduralMeshComponent* Component = Pair.Value.Get();
		if (IsValid(Component)
			&& Component->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
		{
			++Count;
		}
	}
	return Count;
}

int32 AStTerrainWorld::NumTotalCollisionChunks() const
{
	// All visual and support collider components live in ChunkComponents, so
	// the measured NumCollisionChunks is the exact total (never double-counted).
	return NumCollisionChunks();
}

int32 AStTerrainWorld::GetSupportCollisionVerts() const
{
	int32 Verts = 0;
	for (const TPair<FIntPoint, TObjectPtr<UProceduralMeshComponent>>& Pair : SupportByCoord)
	{
		UProceduralMeshComponent* Component = Pair.Value.Get();
		if (IsValid(Component))
		{
			const FProcMeshSection* Section = Component->GetProcMeshSection(0);
			if (Section)
			{
				Verts += Section->ProcVertexBuffer.Num();
			}
		}
	}
	return Verts;
}

int32 AStTerrainWorld::NumPhysicallyRequiredSupportChunks() const
{
	return RequiredSupportChunks.Num();
}

double AStTerrainWorld::GetOldestPendingAgeSeconds() const
{
	if (PendingFocusRebuilds.Num() == 0)
	{
		return 0.0;
	}
	const double Now = FPlatformTime::Seconds();
	double Oldest = 0.0;
	for (const FIntPoint& Coord : PendingFocusRebuilds)
	{
		if (const double* Since = PendingSinceSeconds.Find(Coord))
		{
			Oldest = FMath::Max(Oldest, Now - *Since);
		}
	}
	return Oldest;
}

UProceduralMeshComponent* AStTerrainWorld::GetSupportComponent(FIntPoint Coord) const
{
	return SupportByCoord.FindRef(Coord).Get();
}

TArray<FIntPoint> AStTerrainWorld::GetSupportChunkCoords() const
{
	TArray<FIntPoint> Coords;
	SupportByCoord.GetKeys(Coords);
	return Coords;
}
