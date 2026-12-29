// GEN-2m gates: the lab game mode spawns the one lake volume actor (TerraLake),
// a falling body wakes the lake patch through it, and the void insurance brings
// a pawn that tunneled below the terrain back to the spawn platform.
// Test-world idiom: CreatureFightFixture::FWorld + explicit GameMode StartPlay,
// manual Chaos stepping as in StTerrainLakeVolumeTests.
// Unity discipline: StTerrainLabWaterTest prefix, qualified types, no
// file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/Paths.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/WaterSphCore.h"
#include "Terrain/StTerrainLabGameMode.h"
#include "Terrain/StTerrainLakePatch.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Terrain/StTerrainWorld.h"

namespace StTerrainLabWaterTest
{
	static AStTerrainLabGameMode* StTerrainLabWaterTestStart(UWorld* World)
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

	// Same manual Chaos stepping as StTerrainLakeVolumeTests: World->Tick drives
	// actor ticks (game mode rescue + lake contact query), the scene pass moves
	// simulated bodies when bStepPhysics is set.
	static void StTerrainLabWaterTestStep(UWorld* World, int32 Ticks, float Dt, bool bStepPhysics)
	{
		FPhysScene_Chaos* Scene = (bStepPhysics && World) ? World->GetPhysicsScene() : nullptr;
		const FVector Gravity(0.f, 0.f, -981.f);
		for (int32 Tick = 0; Tick < Ticks; ++Tick)
		{
			++GFrameCounter;
			World->Tick(ELevelTick::LEVELTICK_All, Dt);
			if (Scene)
			{
				Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
				Scene->StartFrame();
				Scene->WaitPhysScenes();
				Scene->EndFrame();
			}
		}
		if (Scene)
		{
			Scene->WaitSolverTasks();
		}
	}

	// A gravity body starts above the lake surface and falls through at 8 m/s.
	static AActor* StTerrainLabWaterTestDropBody(UWorld* World, const StTerrain::FLakeDef& Lake)
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!World || !Cube)
		{
			return nullptr;
		}
		const FVector Location(Lake.CenterXM * 100.0, Lake.CenterYM * 100.0,
			Lake.SurfaceZM * 100.0 + 250.0);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
		if (!Actor)
		{
			return nullptr;
		}
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
		Actor->SetRootComponent(Mesh);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetStaticMesh(Cube);
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Mesh->SetCollisionResponseToAllChannels(ECR_Block);
		Mesh->RegisterComponent();
		Actor->SetActorLocation(Location);
		Mesh->SetSimulatePhysics(true);
		Mesh->SetPhysicsLinearVelocity(FVector(0.f, 0.f, -800.f));
		return Actor;
	}

	// "splash=N coarsen=N freeze=N thaw=N dropped=N" -> one key.
	static bool StTerrainLabWaterTestParseStat(const FString& Stats, const TCHAR* Key, int32& OutValue)
	{
		TArray<FString> Fields;
		Stats.ParseIntoArray(Fields, TEXT(" "), true);
		for (const FString& Field : Fields)
		{
			FString FieldKey;
			FString FieldValue;
			if (Field.Split(TEXT("="), &FieldKey, &FieldValue) && FieldKey == Key
				&& FieldValue.IsNumeric())
			{
				OutValue = FCString::Atoi(*FieldValue);
				return true;
			}
		}
		return false;
	}
}

// 1. After StartPlay exactly one actor carries the TerraLake tag (S24 contract:
// one LakeVolume; river/stream stay descriptors), and the game mode reports it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabLakeActorPresentTest,
	"Game.Terrain.LabLakeActorPresent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabLakeActorPresentTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLabWaterTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLabLakeActorPresent"));
	AStTerrainLabGameMode* GameMode = StTerrainLabWaterTestStart(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), GameMode)) { return false; }

	const FName LakeTag(TEXT("TerraLake"));
	int32 LakeActors = 0;
	AActor* LakeActor = nullptr;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		if (It->ActorHasTag(LakeTag))
		{
			++LakeActors;
			LakeActor = *It;
		}
	}
	AddInfo(FString::Printf(TEXT("GEN-2m lake actors by tag: %d"), LakeActors));

	TestEqual(TEXT("exactly one TerraLake actor after StartPlay"), LakeActors, 1);
	if (!TestNotNull(TEXT("lake actor"), LakeActor)) { return false; }
	TestTrue(TEXT("lake actor is AStTerrainLakeVolume"),
		LakeActor->IsA<AStTerrainLakeVolume>());
	TestTrue(TEXT("game mode reports the lake volume"), GameMode->GetLakeVolume() == LakeActor);
	TestEqual(TEXT("no rescue while the pawn stands"), GameMode->GetRescueCount(), 0);
	return true;
}

