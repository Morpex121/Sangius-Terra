// TERRAIN-SUPPORT-1: representation-independent physical support residency.
// Independent behavioral checks A-H: active/dormant body outside Near, wake,
// cross-chunk movement, multiple bodies, release, budgets and deterministic
// replay. Oracles use real body trajectories and terrain traces, not bookkeeping.
// Unity discipline: StTerrainSupport prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CollisionQueryParams.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "ProceduralMeshComponent.h"
#include "Terrain/StTerrainLabGameMode.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Terrain/StTerrainLod.h"
#include "Terrain/StTerrainWorld.h"

namespace StTerrainSupportTest
{
	constexpr int32 StTerrainSupportMaxCollision = 40;
	constexpr int32 StTerrainSupportMaxVerts = 45000;
	constexpr double StTerrainSupportChunkCm = 3200.0;

	struct FStTerrainSupportBody
	{
		AActor* Actor = nullptr;
		UStaticMeshComponent* Mesh = nullptr;
	};

	AStTerrainLabGameMode* StTerrainSupportStartLab(UWorld* World)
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

	void StTerrainSupportStep(UWorld* World, int32 Ticks, float Dt, bool bStepPhysics)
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

	void StTerrainSupportDrainFocus(UWorld* World, AStTerrainWorld* Terrain,
		APawn* Pawn, const FVector& Focus)
	{
		if (Pawn)
		{
			Pawn->SetActorLocation(Focus, false, nullptr, ETeleportType::TeleportPhysics);
		}
		for (int32 Guard = 0; Guard < 2048 && Terrain; ++Guard)
		{
			const int32 Step = Terrain->UpdateFocus(Focus);
			if (Step == 0 && Terrain->NumPendingRebuilds() == 0)
			{
				break;
			}
		}
	}

	FStTerrainSupportBody StTerrainSupportSpawnCube(UWorld* World, const FVector& Location,
		const FVector& Velocity)
	{
		FStTerrainSupportBody Out;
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

	bool StTerrainSupportTrace(UWorld* World, const FVector2D& XY, float StartZ, float EndZ,
		const TArray<AActor*>& Ignore, FHitResult& OutHit)
	{
		if (!World)
		{
			return false;
		}
		FCollisionQueryParams Params(FName(TEXT("StTerrainSupportProbe")), false);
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

	double StTerrainSupportGroundZ(UWorld* World, const FVector2D& XY,
		const TArray<AActor*>& Ignore, FHitResult* OutHit = nullptr)
	{
		FHitResult Hit;
		const bool bHit = StTerrainSupportTrace(World, XY, 50000.0, -50000.0, Ignore, Hit);
		if (OutHit)
		{
			*OutHit = Hit;
		}
		return bHit ? Hit.ImpactPoint.Z : -100000.0;
	}

	FIntPoint StTerrainSupportChunkOf(const AStTerrainWorld* Terrain, const FVector& WorldLoc)
	{
		if (!Terrain)
		{
			return FIntPoint(0, 0);
		}
		const FVector Local = Terrain->GetActorTransform().InverseTransformPosition(WorldLoc);
		return FIntPoint(
			Terrain->CenterChunk.X + FMath::FloorToInt(Local.X / StTerrainSupportChunkCm),
			Terrain->CenterChunk.Y + FMath::FloorToInt(Local.Y / StTerrainSupportChunkCm));
	}

	FString StTerrainSupportCoordsString(const TArray<FIntPoint>& Coords)
	{
		TArray<FIntPoint> Sorted = Coords;
		Sorted.Sort([](const FIntPoint& A, const FIntPoint& B)
		{
			return A.X != B.X ? A.X < B.X : A.Y < B.Y;
		});
		FString Out;
		for (const FIntPoint& C : Sorted)
		{
			Out += FString::Printf(TEXT("(%d,%d)"), C.X, C.Y);
		}
		return Out;
	}

	uint64 StTerrainSupportFold(const AStTerrainWorld& Terrain)
	{
		TArray<FIntPoint> Coords;
		Terrain.GetChunkRings().GetKeys(Coords);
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
			const uint64 ChunkHash = Terrain.GetChunkHash(Coord);
			Feed(Hash, &ChunkHash, sizeof(uint64));
		}
		return Hash;
	}

	bool StTerrainSupportSettledBody(UWorld* World, const FVector2D& XY,
		const TArray<AActor*>& Ignore, FStTerrainSupportBody& OutBody,
		double& OutGroundZ, double& OutSettledZ)
	{
		OutGroundZ = StTerrainSupportGroundZ(World, XY, Ignore);
		if (OutGroundZ < -90000.0)
		{
			return false;
		}
		OutBody = StTerrainSupportSpawnCube(World, FVector(XY.X, XY.Y, OutGroundZ + 50.0),
			FVector::ZeroVector);
		if (!OutBody.Actor || !OutBody.Mesh)
		{
			return false;
		}
		StTerrainSupportStep(World, 60, 1.f / 30.f, true);
		OutSettledZ = OutBody.Mesh->GetComponentLocation().Z;
		return true;
	}
}

// A: ActiveBodyOutsideNear. A simulated body stays physically supported when
// the player focus moves far away.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainSupportActiveBodyTest,
	"Game.Terrain.Support.ActiveBodyOutsideNear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainSupportActiveBodyTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainSupportTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainSupportActive"));
	AStTerrainLabGameMode* Mode = StTerrainSupportStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	const TArray<AActor*> Ignore = { Pawn, Mode->GetLakeVolume() };
	FStTerrainSupportBody Body;
	double GroundZ = 0.0;
	double SettledZ = 0.0;
	if (!TestTrue(TEXT("dry body settles"), StTerrainSupportSettledBody(
		World.Get(), FVector2D(900.0, 900.0), Ignore, Body, GroundZ, SettledZ)))
	{
		return false;
	}
	TestTrue(TEXT("body settled near ground+25"), FMath::Abs(SettledZ - (GroundZ + 25.0)) < 15.0);

	Body.Mesh->WakeRigidBody();
	Body.Mesh->SetPhysicsLinearVelocity(FVector(150.f, 0.f, 0.f));
	const FVector LakeFocus(0.0, -26000.0, 200.0);
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, LakeFocus);

	double MinZ = Body.Mesh->GetComponentLocation().Z;
	double FinalZ = MinZ;
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		StTerrainSupportStep(World.Get(), 1, 1.f / 30.f, true);
		const double Z = Body.Mesh->GetComponentLocation().Z;
		MinZ = FMath::Min(MinZ, Z);
		FinalZ = Z;
	}
	const FVector FinalLoc = Body.Mesh->GetComponentLocation();
	FHitResult GroundHit;
	TArray<AActor*> IgnoreWithBody = Ignore;
	IgnoreWithBody.Add(Body.Actor);
	const bool bGroundHit = StTerrainSupportTrace(World.Get(), FVector2D(FinalLoc.X, FinalLoc.Y),
		500.0, -2000.0, IgnoreWithBody, GroundHit);
	AddInfo(FString::Printf(TEXT("SUPPORT ActiveOutsideNear: groundZ=%.1f settledZ=%.1f minZ=%.1f finalZ=%.1f groundHit=%d groundHitZ=%.1f support=%d required=%d totalColl=%d visualDist=%d"),
		GroundZ, SettledZ, MinZ, FinalZ, bGroundHit ? 1 : 0,
		bGroundHit ? GroundHit.ImpactPoint.Z : -99999.0,
		Terrain->NumSupportChunks(), Terrain->NumPhysicallyRequiredSupportChunks(),
		Terrain->NumTotalCollisionChunks(), Terrain->NumCollisionChunks()));

	TestTrue(TEXT("active body never falls through terrain after focus left"),
		MinZ >= GroundZ - 30.0);
	TestTrue(TEXT("active body remains at ground contact after focus left"),
		FinalZ >= GroundZ - 20.0 && FinalZ <= GroundZ + 120.0 && FMath::Abs(FinalZ - SettledZ) < 60.0);
	TestTrue(TEXT("real terrain support exists under active body"),
		bGroundHit && GroundHit.ImpactPoint.Z >= GroundZ - 30.0 && GroundHit.ImpactPoint.Z <= GroundZ + 30.0);
	TestTrue(TEXT("support residency owns the active body chunk"),
		Terrain->NumSupportChunks() >= 1 && Terrain->NumPhysicallyRequiredSupportChunks() >= 1);
	return true;
}

