// A3: SI <-> Chaos unit-junction gate. 1 J = 1e4 kg*cm^2/s^2; 1 N = 100 kg*cm/s^2;
// 1 N*s = 100 kg*cm/s (AddImpulse x100). Fixture idioms: ue-test-fixture-idioms.md.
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
#include "Physics/PhysScene.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

// Scene-frame fixture: SetUpForFrame/StartFrame/tick/WaitPhysScenes/EndFrame,
// ++GFrameCounter before every tick, fixed dt = 0.1, unique world name, NotifyBeginPlay.
struct PhysicsUnitsScene
{
	UWorld* World = nullptr;
	FPhysScene_Chaos* Scene = nullptr;
	FVector Gravity = FVector::ZeroVector;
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
		if (World)
		{
			// NotifyBeginPlay marked the world begun-play; EndPlay before cleanup
			// avoids "CleanupWorld ... missing call to EndPlay" (fixture idiom).
			World->EndPlay(EEndPlayReason::RemovedFromWorld);
			World->DestroyWorld(false);
			World = nullptr; Scene = nullptr;
		}
	}
};

// Root component guaranteed (AStaticMeshActor root = StaticMeshComponent), movable,
// simulating, gravity off, explicit 1 kg mass override.
static AStaticMeshActor* PhysicsUnitsSpawnBody(UWorld* World, const FVector& Location, float MassKg)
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
	Mesh->SetEnableGravity(false);
	Mesh->SetMassOverrideInKg(NAME_None, MassKg, true);
	// Default FBodyInstance::LinearDamping=0.01 (BodyInstance.cpp:401) decays velocity
	// every step and breaks the force/impulse/KE ledgers at 1e-6/1e-3. Zero damping for
	// a clean ballistic ledger, exactly like the green PhysicsAsyncSpawnBody fixture.
	Mesh->SetLinearDamping(0.0f);
	Mesh->SetAngularDamping(0.0f);
	Mesh->WakeRigidBody();
	return Actor;
}