// 2. A body falling into the lake wakes the GEN-2h LOCAL patch through the
// actor: grains within the local cap and splash counted in the VFX stats.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabLakeWakesOnBodyTest,
	"Game.Terrain.LabLakeWakesOnBody",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabLakeWakesOnBodyTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLabWaterTest;
	StTerrain::FLakeDef Lake;
	FString Error;
	if (!TestTrue(TEXT("water.csv lake loads"),
		StTerrain::LoadLakeFromWaterCsv(FPaths::ProjectDir() / TEXT("docs/data/world/water.csv"),
			Lake, Error)))
	{
		AddError(Error);
		return false;
	}

	CreatureFightFixture::FWorld World(TEXT("StTerrainLabLakeWakesOnBody"));
	AStTerrainLabGameMode* GameMode = StTerrainLabWaterTestStart(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), GameMode)) { return false; }
	if (!TestNotNull(TEXT("lake volume actor"), GameMode->GetLakeVolume())) { return false; }

	URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(World.Get());
	if (!TestNotNull(TEXT("water subsystem"), Bridge)) { return false; }

	if (!TestNotNull(TEXT("falling body"), StTerrainLabWaterTestDropBody(World.Get(), Lake)))
	{
		return false;
	}
	StTerrainLabWaterTestStep(World.Get(), 24, 1.f / 30.f, true);

	const int32 Grains = Bridge->GetSphGrainCount();
	const FString Stats = Bridge->GetSphVfxStatsString();
	int32 Splash = 0;
	const bool bSplashParsed = StTerrainLabWaterTestParseStat(Stats, TEXT("splash"), Splash);
	AddInfo(FString::Printf(TEXT("GEN-2m wake: grains=%d stats [%s]"), Grains, *Stats));

	TestTrue(TEXT("lake patch spawned (grains > 0)"), Grains > 0);
	TestTrue(TEXT("grains within the local cap (<= 512)"), Grains <= 512);
	TestTrue(TEXT("splash counted in the VFX stats"), bSplashParsed && Splash > 0);
	return true;
}

// 3. Void insurance: the pawn is moved 1000 m below the terrain, and the next
// tick period teleports it back to the spawn platform exactly once.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabRescueFromVoidTest,
	"Game.Terrain.LabRescueFromVoid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabRescueFromVoidTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLabWaterTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLabRescueFromVoid"));
	AStTerrainLabGameMode* GameMode = StTerrainLabWaterTestStart(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), GameMode)) { return false; }

	AStTerrainWorld* Terrain = GameMode->GetTerrainWorld();
	if (!TestNotNull(TEXT("terrain world actor"), Terrain)) { return false; }
	APlayerController* Controller = World.Get()->GetFirstPlayerController();
	if (!TestNotNull(TEXT("player controller"), Controller)) { return false; }
	APawn* Pawn = Controller->GetPawn();
	if (!TestNotNull(TEXT("possessed pawn"), Pawn)) { return false; }

	const FVector SpawnLocation = Terrain->GetSpawnLocationCm();
	Pawn->SetActorLocation(SpawnLocation - FVector(0.0, 0.0, 100000.0), false, nullptr,
		ETeleportType::TeleportPhysics);

	// Two tick periods of 0.25 s: the first one runs the rescue check.
	StTerrainLabWaterTestStep(World.Get(), 2, 0.25f, false);

	const FVector After = Pawn->GetActorLocation();
	AddInfo(FString::Printf(TEXT("GEN-2m rescue: pawn (%.1f, %.1f, %.1f) spawn (%.1f, %.1f, %.1f) RescueCount=%d"),
		After.X, After.Y, After.Z, SpawnLocation.X, SpawnLocation.Y, SpawnLocation.Z,
		GameMode->GetRescueCount()));

	TestEqual(TEXT("rescue fired exactly once"), GameMode->GetRescueCount(), 1);
	TestTrue(TEXT("pawn returned to the spawn platform"),
		FVector::Dist(After, SpawnLocation) <= 300.0);
	TestTrue(TEXT("pawn is above the terrain surface"), After.Z > 0.0);
	return true;
}

// 4. A pawn standing on the platform is never rescued: ten ticks, zero rescues.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabNoRescueOnGroundTest,
	"Game.Terrain.LabNoRescueOnGround",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabNoRescueOnGroundTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLabWaterTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLabNoRescueOnGround"));
	AStTerrainLabGameMode* GameMode = StTerrainLabWaterTestStart(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), GameMode)) { return false; }

	APlayerController* Controller = World.Get()->GetFirstPlayerController();
	if (!TestNotNull(TEXT("player controller"), Controller)) { return false; }
	APawn* Pawn = Controller->GetPawn();
	if (!TestNotNull(TEXT("possessed pawn"), Pawn)) { return false; }

	StTerrainLabWaterTestStep(World.Get(), 10, 1.f / 30.f, false);

	AddInfo(FString::Printf(TEXT("GEN-2m ground: pawn Z %.1f RescueCount=%d"),
		Pawn->GetActorLocation().Z, GameMode->GetRescueCount()));
	TestEqual(TEXT("no rescue while standing on the platform"), GameMode->GetRescueCount(), 0);
	return true;
}

#endif
