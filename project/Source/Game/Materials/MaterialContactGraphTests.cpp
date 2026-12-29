// MAT-C2: pins the persistent Chaos contact graph backing thermal
// propagation. Fixtures use real simulating/colliding primitives — proximity
// is never the contact criterion here. World setup follows the proven
// hybrid-gravity-test idiom: transient world rooted by TStrongObjectPtr plus
// a registered FWorldContext (UWorld::Tick asserts without one).

#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialProfile.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/BoxComponent.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
	// RAII physics-enabled test world. Destruction order mirrors the proven
	// fixture: DestroyWorld first, then the world context.
	struct FCGTestWorld
	{
		TStrongObjectPtr<UWorld> World;

		explicit FCGTestWorld(const TCHAR* WorldName)
		{
			const UWorld::InitializationValues Settings = UWorld::InitializationValues()
				.AllowAudioPlayback(false)
				.CreatePhysicsScene(true)
				.CreateNavigation(false)
				.CreateAISystem(false)
				.ShouldSimulatePhysics(true);
			World.Reset(UWorld::CreateWorld(EWorldType::Game, false, WorldName,
				GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
			if (GEngine && World.IsValid())
			{
				FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
				Context.SetCurrentWorld(World.Get());
			}
		}

		~FCGTestWorld()
		{
			if (World.IsValid())
			{
				World->DestroyWorld(false);
				if (GEngine)
				{
					GEngine->DestroyWorldContext(World.Get());
				}
			}
		}

		UWorld* Get() const { return World.Get(); }
	};

	struct FCGTestBody
	{
		AActor* Actor = nullptr;
		UBoxComponent* Shape = nullptr;
		UMaterialStateComponent* Material = nullptr;
	};

	// Physics-enabled box; bSimulate=false gives an immovable static body.
	FCGTestBody CGSpawnBox(UWorld* World, const FVector& Location, float HalfExtentCm, bool bSimulate)
	{
		FCGTestBody Body;
		Body.Actor = World->SpawnActor<AActor>();
		Body.Shape = NewObject<UBoxComponent>(Body.Actor);
		Body.Actor->SetRootComponent(Body.Shape);
		Body.Shape->SetBoxExtent(FVector(HalfExtentCm));
		Body.Shape->SetMobility(EComponentMobility::Movable);
		Body.Shape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Body.Shape->SetCollisionObjectType(ECC_PhysicsBody);
		Body.Shape->SetCollisionResponseToAllChannels(ECR_Block);
		Body.Shape->RegisterComponent();
		Body.Actor->SetActorLocation(Location);
		if (bSimulate)
		{
			Body.Shape->SetSimulatePhysics(true);
		}
		Body.Material = NewObject<UMaterialStateComponent>(Body.Actor);
		Body.Actor->AddInstanceComponent(Body.Material);
		Body.Material->RegisterComponent();
		return Body;
	}

	void CGStepPhysics(UWorld* World, float Seconds)
	{
		constexpr float Dt = 1.f / 30.f;
		const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
		FPhysScene_Chaos* Scene = World->GetPhysicsScene();
		const FVector Gravity(0.f, 0.f, -981.f);
		for (int32 i = 0; i < Steps; ++i)
		{
			World->Tick(ELevelTick::LEVELTICK_All, Dt);
			if (Scene)
			{
				// Proven Runes-fixture idiom: World->Tick alone does not advance
				// the Chaos solver in a transient test world (MAT-C2 diagnosis:
				// steps froze at 1). Drive an explicit scene frame so resting
				// contacts stream every step.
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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactGraphHeatFlowTest, "Game.Materials.ContactGraph.HeatFlowsThroughActualContact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FContactGraphHeatFlowTest::RunTest(const FString&)
{
	FCGTestWorld Fixture(TEXT("CGHeatFlow"));
	UWorld* World = Fixture.Get();
	if (!TestNotNull(TEXT("Test world created"), World)) return false;

	UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
	if (!TestNotNull(TEXT("Thermal propagation subsystem exists"), Thermal)) return false;

	// 40 cm cubes with a 1 cm spawn overlap: the hot body rests on the cold
	// plate in a real Chaos resting contact.
	FCGTestBody Cold = CGSpawnBox(World, FVector(0.f, 0.f, 0.f), 20.f, false);
	FCGTestBody Hot = CGSpawnBox(World, FVector(0.f, 0.f, 39.f), 20.f, true);
	Cold.Material->Profile = MakeStoneProfile();
	Hot.Material->Profile = MakeStoneProfile();
	Hot.Material->Profile.Temperature_K = 900.f;
	Cold.Material->Profile.Temperature_K = Cold.Material->AmbientTemperatureK;

	Thermal->PropagateHeat(); // registers the Chaos sim callback before stepping
	CGStepPhysics(World, 0.5f);
	Thermal->PropagateHeat(); // drains the first contact batch into the graph

	const TArray<FMaterialContactEdgeView> Edges = Thermal->GetContactEdges();
	TestEqual(TEXT("exactly one material-material contact edge"), Edges.Num(), 1);
	if (Edges.Num() == 1)
	{
		TestTrue(TEXT("manifold area is the shared 40 cm face (0.16 m^2)"),
			FMath::IsNearlyEqual(Edges[0].AreaM2, 0.16f, 0.02f));
		TestTrue(TEXT("contact normal is vertical"), FMath::Abs(Edges[0].Normal.Z) > 0.99f);
	}

	// Авторитетная энергия — InternalEnergy_J: плато делают её единственным
	// согласованным источником истины, температура — производная.
	Hot.Material->ApplyHeatEnergy(0.f);
	Cold.Material->ApplyHeatEnergy(0.f);
	const float EnergyBefore = Hot.Material->Profile.InternalEnergy_J + Cold.Material->Profile.InternalEnergy_J;
	const auto EnergyClose = [](float A, float B) {
		return FMath::Abs(A - B) <= 1.e-4f * FMath::Max(FMath::Abs(A), FMath::Abs(B));
	};

	// Ten simulated seconds at the production tick rate, physics stepping in between.
	for (int32 Tick = 0; Tick < 40; ++Tick)
	{
		CGStepPhysics(World, 0.25f);
		Thermal->PropagateHeat();
	}

	const float EnergyAfter = Hot.Material->Profile.InternalEnergy_J + Cold.Material->Profile.InternalEnergy_J;
	TestTrue(TEXT("pair exchange conserves total internal energy"), EnergyClose(EnergyBefore, EnergyAfter));
	TestTrue(TEXT("cold stone heated above 400 K through the real contact"), Cold.Material->Profile.Temperature_K > 400.f);
	TestTrue(TEXT("heat flowed from hot to cold"), Hot.Material->Profile.Temperature_K > Cold.Material->Profile.Temperature_K);
	TestTrue(TEXT("hot stone did not heat itself up"), Hot.Material->Profile.Temperature_K <= 900.f);
	TestTrue(TEXT("stones stay solid while exchanging heat"),
		Hot.Material->Profile.Phase == EMaterialPhase::Solid && Cold.Material->Profile.Phase == EMaterialPhase::Solid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactGraphNoTransferWithoutContactTest, "Game.Materials.ContactGraph.NoTransferWithoutContact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FContactGraphNoTransferWithoutContactTest::RunTest(const FString&)
{
	FCGTestWorld Fixture(TEXT("CGNoContact"));
	UWorld* World = Fixture.Get();
	if (!TestNotNull(TEXT("Test world created"), World)) return false;

	UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
	if (!TestNotNull(TEXT("Thermal propagation subsystem exists"), Thermal)) return false;

	// Centers 150 uu apart — inside the retired 200 cm proximity radius, but a
	// 110 uu surface gap: the old pairwise scan would have coupled these bodies,
	// the Chaos graph must not.
	FCGTestBody Hot = CGSpawnBox(World, FVector(0.f, 0.f, 200.f), 20.f, true);
	FCGTestBody Cold = CGSpawnBox(World, FVector(150.f, 0.f, 200.f), 20.f, true);
	Hot.Material->Profile = MakeStoneProfile();
	Cold.Material->Profile = MakeStoneProfile();
	Hot.Material->Profile.Temperature_K = 900.f;
	Cold.Material->Profile.Temperature_K = Cold.Material->AmbientTemperatureK;

	Thermal->PropagateHeat();
	CGStepPhysics(World, 1.0f);
	Thermal->PropagateHeat();

	TestEqual(TEXT("no contact edge for bodies that are near but not touching"), Thermal->GetContactEdges().Num(), 0);

	Hot.Material->ApplyHeatEnergy(0.f);
	Cold.Material->ApplyHeatEnergy(0.f);
	const float EnergyBefore = Hot.Material->Profile.InternalEnergy_J + Cold.Material->Profile.InternalEnergy_J;
	const float HotBefore = Hot.Material->Profile.Temperature_K;
	const float ColdBefore = Cold.Material->Profile.Temperature_K;

	for (int32 Tick = 0; Tick < 20; ++Tick)
	{
		CGStepPhysics(World, 0.25f);
		Thermal->PropagateHeat();
	}

	const float EnergyAfter = Hot.Material->Profile.InternalEnergy_J + Cold.Material->Profile.InternalEnergy_J;
	TestTrue(TEXT("total internal energy unchanged without contact"),
		FMath::Abs(EnergyAfter - EnergyBefore) <= 1.e-4f * FMath::Max(FMath::Abs(EnergyBefore), FMath::Abs(EnergyAfter)));
	TestTrue(TEXT("hot body keeps its temperature"), FMath::IsNearlyEqual(Hot.Material->Profile.Temperature_K, HotBefore, 0.01f));
	TestTrue(TEXT("cold body stays at ambient"), FMath::IsNearlyEqual(Cold.Material->Profile.Temperature_K, ColdBefore, 0.01f));
	TestEqual(TEXT("graph still empty after five simulated seconds"), Thermal->GetContactEdges().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactGraphSeparationTest, "Game.Materials.ContactGraph.ContactEndsOnSeparation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FContactGraphSeparationTest::RunTest(const FString&)
{
	FCGTestWorld Fixture(TEXT("CGSeparation"));
	UWorld* World = Fixture.Get();
	if (!TestNotNull(TEXT("Test world created"), World)) return false;

	UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
	if (!TestNotNull(TEXT("Thermal propagation subsystem exists"), Thermal)) return false;

	FCGTestBody Cold = CGSpawnBox(World, FVector(0.f, 0.f, 0.f), 20.f, false);
	FCGTestBody Hot = CGSpawnBox(World, FVector(0.f, 0.f, 39.f), 20.f, true);
	Cold.Material->Profile = MakeStoneProfile();
	Hot.Material->Profile = MakeStoneProfile();
	Hot.Material->Profile.Temperature_K = 900.f;
	Cold.Material->Profile.Temperature_K = Cold.Material->AmbientTemperatureK;

	Thermal->PropagateHeat();
	CGStepPhysics(World, 0.5f);
	Thermal->PropagateHeat();
	TestEqual(TEXT("contact established while bodies touch"), Thermal->GetContactEdges().Num(), 1);

	// Exchange while the contact exists, then freeze the temperatures as the
	// post-separation baseline.
	for (int32 Tick = 0; Tick < 4; ++Tick)
	{
		CGStepPhysics(World, 0.25f);
		Thermal->PropagateHeat();
	}
	const float ColdBaseline = Cold.Material->Profile.Temperature_K;
	const float HotBaseline = Hot.Material->Profile.Temperature_K;
	TestTrue(TEXT("heat moved while the contact existed"), ColdBaseline > Cold.Material->AmbientTemperatureK);

	// Move the hot body far away laterally: no re-contact possible while it falls.
	Hot.Actor->SetActorLocation(FVector(5000.f, 0.f, 200.f), false, nullptr, ETeleportType::TeleportPhysics);
	for (int32 Tick = 0; Tick < 16; ++Tick)
	{
		CGStepPhysics(World, 0.25f);
		Thermal->PropagateHeat();
	}

	TestEqual(TEXT("contact edge removed after separation"), Thermal->GetContactEdges().Num(), 0);
	TestTrue(TEXT("cold body stops gaining energy once the contact is gone"),
		FMath::IsNearlyEqual(Cold.Material->Profile.Temperature_K, ColdBaseline, 0.01f));
	TestTrue(TEXT("hot body stops losing energy once the contact is gone"),
		FMath::IsNearlyEqual(Hot.Material->Profile.Temperature_K, HotBaseline, 0.01f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactGraphDedupTeardownTest, "Game.Materials.ContactGraph.NoDuplicatePairsAndCleanTeardown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FContactGraphDedupTeardownTest::RunTest(const FString&)
{
	FCGTestWorld Fixture(TEXT("CGDedupTeardown"));
	UWorld* World = Fixture.Get();
	if (!TestNotNull(TEXT("Test world created"), World)) return false;

	UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
	if (!TestNotNull(TEXT("Thermal propagation subsystem exists"), Thermal)) return false;

	// Static ground (no material component — its contacts must not become edges)
	// with a three-body tower on top. Small progressive xy offsets keep the
	// dynamic stack stable without breaking face contact.
	AActor* Ground = World->SpawnActor<AActor>();
	UBoxComponent* GroundShape = NewObject<UBoxComponent>(Ground);
	Ground->SetRootComponent(GroundShape);
	GroundShape->SetBoxExtent(FVector(200.f, 200.f, 20.f));
	GroundShape->SetMobility(EComponentMobility::Movable);
	GroundShape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	GroundShape->SetCollisionObjectType(ECC_PhysicsBody);
	GroundShape->SetCollisionResponseToAllChannels(ECR_Block);
	GroundShape->RegisterComponent();
	Ground->SetActorLocation(FVector(0.f, 0.f, -21.f));

	FCGTestBody A = CGSpawnBox(World, FVector(0.f, 0.f, 18.f), 20.f, true);
	FCGTestBody B = CGSpawnBox(World, FVector(2.f, 1.f, 57.f), 20.f, true);
	FCGTestBody C = CGSpawnBox(World, FVector(4.f, 2.f, 96.f), 20.f, true);
	A.Material->Profile = MakeStoneProfile();
	B.Material->Profile = MakeStoneProfile();
	C.Material->Profile = MakeStoneProfile();

	Thermal->PropagateHeat();
	CGStepPhysics(World, 0.5f);
	Thermal->PropagateHeat();

	const TArray<FMaterialContactEdgeView> Edges = Thermal->GetContactEdges();
	TestEqual(TEXT("stack exposes exactly two undirected contact pairs"), Edges.Num(), 2);
	int32 ABCount = 0;
	for (const FMaterialContactEdgeView& Edge : Edges)
	{
		const bool bAB = (Edge.A == A.Material && Edge.B == B.Material) || (Edge.A == B.Material && Edge.B == A.Material);
		const bool bBC = (Edge.A == B.Material && Edge.B == C.Material) || (Edge.A == C.Material && Edge.B == B.Material);
		TestTrue(TEXT("edge is A-B or B-C, never duplicated or transposed"), bAB || bBC);
		ABCount += bAB ? 1 : 0;
	}
	TestEqual(TEXT("A-B pair reported exactly once"), ABCount, 1);

	// Teardown: destroying the actors unregisters the bodies; the graph and the
	// registry must release them, and world teardown must not leave dangling state.
	World->DestroyActor(C.Actor);
	World->DestroyActor(B.Actor);
	World->DestroyActor(A.Actor);
	Thermal->PropagateHeat();
	TestEqual(TEXT("edges removed together with their bodies"), Thermal->GetContactEdges().Num(), 0);
	TestEqual(TEXT("body registry drained after actor destruction"), Thermal->GetRegisteredBodyCount(), 0);
	return true;
}
#endif
