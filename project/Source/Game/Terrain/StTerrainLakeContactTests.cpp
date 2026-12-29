// LAKE-CONTACT-1A: physical terrain support on dry ground, the real lake bed,
// during LOD focus transitions, with a non-blocking liquid surface and the
// existing collision/vertex budgets. Test-only fixtures use the same lab
// GameMode and manual Chaos stepping as StTerrainLabWaterTests.
// Unity discipline: StTerrainLakeContact prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CollisionQueryParams.h"
#include "Components/StaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/Paths.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "ProceduralMeshComponent.h"
#include "Terrain/StTerrainLabGameMode.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Terrain/StTerrainLod.h"
#include "Terrain/StTerrainWorld.h"

namespace StTerrainLakeContactTest
{
	constexpr int32 StTerrainLakeContactMaxCollision = 40;
	constexpr int32 StTerrainLakeContactMaxVerts = 45000;
	constexpr float StTerrainLakeContactBedZM = -6.0f;
	constexpr float StTerrainLakeContactSurfaceZM = 0.0f;

	struct FCube
	{
		AActor* Actor = nullptr;
		UStaticMeshComponent* Mesh = nullptr;
	};

	AStTerrainLabGameMode* StTerrainLakeContactStartLab(UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStTerrainLabGameMode* Mode = World->SpawnActor<AStTerrainLabGameMode>(
			FVector::ZeroVector, FRotator::ZeroRotator, Params);
		if (Mode)
		{
			Mode->StartPlay();
		}
		return Mode;
	}

	void StTerrainLakeContactStep(UWorld* World, int32 Ticks, float Dt, bool bStepPhysics)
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

	void StTerrainLakeContactDrainFocus(UWorld* World, AStTerrainWorld* Terrain)
	{
		StTerrainLakeContactStep(World, 1, 0.26f, false);
		for (int32 Guard = 0; Guard < 512 && Terrain && Terrain->NumPendingRebuilds() > 0; ++Guard)
		{
			StTerrainLakeContactStep(World, 1, 0.26f, false);
		}
	}

	FCube StTerrainLakeContactSpawnCube(UWorld* World, const FVector& Location,
		const FVector& Velocity)
	{
		FCube Out;
		UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!World || !CubeMesh)
		{
			return Out;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
		if (!Actor)
		{
			return Out;
		}
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
		Actor->SetRootComponent(Mesh);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetStaticMesh(CubeMesh);
		// 50 cm cube: transform/rescale before physics attaches.
		Mesh->SetRelativeScale3D(FVector(0.5f));
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Mesh->SetCollisionObjectType(ECC_PhysicsBody);
		Mesh->SetCollisionResponseToAllChannels(ECR_Block);
		Mesh->RegisterComponent();
		Actor->SetActorLocation(Location);
		Mesh->SetSimulatePhysics(true);
		Mesh->SetPhysicsLinearVelocity(Velocity);
		Out.Actor = Actor;
		Out.Mesh = Mesh;
		return Out;
	}

	bool StTerrainLakeContactTrace(UWorld* World, const FVector2D& XY, float StartZ, float EndZ,
		const TArray<AActor*>& Ignore, FHitResult& OutHit)
	{
		if (!World)
		{
			return false;
		}
		FCollisionQueryParams Params(FName(TEXT("StTerrainLakeContactProbe")), false);
		for (AActor* Actor : Ignore)
		{
			if (Actor)
			{
				Params.AddIgnoredActor(Actor);
			}
		}
		return World->LineTraceSingleByChannel(OutHit, FVector(XY.X, XY.Y, StartZ),
			FVector(XY.X, XY.Y, EndZ), ECC_Visibility, Params);
	}

	bool StTerrainLakeContactChunkHits(UWorld* World, AStTerrainWorld* Terrain, FIntPoint Coord,
		const TArray<AActor*>& Ignore, FHitResult& OutHit)
	{
		UProceduralMeshComponent* Component = Terrain ? Terrain->GetChunkComponent(Coord) : nullptr;
		if (!Component)
		{
			return false;
		}
		const FVector Origin = Component->GetComponentLocation();
		const FVector2D Center(Origin.X + 1600.0, Origin.Y + 1600.0);
		if (!StTerrainLakeContactTrace(World, Center, 50000.0, -50000.0, Ignore, OutHit))
		{
			return false;
		}
		return OutHit.GetComponent() == static_cast<UPrimitiveComponent*>(Component);
	}