// B: SleepingBodyOutsideNear. A dormant body keeps position, sleep state and
// support surface after visual LOD moves away.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainSupportSleepingBodyTest,
	"Game.Terrain.Support.SleepingBodyOutsideNear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainSupportSleepingBodyTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainSupportTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainSupportSleeping"));
	AStTerrainLabGameMode* Mode = StTerrainSupportStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	const TArray<AActor*> Ignore = { Pawn, Mode->GetLakeVolume() };
	FStTerrainSupportBody Body;
	double GroundZ = 0.0;
	double SettledZ = 0.0;
	if (!TestTrue(TEXT("dormant body setup settles"), StTerrainSupportSettledBody(
		World.Get(), FVector2D(900.0, 900.0), Ignore, Body, GroundZ, SettledZ)))
	{
		return false;
	}
	Body.Mesh->PutRigidBodyToSleep();
	const bool bSleepBefore = !Body.Mesh->RigidBodyIsAwake();
	const FVector BeforeLoc = Body.Mesh->GetComponentLocation();
	const FVector LakeFocus(0.0, -26000.0, 200.0);
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, LakeFocus);

	bool bAwakeSeen = false;
	double MaxSpeed = 0.0;
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		StTerrainSupportStep(World.Get(), 1, 1.f / 30.f, true);
		bAwakeSeen = bAwakeSeen || Body.Mesh->RigidBodyIsAwake();
		MaxSpeed = FMath::Max(MaxSpeed, Body.Mesh->GetPhysicsLinearVelocity().Size());
	}
	const FVector AfterLoc = Body.Mesh->GetComponentLocation();
	const bool bSleepAfter = !Body.Mesh->RigidBodyIsAwake();
	FHitResult GroundHit;
	TArray<AActor*> IgnoreWithBody = Ignore;
	IgnoreWithBody.Add(Body.Actor);
	const bool bGroundHit = StTerrainSupportTrace(World.Get(), FVector2D(AfterLoc.X, AfterLoc.Y),
		500.0, -2000.0, IgnoreWithBody, GroundHit);
	AddInfo(FString::Printf(TEXT("SUPPORT SleepingOutsideNear: sleepBefore=%d sleepAfter=%d awakeSeen=%d maxSpeed=%.1f settledZ=%.1f finalZ=%.1f dz=%.2f xyDrift=%.2f groundHit=%d groundHitZ=%.1f support=%d required=%d creates=%d totalColl=%d"),
		bSleepBefore ? 1 : 0, bSleepAfter ? 1 : 0, bAwakeSeen ? 1 : 0, MaxSpeed,
		SettledZ, AfterLoc.Z, AfterLoc.Z - BeforeLoc.Z,
		FVector::Dist2D(BeforeLoc, AfterLoc), bGroundHit ? 1 : 0,
		bGroundHit ? GroundHit.ImpactPoint.Z : -99999.0,
		Terrain->NumSupportChunks(), Terrain->NumPhysicallyRequiredSupportChunks(),
		Terrain->GetTotalSupportCreates(), Terrain->NumTotalCollisionChunks()));

	TestTrue(TEXT("body is dormant before focus moves away"), bSleepBefore);
	TestTrue(TEXT("dormant body keeps vertical position"), FMath::Abs(AfterLoc.Z - BeforeLoc.Z) <= 2.0);
	TestTrue(TEXT("dormant body keeps XY position"), FVector::Dist2D(BeforeLoc, AfterLoc) <= 2.0);
	TestTrue(TEXT("collision release does not wake dormant body"), !bAwakeSeen && bSleepAfter && MaxSpeed < 1.0);
	TestTrue(TEXT("support is present under dormant body outside Near"),
		bGroundHit && GroundHit.ImpactPoint.Z >= GroundZ - 30.0 && GroundHit.ImpactPoint.Z <= GroundZ + 30.0);
	TestTrue(TEXT("dormant body has support residency"),
		Terrain->NumSupportChunks() >= 1 && Terrain->NumPhysicallyRequiredSupportChunks() >= 1);
	return true;
}

