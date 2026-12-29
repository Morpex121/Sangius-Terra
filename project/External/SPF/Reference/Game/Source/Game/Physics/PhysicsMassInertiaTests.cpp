// A4: mass and inertia from geometry, not assignment.
// Units: UPhysicalMaterial.Density is g/cm^3 (2700 kg/m^3 = 2.7 g/cm^3);
// CSV kg/m^3 -> Chaos kg/cm^3 factor 1e6 (2700 kg/m^3 = 2.7e-3 kg/cm^3).
// Chaos inertia is kg*cm^2; 1 kg*m^2 = 1e4 kg*cm^2. Asserts in SI after conversion.
// Engine seam under test: UPhysicalMaterial -> FBodyInstance::UpdateMassProperties.
// Fixture idioms: ue-test-fixture-idioms.md (scene-frame, ++GFrameCounter, dt=0.1,
// root component, unique world names, NotifyBeginPlay). Gravity off for clean reads.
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
#include "Components/PrimitiveComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Physics/PhysScene.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Materials/RunePhysicalMaterial.h"

// Scene-frame fixture (pattern of A3 PhysicsUnitsScene, own PhysicsMass* names).
struct PhysicsMassScene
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

// Root guaranteed (AStaticMeshActor root = StaticMeshComponent), movable, simulating,
// gravity off. bOverrideMass=false leaves mass to geometry x physical material density.
static AStaticMeshActor* PhysicsMassSpawnBody(UWorld* World, const TCHAR* MeshPath,
	const FVector& Location, const FVector& Scale, bool bOverrideMass, float MassKg)
{
	AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>();
	if (!Actor) { return nullptr; }
	UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
	Mesh->SetMobility(EComponentMobility::Movable);
	UStaticMesh* Shape = LoadObject<UStaticMesh>(nullptr, MeshPath);
	if (Shape) { Mesh->SetStaticMesh(Shape); }
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Actor->SetActorLocation(Location);
	Actor->SetActorScale3D(Scale);
	Mesh->SetSimulatePhysics(true);
	Mesh->SetEnableGravity(false);
	if (bOverrideMass) { Mesh->SetMassOverrideInKg(NAME_None, MassKg, true); }
	Mesh->WakeRigidBody();
	return Actor;
}