	void StTerrainLakeContactSetPawn(APawn* Pawn, const FVector& Location)
	{
		if (Pawn)
		{
			Pawn->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
}

// A: dry Near terrain supports a 50 cm body before any lake/focus change.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeContactDrySupportTest,
	"Game.Terrain.LakeContact.DryTerrainSupport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeContactDrySupportTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLakeContactTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLakeContactDry"));
	AStTerrainLabGameMode* Mode = StTerrainLakeContactStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	const FVector2D DropXY(900.0, 900.0);
	FHitResult Ground;
	const bool bGroundHit = StTerrainLakeContactTrace(World.Get(), DropXY, 2000.0, -2000.0,
		{ Pawn }, Ground);
	if (!TestTrue(TEXT("dry Near ground trace hits before drop"), bGroundHit)) { return false; }
	const double GroundZ = Ground.ImpactPoint.Z;

	const FVector Start(DropXY.X, DropXY.Y, GroundZ + 250.0);
	const FCube Cube = StTerrainLakeContactSpawnCube(World.Get(), Start, FVector(0.f, 0.f, -200.f));
	if (!TestNotNull(TEXT("dry cube"), Cube.Actor)) { return false; }

	double MinZ = Start.Z;
	double FinalZ = Start.Z;
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		StTerrainLakeContactStep(World.Get(), 1, 1.f / 30.f, true);
		FinalZ = Cube.Mesh->GetComponentLocation().Z;
		MinZ = FMath::Min(MinZ, FinalZ);
	}
	const FVector FinalVel = Cube.Mesh->GetPhysicsLinearVelocity();
	AddInfo(FString::Printf(TEXT("LAKE-CONTACT Dry: groundZ=%.1f finalZ=%.1f minZ=%.1f vz=%.1f rescue=%d"),
		GroundZ, FinalZ, MinZ, FinalVel.Z, Mode->GetRescueCount()));

	TestTrue(TEXT("dry cube never falls through Near terrain"), MinZ >= GroundZ - 50.0);
	TestTrue(TEXT("dry cube settles near ground+25"), FinalZ >= GroundZ - 10.0 && FinalZ <= GroundZ + 80.0);
	TestTrue(TEXT("dry cube vertical speed settles"), FMath::Abs(FinalVel.Z) < 30.0);
	TestEqual(TEXT("no pawn rescue on dry ground"), Mode->GetRescueCount(), 0);
	return true;
}

// B: after focus drains at the lake, a 50 cm body settles on the real bed
// (z near -600 cm), never enters the void and does not trigger pawn rescue.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeContactStableBedTest,
	"Game.Terrain.LakeContact.StableLakeBedSupport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeContactStableBedTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLakeContactTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLakeContactStableBed"));
	AStTerrainLabGameMode* Mode = StTerrainLakeContactStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	const FVector LakeCenterCm(0.0, -26000.0, 200.0);
	StTerrainLakeContactSetPawn(Pawn, LakeCenterCm);
	StTerrainLakeContactDrainFocus(World.Get(), Terrain);
	TestEqual(TEXT("focus queue drained at lake"), Terrain->NumPendingRebuilds(), 0);

	const FVector2D DropXY(500.0, -26000.0);
	FHitResult Bed;
	const bool bBedHit = StTerrainLakeContactTrace(World.Get(), DropXY, 2000.0, -2000.0,
		{ Pawn, Mode->GetLakeVolume() }, Bed);
	if (!TestTrue(TEXT("lake bed trace hits terrain after focus drain"), bBedHit)) { return false; }
	const double BedZ = Bed.ImpactPoint.Z;

	const FVector Start(DropXY.X, DropXY.Y, StTerrainLakeContactSurfaceZM * 100.0 + 250.0);
	const FCube Cube = StTerrainLakeContactSpawnCube(World.Get(), Start, FVector(0.f, 0.f, -100.f));
	const FCube Probe = StTerrainLakeContactSpawnCube(World.Get(),
		FVector(DropXY.X + 120.0, DropXY.Y, BedZ + 60.0), FVector::ZeroVector);
	if (!TestNotNull(TEXT("lake bed cube"), Cube.Actor)
		|| !TestNotNull(TEXT("lake bed probe cube"), Probe.Actor)) { return false; }
	AddInfo(FString::Printf(TEXT("LAKE-CONTACT StableBed: bedHit=%s component=%s ring=%d"),
		*Bed.GetActor()->GetName(), Bed.GetComponent() ? *Bed.GetComponent()->GetName() : TEXT("null"),
		static_cast<int32>(Terrain->GetChunkRings().FindRef(FIntPoint(0, -9)))));

	double MinZ = Start.Z;
	double FinalZ = Start.Z;
	for (int32 Frame = 0; Frame < 300; ++Frame)
	{
		StTerrainLakeContactStep(World.Get(), 1, 1.f / 60.f, true);
		FinalZ = Cube.Mesh->GetComponentLocation().Z;
		MinZ = FMath::Min(MinZ, FinalZ);
	}
	const FVector FinalVel = Cube.Mesh->GetPhysicsLinearVelocity();
	const double ProbeZ = Probe.Mesh->GetComponentLocation().Z;
	AddInfo(FString::Printf(TEXT("LAKE-CONTACT StableBed: bedZ=%.1f finalZ=%.1f minZ=%.1f vz=%.1f probeZ=%.1f rescue=%d"),
		BedZ, FinalZ, MinZ, FinalVel.Z, ProbeZ, Mode->GetRescueCount()));

	TestTrue(TEXT("bed trace is near the -600 cm lake bed"), BedZ >= -615.0 && BedZ <= -580.0);
	TestTrue(TEXT("body stays above void threshold -650 cm"), MinZ >= -650.0);
	TestTrue(TEXT("body rests on the bed (center +25 cm)"), FinalZ >= BedZ - 10.0 && FinalZ <= BedZ + 70.0);
	TestTrue(TEXT("vertical speed settles on bed"), FMath::Abs(FinalVel.Z) < 30.0);
	TestEqual(TEXT("no pawn rescue on settled lake body"), Mode->GetRescueCount(), 0);
	return true;
}