// C: WakeWithSupport. Waking a dormant body outside Near preserves the wake
// impulse and catches the body on real terrain, including a second wake cycle.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainSupportWakeTest,
	"Game.Terrain.Support.WakeWithSupport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainSupportWakeTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainSupportTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainSupportWake"));
	AStTerrainLabGameMode* Mode = StTerrainSupportStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	const TArray<AActor*> Ignore = { Pawn, Mode->GetLakeVolume() };
	FStTerrainSupportBody Body;
	double GroundZ = 0.0;
	double SettledZ = 0.0;
	if (!TestTrue(TEXT("wake body setup settles"), StTerrainSupportSettledBody(
		World.Get(), FVector2D(900.0, 900.0), Ignore, Body, GroundZ, SettledZ)))
	{
		return false;
	}
	Body.Mesh->PutRigidBodyToSleep();
	const FVector LakeFocus(0.0, -26000.0, 200.0);
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, LakeFocus);
	StTerrainSupportStep(World.Get(), 30, 1.f / 30.f, true);
	const FVector BeforeKick = Body.Mesh->GetComponentLocation();
	const bool bDormantBeforeWake = !Body.Mesh->RigidBodyIsAwake();

	Body.Mesh->SetPhysicsLinearVelocity(FVector(300.f, 0.f, 260.f));
	double MinZ = Body.Mesh->GetComponentLocation().Z;
	double MaxZ = MinZ;
	for (int32 Frame = 0; Frame < 90; ++Frame)
	{
		StTerrainSupportStep(World.Get(), 1, 1.f / 30.f, true);
		const double Z = Body.Mesh->GetComponentLocation().Z;
		MinZ = FMath::Min(MinZ, Z);
		MaxZ = FMath::Max(MaxZ, Z);
	}
	const FVector AfterKick = Body.Mesh->GetComponentLocation();
	const double FirstHop = MaxZ - BeforeKick.Z;
	const double FirstDisplacement = FVector::Dist2D(BeforeKick, AfterKick);
	FHitResult GroundAfterKick;
	TArray<AActor*> IgnoreWithBody = Ignore;
	IgnoreWithBody.Add(Body.Actor);
	const bool bGroundAfterKick = StTerrainSupportTrace(World.Get(), FVector2D(AfterKick.X, AfterKick.Y),
		500.0, -2000.0, IgnoreWithBody, GroundAfterKick);

	Body.Mesh->PutRigidBodyToSleep();
	const FVector BeforeSecond = Body.Mesh->GetComponentLocation();
	Body.Mesh->SetPhysicsLinearVelocity(FVector(-260.f, 0.f, 240.f));
	double MinZ2 = BeforeSecond.Z;
	double MaxZ2 = MinZ2;
	for (int32 Frame = 0; Frame < 90; ++Frame)
	{
		StTerrainSupportStep(World.Get(), 1, 1.f / 30.f, true);
		const double Z = Body.Mesh->GetComponentLocation().Z;
		MinZ2 = FMath::Min(MinZ2, Z);
		MaxZ2 = FMath::Max(MaxZ2, Z);
	}
	const FVector AfterSecond = Body.Mesh->GetComponentLocation();
	FHitResult GroundAfterSecond;
	const bool bGroundAfterSecond = StTerrainSupportTrace(World.Get(), FVector2D(AfterSecond.X, AfterSecond.Y),
		500.0, -2000.0, IgnoreWithBody, GroundAfterSecond);
	AddInfo(FString::Printf(TEXT("SUPPORT WakeWithSupport: dormantBefore=%d kick1Z=(%.1f..%.1f) final1=(%.1f,%.1f,%.1f) hop1=%.1f disp1=%.1f ground1=%d kick2Z=(%.1f..%.1f) final2=(%.1f,%.1f,%.1f) ground2=%d support=%d"),
		bDormantBeforeWake ? 1 : 0, MinZ, MaxZ, AfterKick.X, AfterKick.Y, AfterKick.Z,
		FirstHop, FirstDisplacement, bGroundAfterKick ? 1 : 0,
		MinZ2, MaxZ2, AfterSecond.X, AfterSecond.Y, AfterSecond.Z,
		bGroundAfterSecond ? 1 : 0, Terrain->NumSupportChunks()));

	TestTrue(TEXT("body dormant before external wake"), bDormantBeforeWake);
	TestTrue(TEXT("first wake impulse not lost (upward hop)"), FirstHop > 5.0);
	TestTrue(TEXT("first wake moves body (impulse preserved)"), FirstDisplacement > 10.0);
	TestTrue(TEXT("first wake never drops through terrain"), MinZ >= GroundZ - 30.0);
	TestTrue(TEXT("first wake remains supported on terrain"),
		AfterKick.Z >= GroundZ - 20.0 && AfterKick.Z <= GroundZ + 120.0 && bGroundAfterKick);
	TestTrue(TEXT("second wake hop preserved"), MaxZ2 - BeforeSecond.Z > 4.0);
	TestTrue(TEXT("second wake never drops through terrain"), MinZ2 >= GroundZ - 30.0);
	TestTrue(TEXT("second wake remains supported on terrain"),
		AfterSecond.Z >= GroundZ - 20.0 && AfterSecond.Z <= GroundZ + 120.0 && bGroundAfterSecond);
	TestTrue(TEXT("wake support residency active"), Terrain->NumSupportChunks() >= 1);
	return true;
}