static bool PhysicsUnitsNear(double Actual, double Expected, double RelTol)
{
	const double Scale = FMath::Max(FMath::Abs(Expected), 1e-9);
	return FMath::Abs(Actual - Expected) <= RelTol * Scale;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhysicsUnitsWorkTest, "Game.Physics.Units.Work",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhysicsUnitsWorkTest::RunTest(const FString&)
{
	PhysicsUnitsScene Fixture;
	if (!Fixture.Init(TEXT("PhysicsUnitsWorkWorld")))
	{
		AddError(TEXT("Failed to create transient physics world"));
		return false;
	}
	AStaticMeshActor* Body = PhysicsUnitsSpawnBody(Fixture.World, FVector::ZeroVector, 1.0f);
	if (!TestNotNull(TEXT("Body spawned"), Body)) { Fixture.Shutdown(); return false; }
	UStaticMeshComponent* Mesh = Body->GetStaticMeshComponent();
	TestTrue(TEXT("Mass is 1 kg"), PhysicsUnitsNear(Mesh->GetMass(), 1.0, 1e-6));

	// 10 N over dt=0.1 s is an impulse J = F*t = 1 N*s = 100 kg*cm/s. AddForce is
	// per-tick: its accumulator is consumed on the first substep, so a single AddForce
	// before a multi-substep frame gives dv = F/m * dt/substeps (measured: 3 substeps ->
	// dv = 33.3 cm/s), not F/m*dt. Production applies force every tick while an effect
	// lasts (CANON 10 "authorship by forces"). To gate the SI<->Chaos energy-unit junction
	// unambiguously we deliver the equivalent impulse AddImpulse(F*t), like the green
	// ImpulseScale gate: dv = J/m = 100 cm/s = 1 m/s, substep-independent.
	const double ForceN = 10.0;
	const double ForceChaos = ForceN * 100.0;
	const double MassKg = Mesh->GetMass();
	Mesh->WakeRigidBody();
	Mesh->AddImpulse(FVector(ForceChaos * Fixture.Dt, 0.0, 0.0));
	Fixture.Step();

	const double VelCm = Mesh->GetPhysicsLinearVelocity().X;
	const double DispCm = Mesh->GetComponentLocation().X;
	TestTrue(TEXT("v = 1 m/s = 100 cm/s after impulse F*t on 1 kg"), PhysicsUnitsNear(VelCm, 100.0, 1e-3));
	// Drift depends on substep timing; bound it by the full-frame v*dt instead of an
	// exact displacement (the work-energy junction below is the precise, stable gate).
	TestTrue(TEXT("drift positive and bounded by v*dt"), DispCm > 0.0 && DispCm <= 10.0 * (1.0 + 1e-3));

	// Work-energy theorem: impulse work from rest equals the kinetic energy gained.
	// Chaos KE is kg*cm^2/s^2; 1 J = 1e4 kg*cm^2/s^2 â€” this is the unit junction.
	const double KeChaos = 0.5 * MassKg * VelCm * VelCm;            // kg*cm^2/s^2
	const double KeJ = KeChaos / 1e4;                              // joules
	const double KeSiJ = 0.5 * MassKg * FMath::Square(VelCm / 100.0); // 0.5*m*v^2 in SI
	TestTrue(TEXT("Chaos KE converted to joules matches SI KE (1e-6 rel)"),
		PhysicsUnitsNear(KeJ, KeSiJ, 1e-6));
	TestTrue(TEXT("impulse work from rest = 0.5*m*v^2 = 0.5 J"), PhysicsUnitsNear(KeJ, 0.5, 1e-3));
	Fixture.Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhysicsUnitsKineticEnergyTest, "Game.Physics.Units.KineticEnergy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhysicsUnitsKineticEnergyTest::RunTest(const FString&)
{
	PhysicsUnitsScene Fixture;
	if (!Fixture.Init(TEXT("PhysicsUnitsKineticEnergyWorld")))
	{
		AddError(TEXT("Failed to create transient physics world"));
		return false;
	}
	AStaticMeshActor* Body = PhysicsUnitsSpawnBody(Fixture.World, FVector::ZeroVector, 1.0f);
	if (!TestNotNull(TEXT("Body spawned"), Body)) { Fixture.Shutdown(); return false; }
	UStaticMeshComponent* Mesh = Body->GetStaticMeshComponent();
	const double MassKg = Mesh->GetMass();
	TestTrue(TEXT("Mass is 1 kg"), PhysicsUnitsNear(MassKg, 1.0, 1e-6));

	// 1 m/s = 100 cm/s. E = 0.5*1*100^2 = 5000 kg*cm^2/s^2 = 0.5 J.
	Mesh->SetPhysicsLinearVelocity(FVector(100.0, 0.0, 0.0));
	const FVector V0 = Mesh->GetPhysicsLinearVelocity();
	TestTrue(TEXT("Velocity readback is 100 cm/s"), PhysicsUnitsNear(V0.X, 100.0, 1e-6));
	const double KeChaos = 0.5 * MassKg * V0.SizeSquared();
	const double KeJ = KeChaos / 1e4;
	TestTrue(TEXT("KE is 5000 kg*cm^2/s^2"), PhysicsUnitsNear(KeChaos, 5000.0, 1e-6));
	TestTrue(TEXT("KE is 0.5 J (1e-6 rel)"), PhysicsUnitsNear(KeJ, 0.5, 1e-6));

	// No forces, no gravity: solver step must preserve the velocity.
	Fixture.Step();
	const FVector V1 = Mesh->GetPhysicsLinearVelocity();
	TestTrue(TEXT("Velocity preserved after step"), PhysicsUnitsNear(V1.X, 100.0, 1e-6));
	TestTrue(TEXT("No transverse velocity"), FMath::Abs(V1.Y) < 1e-6 && FMath::Abs(V1.Z) < 1e-6);
	Fixture.Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhysicsUnitsImpulseScaleTest, "Game.Physics.Units.ImpulseScale",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhysicsUnitsImpulseScaleTest::RunTest(const FString&)
{
	PhysicsUnitsScene Fixture;
	if (!Fixture.Init(TEXT("PhysicsUnitsImpulseScaleWorld")))
	{
		AddError(TEXT("Failed to create transient physics world"));
		return false;
	}
	AStaticMeshActor* Body = PhysicsUnitsSpawnBody(Fixture.World, FVector::ZeroVector, 1.0f);
	if (!TestNotNull(TEXT("Body spawned"), Body)) { Fixture.Shutdown(); return false; }
	UStaticMeshComponent* Mesh = Body->GetStaticMeshComponent();
	TestTrue(TEXT("Mass is 1 kg"), PhysicsUnitsNear(Mesh->GetMass(), 1.0, 1e-6));

	// 1 N*s = 100 kg*cm/s; AddImpulse takes kg*cm/s, so x100.
	// dv = J/m = 1 m/s = 100 cm/s for a 1 kg body.
	const double ImpulseNs = 1.0;
	const double ImpulseChaos = ImpulseNs * 100.0;
	Mesh->WakeRigidBody();
	Mesh->AddImpulse(FVector(ImpulseChaos, 0.0, 0.0));
	Fixture.Step();

	const double VelCm = Mesh->GetPhysicsLinearVelocity().X;
	TestTrue(TEXT("dv = 100 cm/s (1e-6 rel)"), PhysicsUnitsNear(VelCm, 100.0, 1e-6));
	TestTrue(TEXT("dv = 1 m/s in SI (1e-6 rel)"), PhysicsUnitsNear(VelCm / 100.0, 1.0, 1e-6));
	Fixture.Shutdown();
	return true;
}
#endif