// C: every chunk whose component advertises collision must actually hit its
// real cooked terrain mesh, including while LOD rebuilds are still queued.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeContactFocusReadinessTest,
	"Game.Terrain.LakeContact.FocusCollisionReadiness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeContactFocusReadinessTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLakeContactTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLakeContactFocusReadiness"));
	AStTerrainLabGameMode* Mode = StTerrainLakeContactStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	// One production focus tick toward the lake: queue is intentionally partial.
	StTerrainLakeContactSetPawn(Pawn, FVector(0.0, -26000.0, 200.0));
	StTerrainLakeContactStep(World.Get(), 1, 0.26f, false);
	TestTrue(TEXT("focus transition queued rebuilds"), Terrain->NumPendingRebuilds() > 0);

	TArray<AActor*> Ignore = { Pawn, Mode->GetLakeVolume() };
	auto CountUnready = [&](int32& OutEnabled, int32& OutBad)
	{
		OutEnabled = 0;
		OutBad = 0;
		for (const TPair<FIntPoint, StTerrain::ELodRing>& Pair : Terrain->GetChunkRings())
		{
			if (Pair.Value != StTerrain::ELodRing::Near)
			{
				continue;
			}
			UProceduralMeshComponent* Comp = Terrain->GetChunkComponent(Pair.Key);
			if (!Comp || Comp->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
			{
				continue;
			}
			++OutEnabled;
			FHitResult Hit;
			if (!StTerrainLakeContactChunkHits(World.Get(), Terrain, Pair.Key, Ignore, Hit))
			{
				++OutBad;
			}
		}
	};
	int32 Enabled = 0;
	int32 Bad = 0;
	int32 MaxEnabledDuringTransition = 0;
	bool bBadSeenDuringTransition = false;
	int32 StepsDrained = 0;
	int32 StepsToAllNear = -1;
	const int32 NearAtStart = Terrain->NumByRing(StTerrain::ELodRing::Near);
	CountUnready(Enabled, Bad);
	MaxEnabledDuringTransition = FMath::Max(MaxEnabledDuringTransition, Enabled);
	bBadSeenDuringTransition = bBadSeenDuringTransition || Bad > 0;
	AddInfo(FString::Printf(TEXT("LAKE-CONTACT Readiness: pending=%d near=%d enabled=%d bad=%d collision=%d"),
		Terrain->NumPendingRebuilds(), Terrain->NumByRing(StTerrain::ELodRing::Near),
		Enabled, Bad, Terrain->NumCollisionChunks()));

	// After the queue drains every Near chunk must be ready and actually hit.
	for (int32 Guard = 0; Guard < 512 && Terrain->NumPendingRebuilds() > 0; ++Guard)
	{
		StTerrainLakeContactStep(World.Get(), 1, 0.26f, false);
		++StepsDrained;
		CountUnready(Enabled, Bad);
		MaxEnabledDuringTransition = FMath::Max(MaxEnabledDuringTransition, Enabled);
		bBadSeenDuringTransition = bBadSeenDuringTransition || Bad > 0;
		if (StepsToAllNear < 0 && Enabled >= NearAtStart)
		{
			StepsToAllNear = StepsDrained;
		}
	}
	AddInfo(FString::Printf(TEXT("LAKE-CONTACT Readiness drained: pending=%d near=%d enabled=%d bad=%d maxEnabledDuring=%d badSeenDuring=%d"),
		Terrain->NumPendingRebuilds(), Terrain->NumByRing(StTerrain::ELodRing::Near),
		Enabled, Bad, MaxEnabledDuringTransition, bBadSeenDuringTransition ? 1 : 0));
	AddInfo(FString::Printf(TEXT("LAKE-CONTACT Readiness interval: stepsToAllNear=%d simSeconds=%.2f near=%d"),
		StepsToAllNear, StepsToAllNear >= 0 ? StepsToAllNear * 0.26f : -1.0f, NearAtStart));
	TestFalse(TEXT("no collision-enabled Near chunk lacks cooked terrain collision during transition"),
		bBadSeenDuringTransition);
	TestTrue(TEXT("collision flags never exceed Near chunk count"),
		MaxEnabledDuringTransition <= Terrain->NumByRing(StTerrain::ELodRing::Near));
	TestEqual(TEXT("drained queue"), Terrain->NumPendingRebuilds(), 0);
	TestEqual(TEXT("all Near chunks collision enabled after drain"), Enabled,
		Terrain->NumByRing(StTerrain::ELodRing::Near));
	TestEqual(TEXT("all drained Near chunks trace-hit their real mesh"), Bad, 0);
	TestEqual(TEXT("collision count equals Near count after drain"), Terrain->NumCollisionChunks(),
		Terrain->NumByRing(StTerrain::ELodRing::Near));

	// LAKE-CONTACT-1A diagnostics: continuous focus streaming along the real
	// spawn->lake path. Measures Near-entry -> collision-ready delay, backlog,
	// any-moment budgets, pawn-foot trace support and drain after stopping.
	auto RunWalk = [&](const TCHAR* Label, float SpeedCmS, bool bLakeToSpawn, bool bAssertSupport)
	{
		const FVector Start(0.0, bLakeToSpawn ? -26000.0 : 0.0, 200.0);
		const FVector End(0.0, bLakeToSpawn ? 0.0 : -26000.0, 200.0);
		StTerrainLakeContactSetPawn(Pawn, Start);
		Terrain->UpdateFocus(Start);
		for (int32 Guard = 0; Guard < 1024 && Terrain->NumPendingRebuilds() > 0; ++Guard)
		{
			StTerrainLakeContactStep(World.Get(), 1, 0.26f, false);
		}
		const float Dt = 1.f / 30.f;
		const double StepCm = static_cast<double>(SpeedCmS) * Dt;
		const double DistanceCm = FVector::Dist2D(Start, End);
		const int32 TotalSteps = FMath::Max(FMath::CeilToInt(DistanceCm / StepCm), 1);
		TMap<FIntPoint, double> EnterTime;
		TSet<FIntPoint> ReadySeen;
		double MaxInterval = 0.0;
		int32 MaxPending = 0;
		int32 MaxCollision = 0;
		int32 MaxVerts = 0;
		int32 FootMisses = 0;
		double MaxTickMs = 0.0;
		const double T0 = FPlatformTime::Seconds();
		for (int32 StepIndex = 1; StepIndex <= TotalSteps; ++StepIndex)
		{
			const double Alpha = static_cast<double>(StepIndex) / static_cast<double>(TotalSteps);
			const FVector Pos = Start + (End - Start) * Alpha;
			StTerrainLakeContactSetPawn(Pawn, Pos);
			const double StepStart = FPlatformTime::Seconds();
			StTerrainLakeContactStep(World.Get(), 1, Dt, false);
			MaxTickMs = FMath::Max(MaxTickMs, (FPlatformTime::Seconds() - StepStart) * 1000.0);
			const double Now = StepIndex * Dt;
			for (const TPair<FIntPoint, StTerrain::ELodRing>& Pair : Terrain->GetChunkRings())
			{
				if (Pair.Value != StTerrain::ELodRing::Near)
				{
					continue;
				}
				UProceduralMeshComponent* Comp = Terrain->GetChunkComponent(Pair.Key);
				const bool bColliding = Comp && Comp->GetCollisionEnabled() != ECollisionEnabled::NoCollision;
				if (!EnterTime.Contains(Pair.Key))
				{
					EnterTime.Add(Pair.Key, Now);
				}
				if (bColliding && !ReadySeen.Contains(Pair.Key))
				{
					ReadySeen.Add(Pair.Key);
					MaxInterval = FMath::Max(MaxInterval, Now - EnterTime[Pair.Key]);
				}
			}
			FHitResult FootHit;
			if (!StTerrainLakeContactTrace(World.Get(), FVector2D(Pos.X, Pos.Y), 500.0, -2000.0,
				{ Pawn, Mode->GetLakeVolume() }, FootHit))
			{
				++FootMisses;
			}
			MaxPending = FMath::Max(MaxPending, Terrain->NumPendingRebuilds());
			MaxCollision = FMath::Max(MaxCollision, Terrain->NumCollisionChunks());
			MaxVerts = FMath::Max(MaxVerts, Terrain->GetTotalVerts());
		}
		const double WalkMs = (FPlatformTime::Seconds() - T0) * 1000.0;
		const int32 PendingAtStop = Terrain->NumPendingRebuilds();
		int32 DrainSteps = 0;
		const double DrainT0 = FPlatformTime::Seconds();
		for (int32 Guard = 0; Guard < 4096 && Terrain->NumPendingRebuilds() > 0; ++Guard)
		{
			StTerrainLakeContactStep(World.Get(), 1, Dt, false);
			++DrainSteps;
			MaxCollision = FMath::Max(MaxCollision, Terrain->NumCollisionChunks());
			MaxVerts = FMath::Max(MaxVerts, Terrain->GetTotalVerts());
		}
		const double DrainMs = (FPlatformTime::Seconds() - DrainT0) * 1000.0;
		AddInfo(FString::Printf(TEXT("LAKE-CONTACT Walk %s: speed=%.0f steps=%d simS=%.1f pendingMax=%d pendingAtStop=%d drainSteps=%d drainMs=%.1f maxNearReadyDelay=%.2fs collisionMax=%d vertsMax=%d footMisses=%d walkWallMs=%.1f maxTickMs=%.2f"),
			Label, SpeedCmS, TotalSteps, TotalSteps * Dt, MaxPending, PendingAtStop, DrainSteps,
			DrainMs, MaxInterval, MaxCollision, MaxVerts, FootMisses, WalkMs, MaxTickMs));
		TestEqual(FString::Printf(TEXT("%s queue drains after stopping"), Label), Terrain->NumPendingRebuilds(), 0);
		TestTrue(FString::Printf(TEXT("%s collision <= 40"), Label), MaxCollision <= StTerrainLakeContactMaxCollision);
		TestTrue(FString::Printf(TEXT("%s verts <= 45000"), Label), MaxVerts <= StTerrainLakeContactMaxVerts);
		int32 OutsideSupport = 0;
		for (const FIntPoint& Coord : Terrain->GetSupportChunkCoords())
		{
			if (Terrain->GetChunkRings().FindRef(Coord) != StTerrain::ELodRing::Near)
			{
				++OutsideSupport;
			}
		}
		int32 NearWithoutOwner = 0;
		for (const TPair<FIntPoint, StTerrain::ELodRing>& Pair : Terrain->GetChunkRings())
		{
			if (Pair.Value != StTerrain::ELodRing::Near)
			{
				continue;
			}
			UProceduralMeshComponent* VisualComp = Terrain->GetChunkComponent(Pair.Key);
			const bool bVisualCollides = VisualComp
				&& VisualComp->GetCollisionEnabled() != ECollisionEnabled::NoCollision;
			const bool bSupportOwns = Terrain->GetSupportComponent(Pair.Key) != nullptr;
			if (!bVisualCollides && !bSupportOwns)
			{
				++NearWithoutOwner;
			}
		}
		TestEqual(FString::Printf(TEXT("%s collision == Near + outside physical support after drain"), Label),
			Terrain->NumCollisionChunks(),
			Terrain->NumByRing(StTerrain::ELodRing::Near) + OutsideSupport);
		TestEqual(FString::Printf(TEXT("%s every Near chunk has a collision owner"), Label),
			NearWithoutOwner, 0);
		if (bAssertSupport)
		{
			TestEqual(FString::Printf(TEXT("%s pawn XY trace supported every step"), Label), FootMisses, 0);
		}
	};
	RunWalk(TEXT("walk600toLake"), 600.f, false, true);
	RunWalk(TEXT("return600toSpawn"), 600.f, true, true);
	RunWalk(TEXT("sprint1500toLake"), 1500.f, false, false);
	return true;
}