// D: CrossChunkSupport. A body moving across a 32 m chunk boundary outside
// Near needs support on both chunks and never falls through the seam.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainSupportCrossChunkTest,
	"Game.Terrain.Support.CrossChunkSupport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainSupportCrossChunkTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainSupportTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainSupportCrossChunk"));
	AStTerrainLabGameMode* Mode = StTerrainSupportStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	const TArray<AActor*> Ignore = { Pawn, Mode->GetLakeVolume() };
	const FVector2D StartXY(2900.0, 1600.0);
	FStTerrainSupportBody Body;
	double GroundZ = 0.0;
	double SettledZ = 0.0;
	if (!TestTrue(TEXT("cross-chunk body setup settles"), StTerrainSupportSettledBody(
		World.Get(), StartXY, Ignore, Body, GroundZ, SettledZ)))
	{
		return false;
	}
	const FIntPoint StartChunk = StTerrainSupportChunkOf(Terrain, Body.Mesh->GetComponentLocation());
	const FIntPoint NextChunk(StartChunk.X + 1, StartChunk.Y);
	const FVector LakeFocus(0.0, -26000.0, 200.0);
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, LakeFocus);
	const bool bStartProxyBeforeMove = Terrain->GetSupportComponent(StartChunk) != nullptr;

	Body.Mesh->WakeRigidBody();
	Body.Mesh->SetPhysicsLinearVelocity(FVector(1200.f, 0.f, 0.f));
	double MinZ = Body.Mesh->GetComponentLocation().Z;
	double MaxX = Body.Mesh->GetComponentLocation().X;
	bool bSawNextProxy = false;
	bool bSawCrossed = false;
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		StTerrainSupportStep(World.Get(), 1, 1.f / 30.f, true);
		const FVector Loc = Body.Mesh->GetComponentLocation();
		MinZ = FMath::Min(MinZ, Loc.Z);
		MaxX = FMath::Max(MaxX, Loc.X);
		bSawCrossed = bSawCrossed || (Loc.X >= 3200.0);
		bSawNextProxy = bSawNextProxy || (Terrain->GetSupportComponent(NextChunk) != nullptr);
	}
	const FVector FinalLoc = Body.Mesh->GetComponentLocation();
	FHitResult GroundHit;
	TArray<AActor*> IgnoreWithBody = Ignore;
	IgnoreWithBody.Add(Body.Actor);
	const bool bGroundHit = StTerrainSupportTrace(World.Get(), FVector2D(FinalLoc.X, FinalLoc.Y),
		500.0, -2000.0, IgnoreWithBody, GroundHit);
	AddInfo(FString::Printf(TEXT("SUPPORT CrossChunk: chunk=(%d,%d)->(%d,%d) startProxy=%d sawNextProxy=%d crossed=%d minZ=%.1f maxX=%.1f final=(%.1f,%.1f,%.1f) groundHit=%d groundZ=%.1f support=%d required=%d"),
		StartChunk.X, StartChunk.Y, NextChunk.X, NextChunk.Y,
		bStartProxyBeforeMove ? 1 : 0, bSawNextProxy ? 1 : 0, bSawCrossed ? 1 : 0,
		MinZ, MaxX, FinalLoc.X, FinalLoc.Y, FinalLoc.Z,
		bGroundHit ? 1 : 0, bGroundHit ? GroundHit.ImpactPoint.Z : -99999.0,
		Terrain->NumSupportChunks(), Terrain->NumPhysicallyRequiredSupportChunks()));

	TestTrue(TEXT("body crosses chunk boundary"), bSawCrossed && MaxX >= 3300.0);
	TestTrue(TEXT("support proxy existed on starting chunk"), bStartProxyBeforeMove);
	TestTrue(TEXT("next chunk support appears before/at crossing"), bSawNextProxy);
	TestTrue(TEXT("cross-chunk body never falls through seam"), MinZ >= GroundZ - 30.0);
	TestTrue(TEXT("cross-chunk body remains supported after crossing"),
		FinalLoc.Z >= GroundZ - 20.0 && FinalLoc.Z <= GroundZ + 120.0 && bGroundHit);
	return true;
}

