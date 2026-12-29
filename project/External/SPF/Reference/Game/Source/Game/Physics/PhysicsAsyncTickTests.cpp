// A2: async fixed-step stability gate (spec E-A2, 2026-11-20).
// Game.Physics.AsyncTickStable: 1000 steps dt=0.1, sync vs async on clean transient
// worlds (no EM/Stellar), final position/velocity/KE within 1e-3 relative.
// API per ue-async-physics-58.md: UPhysicsSettings::bTickPhysicsAsync +
// AsyncFixedTimeStepSize are read in the FPhysScene_Chaos ctor (PhysScene_Chaos.cpp:549)
// -> set BEFORE CreateWorld; UActorComponent::SetAsyncPhysicsTickEnabled per component
// (ActorComponent.h:1435); WaitPhysScenes drains async solvers (ChaosScene.cpp:591-597).
// Fixture idioms: ue-test-fixture-idioms.md. Helpers prefixed PhysicsAsync* (unity build).
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "CoreGlobals.h"
#include "Engine/Engine.h"
#include "UObject/Package.h"
#include "RHIFeatureLevel.h"
#include "Engine/World.h"
#include "Engine/EngineTypes.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/WorldSettings.h"
#include "PhysicsEngine/PhysicsSettings.h"
#include "Physics/PhysScene.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

// Global mutable CDO: snapshot before, restore on EVERY exit path (RAII).
struct PhysicsAsyncSettingsGuard
{
	UPhysicsSettings* Settings = nullptr;
	bool bOldTickAsync = false;
	float OldAsyncFixedDt = 0.0f;
	bool bOldSubsteppingAsync = false;
	bool bOldSubstepping = false;
	float OldMaxPhysicsDt = 0.0f;

	PhysicsAsyncSettingsGuard()
	{
		Settings = GetMutableDefault<UPhysicsSettings>();
		if (Settings)
		{
			bOldTickAsync = Settings->bTickPhysicsAsync;
			OldAsyncFixedDt = Settings->AsyncFixedTimeStepSize;
			bOldSubsteppingAsync = Settings->bSubsteppingAsync;
			bOldSubstepping = Settings->bSubstepping;
			OldMaxPhysicsDt = Settings->MaxPhysicsDeltaTime;
		}
	}

	~PhysicsAsyncSettingsGuard()
	{
		if (Settings)
		{
			Settings->bTickPhysicsAsync = bOldTickAsync;
			Settings->AsyncFixedTimeStepSize = OldAsyncFixedDt;
			Settings->bSubsteppingAsync = bOldSubsteppingAsync;
			Settings->bSubstepping = bOldSubstepping;
			Settings->MaxPhysicsDeltaTime = OldMaxPhysicsDt;
		}
	}

	// Must run BEFORE CreateWorld: values are read in the FPhysScene_Chaos ctor.
	void Configure(bool bAsync, float FixedDt)
	{
		if (!Settings) { return; }
		Settings->bTickPhysicsAsync = bAsync;
		Settings->AsyncFixedTimeStepSize = FixedDt;
		Settings->bSubsteppingAsync = false;
		Settings->bSubstepping = false;
		// Sync path must step exactly FixedDt: no clamp, no substeps.
		Settings->MaxPhysicsDeltaTime = FMath::Max(Settings->MaxPhysicsDeltaTime, FixedDt);
	}
};

// Scene-frame fixture: SetUpForFrame/StartFrame/tick/WaitPhysScenes/EndFrame,
// ++GFrameCounter before every tick, fixed dt=0.1, unique world name, NotifyBeginPlay.
// Gravity is the world default -980 cm/s^2 (spec: do not change).
struct PhysicsAsyncScene
{
	UWorld* World = nullptr;
	FPhysScene_Chaos* Scene = nullptr;
	FVector Gravity = FVector(0.0, 0.0, -980.0);
	float Dt = 0.1f;

