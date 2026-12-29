// GEN-2i gates: the terrain lab game mode spawns the one AStTerrainWorld, the
// lake ends up as the water subsystem's REST body, and the production pawn
// stands on the spawn platform. Test-world idiom: CreatureFightFixture::FWorld,
// explicit GameMode StartPlay (proven by MaterialLab path tests).
// Unity discipline: StTerrainLabTest prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Terrain/StTerrainLabGameMode.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Terrain/StTerrainWorld.h"
#include "Terrain/StTerrainZones.h"
#include "Terrain/StTerrainZoneHeight.h"
#include "Terrain/StTerrainLakePatch.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/WaterSphCore.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/Paths.h"

namespace StTerrainLabTest
{
	static AStTerrainLabGameMode* StTerrainLabTestStart(UWorld* World)
	{
		if (World == nullptr)
		{
			return nullptr;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStTerrainLabGameMode* GameMode = World->SpawnActor<AStTerrainLabGameMode>(
			FVector::ZeroVector, FRotator::ZeroRotator, Params);
		if (GameMode != nullptr)
		{
			GameMode->StartPlay();
		}
		return GameMode;
	}

	static bool StTerrainLabTestLoadZones(TArray<StTerrain::FZoneDef>& OutZones,
		StTerrain::FZoneHeightCtx& OutCtx, FString& OutError)
	{
		const FString WorldDir = FPaths::ProjectDir() / TEXT("docs/data/world");
		return StTerrain::LoadZoneHeightCtx(WorldDir, OutZones, OutCtx, OutError);
	}

	static bool StTerrainLabTestIsServiceActor(const AActor* Actor)
	{
		if (Actor->IsA<AStTerrainWorld>()
			|| Actor->IsA<AStTerrainLakeVolume>()
			|| Actor->IsA<APawn>()
			|| Actor->IsA<APlayerController>()
			|| Actor->IsA<APlayerState>()
			|| Actor->IsA<APlayerCameraManager>()
			|| Actor->IsA<AGameModeBase>()
			|| Actor->IsA<AGameStateBase>()
			|| Actor->IsA<AWorldSettings>())
		{
			return true;
		}
		// Engine/plugin world scaffolding (world brush, DefaultPhysicsVolume,
		// MassVisualizer, SmartObject/Chaos renderers, network/gameplay-debug
		// managers) is native infrastructure, not a spawn of the lab. Every
		// actor of THIS project module ("/Script/Game") must match the list above.
		const UClass* Class = Actor->GetClass();
		const UPackage* Package = Class ? Class->GetPackage() : nullptr;
		return Package != nullptr && !Package->GetName().Equals(TEXT("/Script/Game"));
	}
}

// 1. StartPlay spawns exactly one AStTerrainWorld whose ring membership matches
// the disc classifier (GEN-2g counts, taken from CountChunksByRing, not pinned).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabSpawnsWorldTest,
	"Game.Terrain.LabSpawnsWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabSpawnsWorldTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLabTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLabSpawnsWorld"));
	AStTerrainLabGameMode* GameMode = StTerrainLabTestStart(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), GameMode)) { return false; }

	int32 WorldActors = 0;
	AStTerrainWorld* Terrain = nullptr;
	for (TActorIterator<AStTerrainWorld> It(World.Get()); It; ++It)
	{
		++WorldActors;
		Terrain = *It;
	}
	TestEqual(TEXT("exactly one AStTerrainWorld after StartPlay"), WorldActors, 1);
	if (!TestNotNull(TEXT("terrain world actor"), Terrain)) { return false; }
	TestTrue(TEXT("game mode reports the spawned world"), GameMode->GetTerrainWorld() == Terrain);

	const StTerrain::FLodStats Budget = StTerrain::CountChunksByRing(528.0f);
	AddInfo(FString::Printf(TEXT("GEN-2i world: chunks=%d Near=%d Mid=%d Far=%d verts=%d (budget %d/%d/%d)"),
		Terrain->NumChunks(), Terrain->NumByRing(StTerrain::ELodRing::Near),
		Terrain->NumByRing(StTerrain::ELodRing::Mid),
		Terrain->NumByRing(StTerrain::ELodRing::Far), Terrain->GetTotalVerts(),
		Budget.NearChunks, Budget.MidChunks, Budget.FarChunks));

	TestTrue(TEXT("world is not empty"), Terrain->NumChunks() > 0);
	TestEqual(TEXT("Near chunks == disc budget"), Terrain->NumByRing(StTerrain::ELodRing::Near), Budget.NearChunks);
	TestEqual(TEXT("Mid chunks == disc budget"), Terrain->NumByRing(StTerrain::ELodRing::Mid), Budget.MidChunks);
	TestEqual(TEXT("Far chunks == disc budget"), Terrain->NumByRing(StTerrain::ELodRing::Far), Budget.FarChunks);
	TestEqual(TEXT("chunk total == ring total"), Terrain->NumChunks(),
		Budget.NearChunks + Budget.MidChunks + Budget.FarChunks);
	TestTrue(TEXT("zone data loaded by the world"), Terrain->HasZoneData());
	return true;
}