// E: MultipleBodies. A small group of bodies in different chunks keeps its
// supports independently while the player focus is far away.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainSupportMultipleBodiesTest,
	"Game.Terrain.Support.MultipleBodies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainSupportMultipleBodiesTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainSupportTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainSupportMultipleBodies"));
	AStTerrainLabGameMode* Mode = StTerrainSupportStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	TArray<AActor*> Ignore = { Pawn, Mode->GetLakeVolume() };
	const FVector2D Points[3] = {
		FVector2D(900.0, 900.0),
		FVector2D(-900.0, 900.0),
		FVector2D(900.0, -900.0)};
	FStTerrainSupportBody Bodies[3];
	double GroundZ[3] = {0.0, 0.0, 0.0};
	double SettledZ[3] = {0.0, 0.0, 0.0};
	FVector BeforeLoc[3];
	for (int32 i = 0; i < 3; ++i)
	{
		if (!TestTrue(FString::Printf(TEXT("group body %d settles"), i),
			StTerrainSupportSettledBody(World.Get(), Points[i], Ignore, Bodies[i], GroundZ[i], SettledZ[i])))
		{
			return false;
		}
		BeforeLoc[i] = Bodies[i].Mesh->GetComponentLocation();
		Ignore.Add(Bodies[i].Actor);
	}
	Bodies[0].Mesh->PutRigidBodyToSleep();
	const FVector LakeFocus(0.0, -26000.0, 200.0);
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, LakeFocus);
	StTerrainSupportStep(World.Get(), 120, 1.f / 30.f, true);

	int32 SupportedCount = 0;
	int32 StableCount = 0;
	for (int32 i = 0; i < 3; ++i)
	{
		const FVector Loc = Bodies[i].Mesh->GetComponentLocation();
		FHitResult Hit;
		const bool bHit = StTerrainSupportTrace(World.Get(), FVector2D(Loc.X, Loc.Y),
			500.0, -2000.0, Ignore, Hit);
		const bool bSupported = bHit && Hit.ImpactPoint.Z >= GroundZ[i] - 30.0
			&& Hit.ImpactPoint.Z <= GroundZ[i] + 30.0;
		const bool bStable = Loc.Z >= GroundZ[i] - 20.0 && Loc.Z <= GroundZ[i] + 120.0
			&& FVector::Dist2D(Loc, BeforeLoc[i]) <= 40.0;
		SupportedCount += bSupported ? 1 : 0;
		StableCount += bStable ? 1 : 0;
		AddInfo(FString::Printf(TEXT("SUPPORT MultipleBodies[%d]: before=(%.1f,%.1f,%.1f) after=(%.1f,%.1f,%.1f) groundHit=%d groundZ=%.1f support=%d"),
			i, BeforeLoc[i].X, BeforeLoc[i].Y, BeforeLoc[i].Z,
			Loc.X, Loc.Y, Loc.Z, bHit ? 1 : 0, bHit ? Hit.ImpactPoint.Z : -99999.0,
			Terrain->GetSupportComponent(StTerrainSupportChunkOf(Terrain, Loc)) ? 1 : 0));
	}
	AddInfo(FString::Printf(TEXT("SUPPORT MultipleBodies: stable=%d/3 supported=%d/3 supportChunks=%d required=%d totalColl=%d visualVerts=%d supportVerts=%d"),
		StableCount, SupportedCount, Terrain->NumSupportChunks(),
		Terrain->NumPhysicallyRequiredSupportChunks(), Terrain->NumTotalCollisionChunks(),
		Terrain->GetTotalVerts(), Terrain->GetSupportCollisionVerts()));
	TestEqual(TEXT("all three bodies remain at terrain height"), StableCount, 3);
	TestEqual(TEXT("all three bodies have real support traces"), SupportedCount, 3);
	TestTrue(TEXT("support residency holds group chunks"),
		Terrain->NumSupportChunks() >= 3 && Terrain->NumPhysicallyRequiredSupportChunks() >= 3);
	return true;
}