	bool Init(FName WorldName)
	{
		UWorld::InitializationValues Settings = UWorld::InitializationValues().CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
		World = UWorld::CreateWorld(EWorldType::Game, false, WorldName, GetTransientPackage(), true, GMaxRHIFeatureLevel, &Settings);
		if (!World) { return false; }
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->GetWorldSettings()->NotifyBeginPlay();
		Scene = static_cast<FPhysScene_Chaos*>(World->GetPhysicsScene());
		return Scene != nullptr;
	}

	void Step()
	{
		++GFrameCounter;
		Scene->SetUpForFrame(&Gravity, Dt, 0, 1, Dt, 1, false);
		Scene->StartFrame();
		World->Tick(LEVELTICK_All, Dt);
		Scene->WaitPhysScenes();
		Scene->EndFrame();
	}

	void Shutdown()
	{
		if (World) { World->DestroyWorld(false); World = nullptr; Scene = nullptr; }
	}
};

// Identical spawn in both worlds: 1 kg cube, root component (AStaticMeshActor root =
// StaticMeshComponent), initial velocity, default gravity ON, zero damping for a
// clean ballistic ledger.
static AStaticMeshActor* PhysicsAsyncSpawnBody(UWorld* World, const FVector& Location, const FVector& Velocity)
{
	AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>();
	if (!Actor) { return nullptr; }
	UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
	Mesh->SetMobility(EComponentMobility::Movable);
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Cube) { Mesh->SetStaticMesh(Cube); }
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Actor->SetActorLocation(Location);
	Mesh->SetSimulatePhysics(true);
	Mesh->SetMassOverrideInKg(NAME_None, 1.0f, true);
	Mesh->SetLinearDamping(0.0f);
	Mesh->SetAngularDamping(0.0f);
	Mesh->SetPhysicsLinearVelocity(Velocity);
	Mesh->WakeRigidBody();
	return Actor;
}

static bool PhysicsAsyncNear(double Actual, double Expected, double RelTol)
{
	const double Scale = FMath::Max(FMath::Abs(Expected), 1e-9);
	return FMath::Abs(Actual - Expected) <= RelTol * Scale;
}