// 2. The pawn is possessed, stands at the spawn point (0,0) 200 cm above the
// zone height, not underground, and its dominant zone is not Liquid (water/lava).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabPlayerOnPlatformTest,
	"Game.Terrain.LabPlayerOnPlatform",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabPlayerOnPlatformTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLabTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLabPlayerOnPlatform"));
	AStTerrainLabGameMode* GameMode = StTerrainLabTestStart(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), GameMode)) { return false; }

	APlayerController* Controller = World.Get()->GetFirstPlayerController();
	if (!TestNotNull(TEXT("player controller"), Controller)) { return false; }
	APawn* Pawn = Controller->GetPawn();
	if (!TestNotNull(TEXT("possessed pawn"), Pawn)) { return false; }

	AStTerrainWorld* Terrain = GameMode->GetTerrainWorld();
	if (!TestNotNull(TEXT("terrain world actor"), Terrain)) { return false; }
	const FVector SpawnLocation = Terrain->GetSpawnLocationCm();

	TArray<StTerrain::FZoneDef> Zones;
	StTerrain::FZoneHeightCtx Ctx;
	FString Error;
	if (!TestTrue(TEXT("zone data loads"), StTerrainLabTestLoadZones(Zones, Ctx, Error)))
	{
		AddError(Error);
		return false;
	}
	const double SurfaceCm = StTerrain::ZoneHeightM(Ctx, 0.0, 0.0) * 100.0;
	const FVector PawnLocation = Pawn->GetActorLocation();
	AddInfo(FString::Printf(TEXT("GEN-2i spawn: pawn (%.1f, %.1f, %.1f) spawn point (%.1f, %.1f, %.1f), surface %.1f cm"),
		PawnLocation.X, PawnLocation.Y, PawnLocation.Z,
		SpawnLocation.X, SpawnLocation.Y, SpawnLocation.Z, SurfaceCm));

	TestTrue(TEXT("pawn stands on the spawn point"),
		PawnLocation.Equals(SpawnLocation, 1.0));
	TestTrue(TEXT("pawn is above the terrain surface"),
		PawnLocation.Z >= SurfaceCm + 100.0);
	TestTrue(TEXT("spawn X/Y are the world origin"),
		FMath::Abs(PawnLocation.X) <= 1.0 && FMath::Abs(PawnLocation.Y) <= 1.0);

	const int32 ZoneIndex = StTerrain::DominantZoneIndex(Zones, 0.0, 0.0);
	if (!TestTrue(TEXT("dominant zone at spawn exists"), Zones.IsValidIndex(ZoneIndex))) { return false; }
	const StTerrain::FZoneDef& Zone = Zones[ZoneIndex];
	AddInfo(FString::Printf(TEXT("GEN-2i spawn zone: %s phase=%s material=%s"),
		*Zone.Id, *Zone.Phase, *Zone.MaterialName));
	TestTrue(TEXT("spawn zone is not Liquid (no water or lava)"), Zone.Phase != TEXT("Liquid"));
	return true;
}

// 3. After StartPlay the lake is the subsystem's single REST body: positive
// volume mass, boundary set, zero SPH particles.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabLakeAppliedRestTest,
	"Game.Terrain.LabLakeAppliedRest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabLakeAppliedRestTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLabTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLabLakeAppliedRest"));
	AStTerrainLabGameMode* GameMode = StTerrainLabTestStart(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), GameMode)) { return false; }

	URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(World.Get());
	if (!TestNotNull(TEXT("water subsystem"), Bridge)) { return false; }
	const WaterSph::FCore& Core = Bridge->SphCore();

	StTerrain::FLakeDef Lake;
	FString Error;
	const FString WaterCsv = FPaths::ProjectDir() / TEXT("docs/data/world/water.csv");
	if (!TestTrue(TEXT("water.csv lake loads"), StTerrain::LoadLakeFromWaterCsv(WaterCsv, Lake, Error)))
	{
		AddError(Error);
		return false;
	}
	const WaterSph::FVolume Expected = StTerrain::MakeLakeVolume(Lake);
	AddInfo(FString::Printf(TEXT("GEN-2i lake: volume mass %.3f kg (expected %.3f kg), particles %d"),
		Core.GetVolume().MassKg, Expected.MassKg, Core.ParticleCount()));

	TestTrue(TEXT("lake volume has mass"), Core.GetVolume().MassKg > 0.0);
	TestTrue(TEXT("lake mass == MakeLakeVolume (1e-6 rel)"),
		FMath::Abs(Core.GetVolume().MassKg - Expected.MassKg) <= 1.0e-6 * FMath::Abs(Expected.MassKg));
	TestEqual(TEXT("lake REST has zero particles"), Core.ParticleCount(), 0);
	TestTrue(TEXT("lake boundary is set"), Core.HasBoundary());
	return true;
}

// 4. Only the world, the pawn, its controller and engine service actors exist;
// nothing else (and nothing tagged) is left in the test world.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabNoStrayActorsTest,
	"Game.Terrain.LabNoStrayActors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabNoStrayActorsTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLabTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLabNoStrayActors"));
	AStTerrainLabGameMode* GameMode = StTerrainLabTestStart(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), GameMode)) { return false; }

	int32 TotalActors = 0;
	int32 StrayActors = 0;
	int32 TaggedActors = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		if (Actor == nullptr)
		{
			continue;
		}
		++TotalActors;
		if (!StTerrainLabTestIsServiceActor(Actor))
		{
			++StrayActors;
			AddInfo(FString::Printf(TEXT("stray actor: %s (%s)"),
				*Actor->GetName(), *Actor->GetClass()->GetName()));
		}
		// GEN-2m harness disclosure: the lake actor legitimately carries the
		// TerraLake tag (its only tag); this test counts unexpected tags only.
		if (Actor->Tags.Num() > 0 && !Actor->ActorHasTag(FName(TEXT("TerraLake"))))
		{
			++TaggedActors;
		}
	}
	AddInfo(FString::Printf(TEXT("GEN-2i actors: total=%d stray=%d tagged=%d"),
		TotalActors, StrayActors, TaggedActors));

	TestEqual(TEXT("no stray actors beyond world/pawn/controller/service"), StrayActors, 0);
	TestEqual(TEXT("no tagged actors"), TaggedActors, 0);
	return true;
}

#endif