static bool PhysicsMassNear(double Actual, double Expected, double RelTol)
{
	const double Scale = FMath::Max(FMath::Abs(Expected), 1e-9);
	return FMath::Abs(Actual - Expected) <= RelTol * Scale;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhysicsMassGraniteCubeTest, "Game.Physics.Mass.GraniteCube",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhysicsMassGraniteCubeTest::RunTest(const FString&)
{
	PhysicsMassScene Fixture;
	if (!Fixture.Init(TEXT("PhysicsMassGraniteWorld")))
	{
		AddError(TEXT("Failed to create transient physics world"));
		return false;
	}
	// 1 m^3 cube (100 cm edge), NO mass override.
	AStaticMeshActor* Body = PhysicsMassSpawnBody(Fixture.World,
		TEXT("/Engine/BasicShapes/Cube.Cube"), FVector::ZeroVector, FVector::OneVector, false, 0.0f);
	if (!TestNotNull(TEXT("Body spawned"), Body)) { Fixture.Shutdown(); return false; }
	UStaticMeshComponent* Mesh = Body->GetStaticMeshComponent();

	// 0C seam guard: production bridge class URunePhysicalMaterial, whose constructor
	// sets RaiseMassToPower=1.0 (pure geometry x density). NO local exponent patch â€”
	// if the production class regresses to the 0.75 default, this test fails.
	UPhysicalMaterial* Granite = NewObject<URunePhysicalMaterial>();
	Granite->Density = 2.7f; // g/cm^3 = 2700 kg/m^3 = 2.7e-3 kg/cm^3
	Granite->AddToRoot();
	Mesh->SetPhysMaterialOverride(Granite);
	FBodyInstance* BI = Mesh->GetBodyInstance();
	if (!TestNotNull(TEXT("Body instance valid"), BI))
	{
		Granite->RemoveFromRoot(); Fixture.Shutdown(); return false;
	}
	BI->UpdateMassProperties();
	Fixture.Step();

	// m = 2.7e-3 kg/cm^3 * 1e6 cm^3 = 2700 kg from geometry x density.
	TestTrue(TEXT("Mass is 2700 kg from geometry x density, no override (1%)"),
		PhysicsMassNear(Mesh->GetMass(), 2700.0, 0.01));
	// Production asset seam: the reimported PM_Stone must carry exponent 1.0.
	UPhysicalMaterial* PMStone = LoadObject<UPhysicalMaterial>(nullptr,
		TEXT("/Game/SangiusTerra/Materials/PM_Stone.PM_Stone"));
	if (TestNotNull(TEXT("PM_Stone production asset loaded"), PMStone))
	{
		TestTrue(TEXT("PM_Stone RaiseMassToPower=1 (generator reimport seam)"),
			FMath::Abs(PMStone->RaiseMassToPower - 1.0f) < 1.e-4f);
	}
	Granite->RemoveFromRoot();
	Fixture.Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhysicsMassInertiaSphereTest, "Game.Physics.Inertia.Sphere",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhysicsMassInertiaSphereTest::RunTest(const FString&)
{
	PhysicsMassScene Fixture;
	if (!Fixture.Init(TEXT("PhysicsMassSphereWorld")))
	{
		AddError(TEXT("Failed to create transient physics world"));
		return false;
	}
	// r = 0.5 m (50 cm), m = 1 kg (override allowed, mass known).
	AStaticMeshActor* Body = PhysicsMassSpawnBody(Fixture.World,
		TEXT("/Engine/BasicShapes/Sphere.Sphere"), FVector::ZeroVector, FVector::OneVector, true, 1.0f);
	if (!TestNotNull(TEXT("Body spawned"), Body)) { Fixture.Shutdown(); return false; }
	UStaticMeshComponent* Mesh = Body->GetStaticMeshComponent();
	TestTrue(TEXT("Mass is 1 kg"), PhysicsMassNear(Mesh->GetMass(), 1.0, 1e-6));
	Fixture.Step();

	const FVector InertiaTensor = Mesh->GetInertiaTensor();
	// I = 2/5*m*r^2 = 0.1 kg*m^2 = 1000 kg*cm^2; Chaos kg*cm^2 -> SI /1e4.
	const double ExpectedSi = 0.4 * 1.0 * 0.5 * 0.5;
	TestTrue(TEXT("Ixx = 2/5*m*r^2 = 0.1 kg*m^2 (1%)"),
		PhysicsMassNear(InertiaTensor.X / 1e4, ExpectedSi, 0.01));
	TestTrue(TEXT("Iyy = 0.1 kg*m^2 (1%)"),
		PhysicsMassNear(InertiaTensor.Y / 1e4, ExpectedSi, 0.01));
	TestTrue(TEXT("Izz = 0.1 kg*m^2 (1%)"),
		PhysicsMassNear(InertiaTensor.Z / 1e4, ExpectedSi, 0.01));
	Fixture.Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhysicsMassInertiaBoxTest, "Game.Physics.Inertia.Box",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhysicsMassInertiaBoxTest::RunTest(const FString&)
{
	PhysicsMassScene Fixture;
	if (!Fixture.Init(TEXT("PhysicsMassBoxWorld")))
	{
		AddError(TEXT("Failed to create transient physics world"));
		return false;
	}
	// Box a=2 m (X), b=1 m (Y), c=1 m (Z), m=1 kg: unit cube scaled (2,1,1).
	AStaticMeshActor* Body = PhysicsMassSpawnBody(Fixture.World,
		TEXT("/Engine/BasicShapes/Cube.Cube"), FVector::ZeroVector, FVector(2.0, 1.0, 1.0), true, 1.0f);
	if (!TestNotNull(TEXT("Body spawned"), Body)) { Fixture.Shutdown(); return false; }
	UStaticMeshComponent* Mesh = Body->GetStaticMeshComponent();
	TestTrue(TEXT("Mass is 1 kg"), PhysicsMassNear(Mesh->GetMass(), 1.0, 1e-6));
	Fixture.Step();

	const FVector InertiaTensor = Mesh->GetInertiaTensor();
	// Ix = m(b^2+c^2)/12 = 1/6; Iy = Iz = m(a^2+b^2)/12 = 5/12 kg*m^2.
	// b=c makes Iy=Iz degenerate and principal-axis order engine-defined, so compare
	// the sorted spectrum: Iz=5/12 is pinned as the doubly-degenerate larger moment.
	double Actual[3] = { InertiaTensor.X / 1e4, InertiaTensor.Y / 1e4, InertiaTensor.Z / 1e4 };
	for (int32 i = 0; i < 2; ++i)
	{
		for (int32 j = 0; j < 2 - i; ++j)
		{
			if (Actual[j] > Actual[j + 1]) { Swap(Actual[j], Actual[j + 1]); }
		}
	}
	const double Expected[3] = { 1.0 / 6.0, 5.0 / 12.0, 5.0 / 12.0 }; // ascending
	TestTrue(TEXT("Smallest principal moment = m(b^2+c^2)/12 = 0.16667 kg*m^2 (1%)"),
		PhysicsMassNear(Actual[0], Expected[0], 0.01));
	TestTrue(TEXT("Middle principal moment = 0.41667 kg*m^2 (1%)"),
		PhysicsMassNear(Actual[1], Expected[1], 0.01));
	TestTrue(TEXT("Iz = m(a^2+b^2)/12 = 0.41667 kg*m^2 (1%)"),
		PhysicsMassNear(Actual[2], Expected[2], 0.01));
	Fixture.Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhysicsMassCOMOffsetTest, "Game.Physics.COM.Offset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhysicsMassCOMOffsetTest::RunTest(const FString&)
{
	PhysicsMassScene Fixture;
	if (!Fixture.Init(TEXT("PhysicsMassCOMWorld")))
	{
		AddError(TEXT("Failed to create transient physics world"));
		return false;
	}
	// Two welded 1 kg cubes, second at +100 cm X -> COM at +50 cm X.
	AStaticMeshActor* BodyA = PhysicsMassSpawnBody(Fixture.World,
		TEXT("/Engine/BasicShapes/Cube.Cube"), FVector::ZeroVector, FVector::OneVector, true, 1.0f);
	AStaticMeshActor* BodyB = PhysicsMassSpawnBody(Fixture.World,
		TEXT("/Engine/BasicShapes/Cube.Cube"), FVector(100.0, 0.0, 0.0), FVector::OneVector, true, 1.0f);
	if (!TestNotNull(TEXT("Body A spawned"), BodyA) || !TestNotNull(TEXT("Body B spawned"), BodyB))
	{
		Fixture.Shutdown(); return false;
	}
	UStaticMeshComponent* MeshA = BodyA->GetStaticMeshComponent();
	UStaticMeshComponent* MeshB = BodyB->GetStaticMeshComponent();
	// Both simulate physics: weld-on-attach only fires when bWeldSimulatedBodies=true
	// (SceneComponent.cpp gates WeldToImplementation on it). The KeepWorldTransform
	// preset sets it false (EngineTypes.cpp), so it never welds -> mass stays 1 kg and
	// COM stays 0. KeepWorld rule + true keeps B at +100 cm AND welds B's body into A's.
	MeshB->AttachToComponent(MeshA, FAttachmentTransformRules(EAttachmentRule::KeepWorld, true));
	Fixture.Step();

	TestTrue(TEXT("Welded mass is 2 kg"), PhysicsMassNear(MeshA->GetMass(), 2.0, 1e-6));
	const FVector COM = MeshA->GetCenterOfMass(); // world space; A at origin
	TestTrue(TEXT("COM X = +50 cm (1e-3 rel)"), PhysicsMassNear(COM.X, 50.0, 1e-3));
	TestTrue(TEXT("COM Y and Z are 0"), FMath::Abs(COM.Y) < 1e-3 && FMath::Abs(COM.Z) < 1e-3);
	Fixture.Shutdown();
	return true;
}
#endif