// F: SupportRelease. Support is released when the player returns to Near
// collision and when the body disappears; repeated cycles do not accumulate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainSupportReleaseTest,
	"Game.Terrain.Support.SupportRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainSupportReleaseTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainSupportTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainSupportRelease"));
	AStTerrainLabGameMode* Mode = StTerrainSupportStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	const TArray<AActor*> Ignore = { Pawn, Mode->GetLakeVolume() };
	FStTerrainSupportBody Body;
	double GroundZ = 0.0;
	double SettledZ = 0.0;
	if (!TestTrue(TEXT("release body setup settles"), StTerrainSupportSettledBody(
		World.Get(), FVector2D(4300.0, 1600.0), Ignore, Body, GroundZ, SettledZ)))
	{
		return false;
	}
	Body.Mesh->PutRigidBodyToSleep();
	const FIntPoint BodyChunk = StTerrainSupportChunkOf(Terrain, Body.Mesh->GetComponentLocation());
	const FVector BodyLoc = Body.Mesh->GetComponentLocation();
	const FVector2D BodyXY(BodyLoc.X, BodyLoc.Y);
	UProceduralMeshComponent* const OriginalChunk = Terrain->GetChunkComponent(BodyChunk);
	const FVector LakeFocus(0.0, -26000.0, 200.0);
	const FVector SpawnFocus = Terrain->GetSpawnLocationCm();
	TArray<AActor*> IgnoreWithBody = Ignore;
	IgnoreWithBody.Add(Body.Actor);

	// 1. Far focus: proxy owns support outside Near. Other simulated bodies in
	// the lab (spawn grove) may keep their own support chunks; this test tracks
	// the support ownership of this body's chunk specifically.
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, LakeFocus);
	const int32 SupportFar1 = Terrain->NumSupportChunks();
	const int32 CreatesFar1 = Terrain->GetTotalSupportCreates();
	UProceduralMeshComponent* const FirstSupport = Terrain->GetSupportComponent(BodyChunk);
	const bool bHasFarProxy = FirstSupport != nullptr;
	FHitResult HitFar;
	const bool bFarGround = StTerrainSupportTrace(World.Get(), BodyXY,
		500.0, -2000.0, IgnoreWithBody, HitFar);

	// 2. Player returns: A1 keeps collider identity while the body is still
	// physically resident; visual LOD changes independently.
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, SpawnFocus);
	const int32 SupportReturn = Terrain->NumSupportChunks();
	const int32 ReleasesReturn = Terrain->GetTotalSupportReleases();
	const bool bHasReturnProxy = Terrain->GetSupportComponent(BodyChunk) != nullptr;
	const bool bReturnIdentity = Terrain->GetSupportComponent(BodyChunk) == FirstSupport;
	FHitResult HitReturn;
	const bool bReturnGround = StTerrainSupportTrace(World.Get(), BodyXY,
		500.0, -2000.0, IgnoreWithBody, HitReturn);
	const bool bBodyStableOnReturn = FMath::Abs(Body.Mesh->GetComponentLocation().Z - SettledZ) <= 2.0;

	// 3. Far again then destroy body: physical necessity ends, collider released.
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, LakeFocus);
	const int32 SupportFar2 = Terrain->NumSupportChunks();
	const int32 CreatesFar2 = Terrain->GetTotalSupportCreates();
	const bool bHasFar2Proxy = Terrain->GetSupportComponent(BodyChunk) != nullptr;
	const bool bFar2Identity = Terrain->GetSupportComponent(BodyChunk) == FirstSupport;
	World.Get()->DestroyActor(Body.Actor);
	StTerrainSupportStep(World.Get(), 20, 1.f / 30.f, true);
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, LakeFocus);
	const int32 SupportAfterDestroy = Terrain->NumSupportChunks();
	const int32 ReleasesAfterDestroy = Terrain->GetTotalSupportReleases();
	const bool bHasAfterDestroyProxy = Terrain->GetSupportComponent(BodyChunk) != nullptr;
	const TArray<FIntPoint> CoordsAfter = Terrain->GetSupportChunkCoords();
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, SpawnFocus);
	FHitResult HitVisualAfter;
	const bool bVisualGroundAfter = StTerrainSupportTrace(World.Get(), BodyXY,
		500.0, -2000.0, Ignore, HitVisualAfter);
	const bool bVisualCollisionRestored = bVisualGroundAfter
		&& Terrain->GetSupportComponent(BodyChunk) == nullptr;
	AddInfo(FString::Printf(TEXT("SUPPORT Release: chunk=(%d,%d) far1=%d proxy=%d origIdentity=%d creates1=%d farGround=%d return=%d hasReturnProxy=%d identityReturn=%d releases1=%d returnGround=%d bodyStable=%d far2=%d hasFar2Proxy=%d identityFar2=%d creates2=%d afterDestroy=%d hasAfterProxy=%d releases2=%d required=%d support=%d totalColl=%d visualRestored=%d"),
		BodyChunk.X, BodyChunk.Y, SupportFar1, bHasFarProxy ? 1 : 0,
		(FirstSupport != nullptr && FirstSupport == OriginalChunk) ? 1 : 0,
		CreatesFar1, bFarGround ? 1 : 0,
		SupportReturn, bHasReturnProxy ? 1 : 0, bReturnIdentity ? 1 : 0,
		ReleasesReturn, bReturnGround ? 1 : 0, bBodyStableOnReturn ? 1 : 0,
		SupportFar2, bHasFar2Proxy ? 1 : 0, bFar2Identity ? 1 : 0,
		CreatesFar2, SupportAfterDestroy, bHasAfterDestroyProxy ? 1 : 0,
		ReleasesAfterDestroy, Terrain->NumPhysicallyRequiredSupportChunks(),
		Terrain->NumSupportChunks(), Terrain->NumTotalCollisionChunks(),
		bVisualCollisionRestored ? 1 : 0));
	TestTrue(TEXT("far focus creates support collider for body chunk"),
		SupportFar1 >= 1 && bHasFarProxy && CreatesFar1 >= 1 && FirstSupport == OriginalChunk);
	TestTrue(TEXT("far focus preserves original collider identity"),
		FirstSupport != nullptr && OriginalChunk != nullptr && FirstSupport == OriginalChunk);
	TestTrue(TEXT("far focus has real terrain support trace"), bFarGround);
	TestTrue(TEXT("return to Near keeps support collider identity"),
		bHasReturnProxy && bReturnIdentity && bReturnGround);
	TestEqual(TEXT("no release while body remains physically resident"), ReleasesReturn, 0);
	TestTrue(TEXT("dormant body preserved across focus return"), bBodyStableOnReturn);
	TestTrue(TEXT("second far focus keeps same support collider identity"),
		SupportFar2 >= 1 && bHasFar2Proxy && bFar2Identity);
	TestFalse(TEXT("destroying body releases support residency"), bHasAfterDestroyProxy);
	TestTrue(TEXT("destroy release counted"), ReleasesAfterDestroy > ReleasesReturn);
	TestFalse(TEXT("destroyed body chunk absent from support coords"), CoordsAfter.Contains(BodyChunk));
	TestEqual(TEXT("support chunks equal physically required chunks after destroy"),
		Terrain->NumSupportChunks(), Terrain->NumPhysicallyRequiredSupportChunks());
	TestTrue(TEXT("visual terrain collision restored after support release"), bVisualCollisionRestored);
	return true;
}