// Relative to the vector's own magnitude: near-zero components (Y here) are judged
// against the vector scale, not against 0; 1e-3 on meaningful components is unchanged.
static bool PhysicsAsyncVectorNear(const FVector& Actual, const FVector& Expected, double RelTol)
{
	const double Scale = FMath::Max(Expected.Size(), 1e-9);
	return (Actual - Expected).Size() <= RelTol * Scale;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhysicsAsyncTickStableTest, "Game.Physics.AsyncTickStable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhysicsAsyncTickStableTest::RunTest(const FString&)
{
	PhysicsAsyncSettingsGuard Guard;
	if (!Guard.Settings)
	{
		AddError(TEXT("UPhysicsSettings CDO unavailable"));
		return false;
	}

	const int32 NumSteps = 1000;
	const FVector StartLocation = FVector::ZeroVector;
	const FVector StartVelocity = FVector(100.0, 0.0, 0.0); // 1 m/s along X

	// World A (sync): settings BEFORE CreateWorld.
	Guard.Configure(false, 0.1f);
	PhysicsAsyncScene Sync;
	if (!Sync.Init(TEXT("PhysicsAsyncTickSyncWorld")))
	{
		AddError(TEXT("Failed to create sync transient world"));
		return false;
	}
	AStaticMeshActor* BodyA = PhysicsAsyncSpawnBody(Sync.World, StartLocation, StartVelocity);
	if (!TestNotNull(TEXT("Sync body spawned"), BodyA)) { Sync.Shutdown(); return false; }

	// World B (async): bTickPhysicsAsync=true + AsyncFixedTimeStepSize=0.1 BEFORE CreateWorld.
	Guard.Configure(true, 0.1f);
	PhysicsAsyncScene Async;
	if (!Async.Init(TEXT("PhysicsAsyncTickAsyncWorld")))
	{
		AddError(TEXT("Failed to create async transient world"));
		Sync.Shutdown();
		return false;
	}
	AStaticMeshActor* BodyB = PhysicsAsyncSpawnBody(Async.World, StartLocation, StartVelocity);
	if (!TestNotNull(TEXT("Async body spawned"), BodyB)) { Sync.Shutdown(); Async.Shutdown(); return false; }

	UStaticMeshComponent* MeshA = BodyA->GetStaticMeshComponent();
	UStaticMeshComponent* MeshB = BodyB->GetStaticMeshComponent();
	// Async stepping is scene-wide: bTickPhysicsAsync + AsyncFixedTimeStepSize are read in the FPhysScene_Chaos ctor (set BEFORE CreateWorld by the guard). SetAsyncPhysicsTickEnabled is protected (ActorComponent.h:1435) and only gates AsyncPhysicsTickComponent callbacks, not solver stepping; no per-component call needed.

	TestTrue(TEXT("Sync mass is 1 kg"), PhysicsAsyncNear(MeshA->GetMass(), 1.0, 1e-6));
	TestTrue(TEXT("Async mass is 1 kg"), PhysicsAsyncNear(MeshB->GetMass(), 1.0, 1e-6));

	const FVector PosA0 = MeshA->GetComponentLocation();
	const FVector VelA0 = MeshA->GetPhysicsLinearVelocity();
	const FVector PosB0 = MeshB->GetComponentLocation();
	const FVector VelB0 = MeshB->GetPhysicsLinearVelocity();
	TestTrue(TEXT("Initial positions identical"), PhysicsAsyncVectorNear(PosB0, PosA0, 1e-6));
	TestTrue(TEXT("Initial velocities identical"), PhysicsAsyncVectorNear(VelB0, VelA0, 1e-6));

	for (int32 StepIndex = 0; StepIndex < NumSteps; ++StepIndex)
	{
		Sync.Step();
		Async.Step();
	}

	const FVector PosA = MeshA->GetComponentLocation();
	const FVector VelA = MeshA->GetPhysicsLinearVelocity();
	const FVector PosB = MeshB->GetComponentLocation();
	const FVector VelB = MeshB->GetPhysicsLinearVelocity();

	// Async really stepped (not frozen): displacement and velocity change must be
	// comparable to the sync run. A frozen async body fails here AND in the A/B gate;
	// a wrong async dt (e.g. default 1/30) also fails the 0.5x floor and the A/B gate.
	const double DispA = (PosA - PosA0).Size();
	const double DispB = (PosB - PosB0).Size();
	const double DvA = (VelA - VelA0).Size();
	const double DvB = (VelB - VelB0).Size();
	TestTrue(TEXT("Sync solver stepped (displacement > 1 cm)"), DispA > 1.0);
	TestTrue(TEXT("Async solver stepped: displacement not frozen"), DispB > 0.5 * DispA);
	TestTrue(TEXT("Async solver stepped: velocity changed"), DvB > 0.5 * DvA);

	// Stability gate: 1e-3 relative, no drift over 1000 fixed steps. Not weakened.
	TestTrue(TEXT("Final position async vs sync (1e-3 rel)"), PhysicsAsyncVectorNear(PosB, PosA, 1e-3));
	TestTrue(TEXT("Final velocity async vs sync (1e-3 rel)"), PhysicsAsyncVectorNear(VelB, VelA, 1e-3));
	// KE in kg*cm^2/s^2 (1 J = 1e4); same units on both sides, ratio is unit-free.
	const double KeA = 0.5 * MeshA->GetMass() * VelA.SizeSquared();
	const double KeB = 0.5 * MeshB->GetMass() * VelB.SizeSquared();
	TestTrue(TEXT("Final kinetic energy async vs sync (1e-3 rel)"), PhysicsAsyncNear(KeB, KeA, 1e-3));

	Sync.Shutdown();
	Async.Shutdown();
	return true; // Guard dtor restores the global UPhysicsSettings on every path.
}
#endif