// D: an existing supported chunk keeps its collision until the queued rebuild
// actually replaces it; the resting body does not drop during focus handoff.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeContactExistingSupportTest,
	"Game.Terrain.LakeContact.ExistingSupportContinuity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeContactExistingSupportTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLakeContactTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLakeContactExistingSupport"));
	AStTerrainLabGameMode* Mode = StTerrainLakeContactStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	// Chunk (2,2) is Near at focus (0,0); use its geometric interior.
	const FIntPoint SupportCoord(2, 2);
	UProceduralMeshComponent* Support = Terrain->GetChunkComponent(SupportCoord);
	if (!TestNotNull(TEXT("support chunk component"), Support)) { return false; }
	TestTrue(TEXT("support chunk starts Near with collision"),
		Terrain->GetChunkRings().FindRef(SupportCoord) == StTerrain::ELodRing::Near
		&& Support->GetCollisionEnabled() != ECollisionEnabled::NoCollision);
	const FVector Origin = Support->GetComponentLocation();
	const FVector2D DropXY(Origin.X + 1600.0, Origin.Y + 1600.0);
	FHitResult Ground;
	if (!TestTrue(TEXT("support ground trace hits"),
		StTerrainLakeContactTrace(World.Get(), DropXY, 50000.0, -50000.0, { Pawn }, Ground)))
	{
		return false;
	}
	const double GroundZ = Ground.ImpactPoint.Z;
	const FCube Cube = StTerrainLakeContactSpawnCube(World.Get(),
		FVector(DropXY.X, DropXY.Y, GroundZ + 50.0), FVector::ZeroVector);
	if (!TestNotNull(TEXT("support cube"), Cube.Actor)) { return false; }
	StTerrainLakeContactStep(World.Get(), 30, 1.f / 30.f, true);
	const double SettledZ = Cube.Mesh->GetComponentLocation().Z;
	TestTrue(TEXT("cube settled on support chunk"), SettledZ > GroundZ - 30.0);

	// Jump focus far away: the support chunk becomes Far and is queued, but the
	// first call must not strip its still-current collision before replacement.
	StTerrainLakeContactSetPawn(Pawn, FVector(0.0, -26000.0, 200.0));
	const int32 StepRebuilt = Terrain->UpdateFocus(FVector(0.0, -26000.0, 200.0));
	const StTerrain::ELodRing NewRing = Terrain->GetChunkRings().FindRef(SupportCoord);
	const FProcMeshSection* Section = Support->GetProcMeshSection(0);
	const int32 SectionVerts = Section ? Section->ProcVertexBuffer.Num() : 0;
	const bool bStillOldNearMesh = SectionVerts == 17 * 17;
	const bool bCollisionBefore = Support->GetCollisionEnabled() != ECollisionEnabled::NoCollision;
	AddInfo(FString::Printf(TEXT("LAKE-CONTACT Continuity: rebuiltThisCall=%d pending=%d ring=%d sectionVerts=%d enabled=%d settledZ=%.1f"),
		StepRebuilt, Terrain->NumPendingRebuilds(), static_cast<int32>(NewRing), SectionVerts,
		bCollisionBefore ? 1 : 0, SettledZ));
	TestTrue(TEXT("support chunk left Near"), NewRing != StTerrain::ELodRing::Near);
	if (bStillOldNearMesh)
	{
		TestTrue(TEXT("pending chunk keeps existing collision until rebuilt"), bCollisionBefore);
		StTerrainLakeContactStep(World.Get(), 1, 1.f / 30.f, true);
		const double AfterZ = Cube.Mesh->GetComponentLocation().Z;
		AddInfo(FString::Printf(TEXT("LAKE-CONTACT Continuity after one physics step: Z=%.1f settledZ=%.1f"),
			AfterZ, SettledZ));
		TestTrue(TEXT("resting body stays supported while its old chunk rebuild is queued"),
			AfterZ >= SettledZ - 20.0);
	}

	// Drain and verify the old support is released after its replacement and
	// the budget/readiness invariants still hold.
	for (int32 Guard = 0; Guard < 512 && Terrain->NumPendingRebuilds() > 0; ++Guard)
	{
		Terrain->UpdateFocus(FVector(0.0, -26000.0, 200.0));
	}
	TestEqual(TEXT("queue drained after continuity test"), Terrain->NumPendingRebuilds(), 0);

	// TERRAIN-SUPPORT-1 A1: the original terrain collider identity is preserved
	// untouched as a hidden physical support collider; visual LOD is published on
	// an independent collisionless component.
	UProceduralMeshComponent* const Visual = Terrain->GetChunkComponent(SupportCoord);
	TestTrue(TEXT("original collider identity preserved as physical support"),
		Terrain->GetSupportComponent(SupportCoord) == Support
		&& Support->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics);
	TestTrue(TEXT("visual component published independently and collisionless"),
		Visual != nullptr && Visual != Support
		&& Visual->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
	int32 OutsideSupport = 0;
	for (const FIntPoint& Coord : Terrain->GetSupportChunkCoords())
	{
		if (Terrain->GetChunkRings().FindRef(Coord) != StTerrain::ELodRing::Near)
		{
			++OutsideSupport;
		}
	}
	TestEqual(TEXT("collision count equals Near plus outside-Near physical support"),
		Terrain->NumCollisionChunks(),
		Terrain->NumByRing(StTerrain::ELodRing::Near) + OutsideSupport);

	// TERRAIN-SUPPORT-1 continuity diagnostic: the held collider keeps the ground
	// traceable and the woken body supported after visual LOD moved to Far.
	FHitResult AfterReleaseGround;
	const bool bGroundAfterRelease = StTerrainLakeContactTrace(World.Get(), DropXY, 500.0, -2000.0,
		{ Pawn, Mode->GetLakeVolume(), Cube.Actor }, AfterReleaseGround);
	FString GroundInfo = TEXT("none");
	if (bGroundAfterRelease)
	{
		GroundInfo = FString::Printf(TEXT("%.1f@%s"), AfterReleaseGround.ImpactPoint.Z,
			AfterReleaseGround.GetComponent() ? *AfterReleaseGround.GetComponent()->GetName() : TEXT("null"));
	}
	const double BeforeWakeZ = Cube.Mesh->GetComponentLocation().Z;
	Cube.Mesh->SetPhysicsLinearVelocity(FVector(0.f, 0.f, 50.f));
	StTerrainLakeContactStep(World.Get(), 60, 1.f / 30.f, true);
	const double AfterWakeZ = Cube.Mesh->GetComponentLocation().Z;
	AddInfo(FString::Printf(TEXT("LAKE-CONTACT AfterNearRelease: groundTrace=%d ground=%s cubeBeforeWakeZ=%.1f cubeAfterWake60Z=%.1f"),
		bGroundAfterRelease ? 1 : 0, *GroundInfo, BeforeWakeZ, AfterWakeZ));
	TestTrue(TEXT("held collider keeps ground traceable under resting body"),
		bGroundAfterRelease && AfterReleaseGround.ImpactPoint.Z >= GroundZ - 30.0
		&& AfterReleaseGround.ImpactPoint.Z <= GroundZ + 30.0);
	TestTrue(TEXT("woken body remains supported after Far visual publication"),
		AfterWakeZ >= GroundZ - 20.0 && AfterWakeZ <= GroundZ + 120.0);
	return true;
}