// G: TerrainBudget. Actual visual+support collision and vertex budgets hold
// across focus moves with a small body group; no conflict occurs in this scope.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainSupportBudgetTest,
	"Game.Terrain.Support.TerrainBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainSupportBudgetTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainSupportTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainSupportBudget"));
	AStTerrainLabGameMode* Mode = StTerrainSupportStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	TArray<AActor*> Ignore = { Pawn, Mode->GetLakeVolume() };
	const FVector2D Points[3] = {
		FVector2D(900.0, 900.0),
		FVector2D(3900.0, 1300.0),
		FVector2D(-1500.0, 1300.0)};
	for (int32 i = 0; i < 3; ++i)
	{
		FStTerrainSupportBody Body;
		double GroundZ = 0.0;
		double SettledZ = 0.0;
		if (!TestTrue(FString::Printf(TEXT("budget body %d settles"), i),
			StTerrainSupportSettledBody(World.Get(), Points[i], Ignore, Body, GroundZ, SettledZ)))
		{
			return false;
		}
		Ignore.Add(Body.Actor);
	}
	const FVector Foci[4] = {
		FVector(0.0, 0.0, 200.0),
		FVector(0.0, -26000.0, 200.0),
		FVector(23000.0, 20000.0, 200.0),
		FVector(0.0, 0.0, 200.0)};
	int32 MaxTotalCollision = 0;
	int32 MaxVisualCollision = 0;
	int32 MaxVisualVerts = 0;
	int32 MaxSupportVerts = 0;
	int32 MaxSupportChunks = 0;
	int32 MaxRequired = 0;
	int32 MaxObserved = 0;
	bool bOver = false;
	for (const FVector& Focus : Foci)
	{
		Pawn->SetActorLocation(Focus, false, nullptr, ETeleportType::TeleportPhysics);
		for (int32 Guard = 0; Guard < 512; ++Guard)
		{
			const int32 Step = Terrain->UpdateFocus(Focus);
			const int32 TotalColl = Terrain->NumTotalCollisionChunks();
			const int32 VisualColl = Terrain->NumCollisionChunks();
			const int32 VisualVerts = Terrain->GetTotalVerts();
			const int32 SupportVerts = Terrain->GetSupportCollisionVerts();
			const int32 SupportChunks = Terrain->NumSupportChunks();
			const int32 Required = Terrain->NumPhysicallyRequiredSupportChunks();
			MaxTotalCollision = FMath::Max(MaxTotalCollision, TotalColl);
			MaxVisualCollision = FMath::Max(MaxVisualCollision, VisualColl);
			MaxVisualVerts = FMath::Max(MaxVisualVerts, VisualVerts);
			MaxSupportVerts = FMath::Max(MaxSupportVerts, SupportVerts);
			MaxSupportChunks = FMath::Max(MaxSupportChunks, SupportChunks);
			MaxRequired = FMath::Max(MaxRequired, Required);
			MaxObserved = FMath::Max(MaxObserved, Terrain->GetMaxObservedCollisionChunks());
			if (TotalColl > StTerrainSupportMaxCollision || VisualVerts > StTerrainSupportMaxVerts
				|| Terrain->GetMaxObservedCollisionChunks() > StTerrainSupportMaxCollision)
			{
				bOver = true;
			}
			if (Step == 0 && Terrain->NumPendingRebuilds() == 0)
			{
				break;
			}
		}
	}
	AddInfo(FString::Printf(TEXT("SUPPORT Budget: maxTotalCollision=%d maxObservedCollision=%d maxVisualCollision=%d maxVisualVerts=%d maxSupportVerts=%d maxSupportChunks=%d maxRequired=%d conflicts=%d over=%d maxSupportBuildMs=%.3f maxSupportUpdateMs=%.3f creates=%d releases=%d"),
		MaxTotalCollision, MaxObserved, MaxVisualCollision, MaxVisualVerts, MaxSupportVerts,
		MaxSupportChunks, MaxRequired, Terrain->GetSupportBudgetConflicts(), bOver ? 1 : 0,
		Terrain->GetMaxSupportBuildMs(), Terrain->GetMaxSupportUpdateMs(),
		Terrain->GetTotalSupportCreates(), Terrain->GetTotalSupportReleases()));
	Terrain->UpdateFocus(Foci[3]);
	TestFalse(TEXT("total collision chunks and visual verts stay within budgets"), bOver);
	TestTrue(TEXT("max observed collision chunks never exceed 40"), MaxObserved <= StTerrainSupportMaxCollision);
	TestTrue(TEXT("total collision chunks never exceed 40"), MaxTotalCollision <= StTerrainSupportMaxCollision);
	TestTrue(TEXT("visual vertices never exceed 45000"), MaxVisualVerts <= StTerrainSupportMaxVerts);
	TestTrue(TEXT("support collision vertices are measured"), MaxSupportVerts > 0);
	TestEqual(TEXT("no support budget conflict for small body group"), Terrain->GetSupportBudgetConflicts(), 0);
	return true;
}

// H: ReplayAndRegression. Support residency leaves visual terrain hashes intact
// and repeats deterministically for the same body/focus sequence.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainSupportReplayTest,
	"Game.Terrain.Support.ReplayAndRegression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainSupportReplayTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainSupportTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainSupportReplay"));
	AStTerrainLabGameMode* Mode = StTerrainSupportStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	const TArray<AActor*> Ignore = { Pawn, Mode->GetLakeVolume() };
	const uint64 FoldBefore = StTerrainSupportFold(*Terrain);
	const FVector LakeFocus(0.0, -26000.0, 200.0);
	const FVector SpawnFocus = Terrain->GetSpawnLocationCm();
	TArray<FString> Runs;
	TArray<int32> RunVerts;
	for (int32 Run = 0; Run < 2; ++Run)
	{
		StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, SpawnFocus);
		FStTerrainSupportBody Body;
		double GroundZ = 0.0;
		double SettledZ = 0.0;
		if (!TestTrue(FString::Printf(TEXT("replay %d body settles"), Run),
			StTerrainSupportSettledBody(World.Get(), FVector2D(900.0, 900.0), Ignore, Body, GroundZ, SettledZ)))
		{
			return false;
		}
		Body.Mesh->PutRigidBodyToSleep();
		const FIntPoint Chunk = StTerrainSupportChunkOf(Terrain, Body.Mesh->GetComponentLocation());
		StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, LakeFocus);
		TArray<FIntPoint> Coords = Terrain->GetSupportChunkCoords();
		Coords.Sort([](const FIntPoint& A, const FIntPoint& B)
		{
			return A.X != B.X ? A.X < B.X : A.Y < B.Y;
		});
		Runs.Add(StTerrainSupportCoordsString(Coords));
		RunVerts.Add(Terrain->GetSupportCollisionVerts());
		AddInfo(FString::Printf(TEXT("SUPPORT Replay[%d]: chunk=(%d,%d) coords=%s supportVerts=%d creates=%d totalColl=%d visualVerts=%d"),
			Run, Chunk.X, Chunk.Y, *Runs[Run], RunVerts[Run],
			Terrain->GetTotalSupportCreates(), Terrain->NumTotalCollisionChunks(),
			Terrain->GetTotalVerts()));
		World.Get()->DestroyActor(Body.Actor);
		StTerrainSupportStep(World.Get(), 10, 1.f / 30.f, true);
		StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, LakeFocus);
	}
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, SpawnFocus);
	const uint64 FoldAfter = StTerrainSupportFold(*Terrain);
	AddInfo(FString::Printf(TEXT("SUPPORT Replay foldBefore=%llu foldAfter=%llu run0Coords=%s run1Coords=%s run0Verts=%d run1Verts=%d"),
		FoldBefore, FoldAfter, *Runs[0], *Runs[1], RunVerts[0], RunVerts[1]));

	TestEqual(TEXT("visual terrain fold unchanged by support residency"), FoldAfter, FoldBefore);
	TestTrue(TEXT("replay creates support residency"), Runs[0].Len() > 0 && RunVerts[0] > 0);
	TestEqual(TEXT("replay support chunk set deterministic"), Runs[0], Runs[1]);
	TestEqual(TEXT("replay support vertices deterministic"), RunVerts[0], RunVerts[1]);
	TestEqual(TEXT("support residency matches physical necessity after replay"),
		Terrain->NumSupportChunks(), Terrain->NumPhysicallyRequiredSupportChunks());
	TestEqual(TEXT("no support budget conflicts in replay"), Terrain->GetSupportBudgetConflicts(), 0);
	return true;
}