// E: liquid volume stays QueryOnly/overlap; a falling body passes its surface
// and is stopped only by the real lake bed underneath.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeContactLiquidNonBlockingTest,
	"Game.Terrain.LakeContact.LiquidSurfaceNonBlocking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeContactLiquidNonBlockingTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLakeContactTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLakeContactLiquidNonBlocking"));
	AStTerrainLabGameMode* Mode = StTerrainLakeContactStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	AStTerrainLakeVolume* Lake = Mode->GetLakeVolume();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("lake"), Lake)
		|| !TestNotNull(TEXT("pawn"), Pawn)) { return false; }
	UStaticMeshComponent* Collider = Lake->GetWaterCollider();
	if (!TestNotNull(TEXT("lake collider"), Collider)) { return false; }

	TestEqual(TEXT("liquid lake collider is QueryOnly"), Collider->GetCollisionEnabled(),
		ECollisionEnabled::QueryOnly);
	TestTrue(TEXT("liquid does not block PhysicsBody channel"),
		Collider->GetCollisionResponseToChannel(ECC_PhysicsBody) != ECR_Block);

	const FVector LakeFocus(0.0, -26000.0, 200.0);
	StTerrainLakeContactSetPawn(Pawn, LakeFocus);
	StTerrainLakeContactDrainFocus(World.Get(), Terrain);

	const FVector2D DropXY(500.0, -26000.0);
	FHitResult SurfaceProbe;
	const bool bSurfaceBlocked = StTerrainLakeContactTrace(World.Get(), DropXY, 2000.0, -2000.0,
		{ Pawn }, SurfaceProbe);
	AddInfo(FString::Printf(TEXT("LAKE-CONTACT Liquid: collider=%d responsePhysics=%d visibilityTraceHit=%d hitZ=%.1f"),
		static_cast<int32>(Collider->GetCollisionEnabled()),
		static_cast<int32>(Collider->GetCollisionResponseToChannel(ECC_PhysicsBody)),
		bSurfaceBlocked ? 1 : 0, bSurfaceBlocked ? SurfaceProbe.ImpactPoint.Z : 0.0));

	const FCube Cube = StTerrainLakeContactSpawnCube(World.Get(),
		FVector(DropXY.X, DropXY.Y, StTerrainLakeContactSurfaceZM * 100.0 + 250.0),
		FVector(0.f, 0.f, -100.f));
	if (!TestNotNull(TEXT("liquid test cube"), Cube.Actor)) { return false; }
	double MinZ = Cube.Mesh->GetComponentLocation().Z;
	for (int32 Frame = 0; Frame < 300; ++Frame)
	{
		StTerrainLakeContactStep(World.Get(), 1, 1.f / 60.f, true);
		MinZ = FMath::Min(MinZ, Cube.Mesh->GetComponentLocation().Z);
	}
	const double FinalZ = Cube.Mesh->GetComponentLocation().Z;
	AddInfo(FString::Printf(TEXT("LAKE-CONTACT Liquid: finalZ=%.1f minZ=%.1f (surface 0, bed -600)"),
		FinalZ, MinZ));
	TestTrue(TEXT("body passes through liquid surface"), FinalZ < -500.0);
	TestTrue(TEXT("body rests near bed, not at liquid surface"), FinalZ >= -620.0 && FinalZ <= -520.0);
	return true;
}

// F: any-moment collision/vertex budget across focus moves, with every enabled
// chunk actually trace-ready after drain.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeContactTerrainBudgetTest,
	"Game.Terrain.LakeContact.TerrainBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeContactTerrainBudgetTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainLakeContactTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainLakeContactTerrainBudget"));
	AStTerrainLabGameMode* Mode = StTerrainLakeContactStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	const FVector Foci[5] = {
		FVector(0.0, 0.0, 200.0),
		FVector(0.0, -26000.0, 200.0),
		FVector(23000.0, 20000.0, 200.0),
		FVector(-17000.0, -23000.0, 200.0),
		FVector(50000.0, 0.0, 200.0)};
	int32 MaxCollision = 0;
	int32 MaxVerts = 0;
	bool bAnyMomentOver = false;
	for (const FVector& Focus : Foci)
	{
		StTerrainLakeContactSetPawn(Pawn, Focus);
		for (int32 Guard = 0; Guard < 512; ++Guard)
		{
			const int32 Step = Terrain->UpdateFocus(Focus);
			MaxCollision = FMath::Max(MaxCollision, Terrain->NumCollisionChunks());
			MaxVerts = FMath::Max(MaxVerts, Terrain->GetTotalVerts());
			if (Terrain->NumCollisionChunks() > StTerrainLakeContactMaxCollision
				|| Terrain->GetTotalVerts() > StTerrainLakeContactMaxVerts)
			{
				bAnyMomentOver = true;
			}
			if (Step == 0 && Terrain->NumPendingRebuilds() == 0)
			{
				break;
			}
		}
		TestEqual(TEXT("focus drained"), Terrain->NumPendingRebuilds(), 0);
		TestEqual(TEXT("collision chunks == Near chunks after drain"),
			Terrain->NumCollisionChunks(), Terrain->NumByRing(StTerrain::ELodRing::Near));
	}
	AddInfo(FString::Printf(TEXT("LAKE-CONTACT Budget: maxCollision=%d maxVerts=%d totalRebuilds=%d maxRebuildMs=%.3f over=%d"),
		MaxCollision, MaxVerts, Terrain->GetTotalFocusRebuilds(), Terrain->GetMaxFocusRebuildMs(),
		bAnyMomentOver ? 1 : 0));
	TestFalse(TEXT("collision <= 40 and verts <= 45000 at every focus step"), bAnyMomentOver);
	TestTrue(TEXT("measured max collision within 40"), MaxCollision <= StTerrainLakeContactMaxCollision);
	TestTrue(TEXT("measured max verts within 45000"), MaxVerts <= StTerrainLakeContactMaxVerts);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