// Diagnostic only: historical high-speed lake drop on guaranteed ready and
// unchanged collision geometry. Does not change CCD, Chaos or timestep policy.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainSupportTunnelingDiagnosticTest,
	"Game.Terrain.Support.TunnelingDiagnostic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainSupportTunnelingDiagnosticTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainSupportTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainSupportTunnelDiag"));
	AStTerrainLabGameMode* Mode = StTerrainSupportStartLab(World.Get());
	if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
	AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
	APlayerController* PC = World.Get()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!TestNotNull(TEXT("terrain"), Terrain) || !TestNotNull(TEXT("pawn"), Pawn)) { return false; }

	const FVector LakeFocus(0.0, -26000.0, 200.0);
	StTerrainSupportDrainFocus(World.Get(), Terrain, Pawn, LakeFocus);
	const TArray<AActor*> Ignore = { Pawn, Mode->GetLakeVolume() };
	const FVector2D DropXY(500.0, -26000.0);
	FHitResult Bed;
	const bool bBedHit = StTerrainSupportTrace(World.Get(), DropXY, 2000.0, -2000.0, Ignore, Bed);
	const double BedZ = bBedHit ? Bed.ImpactPoint.Z : -99999.0;
	const int32 CollBefore = Terrain->NumTotalCollisionChunks();
	const int32 VertsBefore = Terrain->GetTotalVerts();
	const int32 PendingBefore = Terrain->NumPendingRebuilds();
	const int32 SupportBefore = Terrain->NumSupportChunks();
	const FProcMeshSection* BedSection = Bed.GetComponent()
		? Cast<UProceduralMeshComponent>(Bed.GetComponent())->GetProcMeshSection(0) : nullptr;
	const int32 BedSectionVerts = BedSection ? BedSection->ProcVertexBuffer.Num() : 0;

	const FStTerrainSupportBody Body = StTerrainSupportSpawnCube(
		World.Get(), FVector(DropXY.X, DropXY.Y, 250.0), FVector(0.0, 0.0, -800.0));
	if (!TestNotNull(TEXT("tunneling diagnostic cube"), Body.Actor)) { return false; }
	double MinZ = 250.0;
	double MaxSpeed = 0.0;
	FVector FinalLoc = Body.Mesh->GetComponentLocation();
	for (int32 Frame = 0; Frame < 150; ++Frame)
	{
		StTerrainSupportStep(World.Get(), 1, 1.f / 30.f, true);
		FinalLoc = Body.Mesh->GetComponentLocation();
		MinZ = FMath::Min(MinZ, FinalLoc.Z);
		MaxSpeed = FMath::Max(MaxSpeed, Body.Mesh->GetPhysicsLinearVelocity().Size());
	}
	const int32 CollAfter = Terrain->NumTotalCollisionChunks();
	const int32 VertsAfter = Terrain->GetTotalVerts();
	const int32 PendingAfter = Terrain->NumPendingRebuilds();
	const int32 SupportAfter = Terrain->NumSupportChunks();
	FHitResult EndGround;
	const bool bEndGround = StTerrainSupportTrace(World.Get(), FVector2D(FinalLoc.X, FinalLoc.Y),
		500.0, -2000.0, Ignore, EndGround);
	const bool bTunneled = MinZ < BedZ - 50.0;
	AddInfo(FString::Printf(TEXT("SUPPORT TunnelingDiag: bedHit=%d bedZ=%.1f bedComp=%s bedVerts=%d coll=%d->%d support=%d->%d pending=%d->%d verts=%d->%d final=(%.1f,%.1f,%.1f) minZ=%.1f maxSpeed=%.1f endGround=%d tunneled=%d"),
		bBedHit ? 1 : 0, BedZ,
		Bed.GetComponent() ? *Bed.GetComponent()->GetName() : TEXT("null"), BedSectionVerts,
		CollBefore, CollAfter, SupportBefore, SupportAfter, PendingBefore, PendingAfter,
		VertsBefore, VertsAfter, FinalLoc.X, FinalLoc.Y, FinalLoc.Z, MinZ, MaxSpeed,
		bEndGround ? 1 : 0, bTunneled ? 1 : 0));
	TestTrue(TEXT("tunneling diagnostic bed trace hits real terrain"), bBedHit && BedZ >= -615.0 && BedZ <= -580.0);
	TestTrue(TEXT("tunneling diagnostic collision geometry is ready and unchanged"),
		CollBefore == CollAfter && VertsBefore == VertsAfter
		&& PendingBefore == 0 && PendingAfter == 0 && SupportBefore == SupportAfter);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
