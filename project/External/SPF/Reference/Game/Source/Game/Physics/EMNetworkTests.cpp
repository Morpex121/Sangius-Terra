// C1/EM1 gate tests. The six model tests run against the pure solver core
// (EMNetwork::SolveNetwork) with constructed edges and exact resistances; no
// physics involved. The integration test drives InjectCurrent through the
// REAL persistent contact graph, mirroring the proven green MAT-C2 fixture
// (MaterialContactGraphTests.cpp): scene-frame stepping, ++GFrameCounter,
// dt = 0.1, unique world names, explicit root components. Deliberate
// deviation from skill idiom 7: the transient world never BeginPlays —
// World->BeginPlay activated the engine Buoyancy tickable world subsystem
// and crashed World->Tick inside UnrealEditor-Buoyancy.dll
// (run-20261121-172529); the green fixture ticks safely without BeginPlay,
// and both subsystems are driven manually here (PropagateHeat/StepNetwork).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Physics/EMNetworkSubsystem.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Actor.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	// Two-node circuit helper: node 0 driven at SourceV, node 1 grounded,
	// one edge with A = 1 m^2 and L = 1 m, both nodes at SigmaSm. With fixed
	// endpoints the edge current is exact: I = G * SourceV.
	float EMNetworkTwoNodeCurrent(float SigmaSm, float SourceV)
	{
		TArray<EMNetwork::FEMNetworkNode> Nodes;
		Nodes.SetNum(2);
		Nodes[0].SigmaEffSm = SigmaSm;
		Nodes[0].bFixedPotential = true;
		Nodes[0].FixedPotentialV = SourceV;
		Nodes[1].SigmaEffSm = SigmaSm;
		Nodes[1].bFixedPotential = true;
		Nodes[1].FixedPotentialV = 0.f;

		TArray<EMNetwork::FEMNetworkEdge> Edges;
		EMNetwork::FEMNetworkEdge Edge;
		Edge.A = 0;
		Edge.B = 1;
		Edge.AreaM2 = 1.f;
		Edge.LengthM = 1.f;
		Edges.Add(Edge);

		const EMNetwork::FEMNetworkSolution Solution = EMNetwork::SolveNetwork(Nodes, Edges, TArray<float>());
		return Solution.EdgeCurrentA[0];
	}
}

// SeriesCircuit: R1 = 2 Ohm, R2 = 4 Ohm, V = 12 V -> I = 2 A, drops 4 V / 8 V.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMNetworkSeriesCircuitTest, "Game.Physics.EM.SeriesCircuit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMNetworkSeriesCircuitTest::RunTest(const FString& Parameters)
{
	using namespace EMNetwork; // function-scope only (unity-blob rule)

	TArray<FEMNetworkNode> Nodes;
	Nodes.SetNum(3);
	for (FEMNetworkNode& Node : Nodes)
	{
		Node.SigmaEffSm = 1.f; // G = A/L, exact resistances from geometry
	}
	Nodes[0].bFixedPotential = true;
	Nodes[0].FixedPotentialV = 12.f; // source
	Nodes[2].bFixedPotential = true;
	Nodes[2].FixedPotentialV = 0.f;  // ground

	TArray<FEMNetworkEdge> Edges;
	FEMNetworkEdge R1;
	R1.A = 0; R1.B = 1; R1.AreaM2 = 1.f; R1.LengthM = 2.f; // G = 0.5 S -> R = 2 Ohm
	FEMNetworkEdge R2;
	R2.A = 1; R2.B = 2; R2.AreaM2 = 1.f; R2.LengthM = 4.f; // G = 0.25 S -> R = 4 Ohm
	Edges.Add(R1);
	Edges.Add(R2);

	const FEMNetworkSolution Solution = SolveNetwork(Nodes, Edges, TArray<float>());

	TestEqual(TEXT("source node potential"), Solution.PotentialV[0], 12.f, 1e-3f);
	TestEqual(TEXT("middle node potential"), Solution.PotentialV[1], 8.f, 1e-3f);
	TestEqual(TEXT("ground node potential"), Solution.PotentialV[2], 0.f, 1e-3f);
	TestEqual(TEXT("drop across R1"), Solution.PotentialV[0] - Solution.PotentialV[1], 4.f, 1e-3f);
	TestEqual(TEXT("drop across R2"), Solution.PotentialV[1] - Solution.PotentialV[2], 8.f, 1e-3f);
	TestEqual(TEXT("series current through R1"), Solution.EdgeCurrentA[0], 2.f, 1e-3f);
	TestEqual(TEXT("series current through R2"), Solution.EdgeCurrentA[1], 2.f, 1e-3f);
	return true;
}

// ParallelCircuit: R1 = 2 Ohm, R2 = 4 Ohm, V = 12 V -> I1 = 6 A, I2 = 3 A, sum 9 A.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMNetworkParallelCircuitTest, "Game.Physics.EM.ParallelCircuit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMNetworkParallelCircuitTest::RunTest(const FString& Parameters)
{
	using namespace EMNetwork;

	TArray<FEMNetworkNode> Nodes;
	Nodes.SetNum(2);
	Nodes[0].SigmaEffSm = 1.f;
	Nodes[0].bFixedPotential = true;
	Nodes[0].FixedPotentialV = 12.f;
	Nodes[1].SigmaEffSm = 1.f;
	Nodes[1].bFixedPotential = true;
	Nodes[1].FixedPotentialV = 0.f;

	// Two distinct edges between the same pair = parallel resistors.
	TArray<FEMNetworkEdge> Edges;
	FEMNetworkEdge R1;
	R1.A = 0; R1.B = 1; R1.AreaM2 = 1.f; R1.LengthM = 2.f; // R = 2 Ohm
	FEMNetworkEdge R2;
	R2.A = 0; R2.B = 1; R2.AreaM2 = 1.f; R2.LengthM = 4.f; // R = 4 Ohm
	Edges.Add(R1);
	Edges.Add(R2);

	const FEMNetworkSolution Solution = SolveNetwork(Nodes, Edges, TArray<float>());

	TestEqual(TEXT("branch current I1"), Solution.EdgeCurrentA[0], 6.f, 1e-3f);
	TestEqual(TEXT("branch current I2"), Solution.EdgeCurrentA[1], 3.f, 1e-3f);
	TestEqual(TEXT("total current"), Solution.EdgeCurrentA[0] + Solution.EdgeCurrentA[1], 9.f, 1e-3f);
	return true;
}

// NodeConservation: star with one ungrounded free center, three fixed leaves
// (6 V / 3 V / 0 V), G = 1 S each, 1 A injected. A star converges in one
// Gauss-Seidel sweep, so Kirchhoff holds to float precision at 1e-6.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMNetworkNodeConservationTest, "Game.Physics.EM.NodeConservation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMNetworkNodeConservationTest::RunTest(const FString& Parameters)
{
	using namespace EMNetwork;

	TArray<FEMNetworkNode> Nodes;
	Nodes.SetNum(4);
	for (FEMNetworkNode& Node : Nodes)
	{
		Node.SigmaEffSm = 1.f;
	}
	// Node 0: free center. Leaves 1..3 fixed.
	Nodes[1].bFixedPotential = true; Nodes[1].FixedPotentialV = 6.f;
	Nodes[2].bFixedPotential = true; Nodes[2].FixedPotentialV = 3.f;
	Nodes[3].bFixedPotential = true; Nodes[3].FixedPotentialV = 0.f; // grounded leaf

	TArray<FEMNetworkEdge> Edges;
	for (int32 Leaf = 1; Leaf <= 3; ++Leaf)
	{
		FEMNetworkEdge Edge;
		Edge.A = 0; Edge.B = Leaf; Edge.AreaM2 = 1.f; Edge.LengthM = 1.f; // G = 1 S
		Edges.Add(Edge);
	}

	TArray<float> Injection;
	Injection.Init(0.f, 4);
	Injection[0] = 1.f; // 1 A into the free center

	const FEMNetworkSolution Solution = SolveNetwork(Nodes, Edges, Injection);

	TestEqual(TEXT("center potential (6+3+0+1)/3"), Solution.PotentialV[0], 10.f / 3.f, 1e-6f);
	TestEqual(TEXT("Kirchhoff residual at ungrounded center"), Solution.NodeResidualA[0], 0.f, 1e-6f);

	// Sum of center->leaf currents equals the injected current.
	float OutSum = 0.f;
	for (int32 EdgeIndex = 0; EdgeIndex < Edges.Num(); ++EdgeIndex)
	{
		OutSum += Solution.EdgeCurrentA[EdgeIndex];
	}
	TestEqual(TEXT("sum I_out = I_in at ungrounded node"), OutSum, 1.f, 1e-6f);
	TestEqual(TEXT("grounded leaf stays at 0 V"), Solution.PotentialV[3], 0.f, 1e-6f);
	return true;
}

// PhaseConductivity: explicit (Water, Phase) table. Identical circuits, liquid
// water vs ice: current ratio must exceed 1e4 (table gives 1e6).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMNetworkPhaseConductivityTest, "Game.Physics.EM.PhaseConductivity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMNetworkPhaseConductivityTest::RunTest(const FString& Parameters)
{
	using namespace EMNetwork;

	TestEqual(TEXT("PhaseFactor Water+Liquid"), PhaseFactor(EMaterialType::Water, EMaterialPhase::Liquid), 1.f, 1e-9f);
	TestEqual(TEXT("PhaseFactor Water+Solid (ice)"), PhaseFactor(EMaterialType::Water, EMaterialPhase::Solid), 1e-6f, 1e-12f);
	TestEqual(TEXT("PhaseFactor Stone+Solid"), PhaseFactor(EMaterialType::Stone, EMaterialPhase::Solid), 1.f, 1e-9f);

	FMaterialProfile WaterProfile = MakeWaterProfile();
	WaterProfile.ElectricalConductivity = 1.f;
	WaterProfile.Phase = EMaterialPhase::Liquid;
	FMaterialProfile IceProfile = MakeIceProfile();
	IceProfile.ElectricalConductivity = 1.f;
	IceProfile.Phase = EMaterialPhase::Solid;

	const float SigmaWater = EffectiveSigma(WaterProfile, 0.5f);
	const float SigmaIce = EffectiveSigma(IceProfile, 0.5f);
	TestTrue(TEXT("ice conductivity is positive but tiny"), SigmaIce > 0.f && SigmaIce < SigmaWater);

	const float CurrentWater = EMNetworkTwoNodeCurrent(SigmaWater, 12.f);
	const float CurrentIce = EMNetworkTwoNodeCurrent(SigmaIce, 12.f);
	TestTrue(TEXT("ice branch still conducts"), CurrentIce > 0.f);
	TestTrue(TEXT("water/ice current ratio > 1e4"), CurrentWater / CurrentIce > 1e4f);
	return true;
}

// HumidityConductivity: HumidityFactor = 0.1 + 0.9*h, monotone growth of the
// solved current for humidity 0 -> 0.5 -> 1.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMNetworkHumidityConductivityTest, "Game.Physics.EM.HumidityConductivity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMNetworkHumidityConductivityTest::RunTest(const FString& Parameters)
{
	using namespace EMNetwork;

	TestEqual(TEXT("HumidityFactor dry"), HumidityFactor(0.f), 0.1f, 1e-6f);
	TestEqual(TEXT("HumidityFactor mid"), HumidityFactor(0.5f), 0.55f, 1e-6f);
	TestEqual(TEXT("HumidityFactor wet"), HumidityFactor(1.f), 1.f, 1e-6f);

	const FMaterialProfile IronProfile = MakeIronProfile();
	const float SigmaDry = EffectiveSigma(IronProfile, 0.f);
	const float SigmaMid = EffectiveSigma(IronProfile, 0.5f);
	const float SigmaWet = EffectiveSigma(IronProfile, 1.f);
	TestTrue(TEXT("sigma monotone in humidity"), SigmaDry < SigmaMid && SigmaMid < SigmaWet);

	const float CurrentDry = EMNetworkTwoNodeCurrent(SigmaDry, 12.f);
	const float CurrentMid = EMNetworkTwoNodeCurrent(SigmaMid, 12.f);
	const float CurrentWet = EMNetworkTwoNodeCurrent(SigmaWet, 12.f);
	TestTrue(TEXT("current monotone in humidity"), CurrentDry < CurrentMid && CurrentMid < CurrentWet);
	TestEqual(TEXT("wet/dry current ratio = 10"), CurrentWet / CurrentDry, 10.f, 1e-3f);
	return true;
}

// ChargeRelaxation: 1000 injection steps, tau = eps/sigma = 0.1 s. Canonical
// model dQ/dt = I - Q/tau has steady state Q = I*tau = 0.1 C. TEST CHANGED:
// it pinned the splitting artifact I*dt/(1-exp(-dt/tau)) = 0.158198 (relax-
// then-inject), while the model's inject-then-decay split produced
// I*dt*exp(-dt/tau)/(1-exp(-dt/tau)) = 0.058198 — difference exactly I*dt =
// 0.1, both wrong vs I*tau. InjectAndRelaxCharge is the exact affine step, so
// the steady state is I*tau at any dt (LOG-36 p.1: test pinned a defect).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMNetworkChargeRelaxationTest, "Game.Physics.EM.ChargeRelaxation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMNetworkChargeRelaxationTest::RunTest(const FString& Parameters)
{
	using namespace EMNetwork;

	FEMNetworkNode Dielectric;
	Dielectric.SigmaEffSm = 7.0832e-9f; // tau = eps0*80/sigma = 0.1 s
	Dielectric.EpsilonR = 80.f;

	const float InjectA = 1.f;
	const float Dt = 0.1f;
	float Charge = 0.f;
	float MaxCharge = 0.f;
	for (int32 Step = 0; Step < 1000; ++Step)
	{
		Charge = InjectAndRelaxCharge(Charge, InjectA, Dielectric, Dt);
		MaxCharge = FMath::Max(MaxCharge, Charge);
	}
	// Canonical steady state Q = I*tau = 1 A * 0.1 s = 0.1 C.
	TestEqual(TEXT("steady-state bounded charge"), Charge, 0.1f, 1e-3f);
	TestTrue(TEXT("charge never exceeds bound"), MaxCharge < 0.2f);
	TestTrue(TEXT("relaxation prevents 100 C accumulation"), Charge < 1.f);

	// Exact integration means the steady state is dt-independent: half the
	// step size must converge to the same I*tau (splitting schemes do not).
	float FineCharge = 0.f;
	for (int32 Step = 0; Step < 2000; ++Step)
	{
		FineCharge = InjectAndRelaxCharge(FineCharge, InjectA, Dielectric, Dt * 0.5f);
	}
	TestEqual(TEXT("steady state independent of dt"), FineCharge, 0.1f, 1e-3f);

	// Metal class: tau -> 0, charge drains fully each step.
	FEMNetworkNode Conductor;
	Conductor.bConductor = true;
	Conductor.SigmaEffSm = 1.f;
	TestEqual(TEXT("conductor drains charge"), RelaxCharge(5.f, Conductor, Dt), 0.f, 1e-6f);

	// Perfect dielectric (sigma = 0): tau -> inf, charge held.
	FEMNetworkNode Insulator;
	Insulator.SigmaEffSm = 0.f;
	Insulator.EpsilonR = 2.f;
	TestEqual(TEXT("insulator holds charge"), RelaxCharge(5.f, Insulator, Dt), 5.f, 1e-6f);
	return true;
}

// ---------------------------------------------------------------------------
// Integration: InjectCurrent flows through the REAL contact graph.
// Fixture idioms applied (green MAT-C2 reference, FCGTestWorld/CGSpawnBox):
// (1) explicit scene frame SetUpForFrame/StartFrame/WaitPhysScenes/EndFrame
// plus WaitSolverTasks so the Chaos solver actually steps, (2) ++GFrameCounter
// before each tick, (3) fixed dt = 0.1, (6) unique world name per run,
// (8) every spawned actor has an explicit root component configured BEFORE
// RegisterComponent. Idiom 7 is deliberately NOT applied: no NotifyBeginPlay
// and no World->BeginPlay on the transient world — BeginPlay activates the
// engine Buoyancy UTickableWorldSubsystem, whose game-thread Tick crashed
// this fixture inside UnrealEditor-Buoyancy.dll (run-20261121-172529); the
// green fixture never BeginPlays and ticks safely. The EM/thermal subsystems
// are driven manually instead (StepNetwork/PropagateHeat). Idiom 4 (no-op
// PreSolve override) lives in the thermal sim callback (Materials zone);
// idiom 5 (ULocalPlayer) is conditional: no player/controller is needed here.
// ---------------------------------------------------------------------------

namespace
{
	// RAII physics-enabled test world mirroring the proven green fixture:
	// explicit InitializationValues, TStrongObjectPtr root, registered
	// FWorldContext, DestroyWorld before DestroyWorldContext. No BeginPlay.
	struct FEMNetworkWorldFixture
	{
		TStrongObjectPtr<UWorld> World;

		bool Create()
		{
			// Idiom 6: unique world name (NAME_None is fatal).
			const FName WorldName(*FString::Printf(TEXT("EMNetworkWorld_%s"), *FGuid::NewGuid().ToString()));
			const UWorld::InitializationValues Settings = UWorld::InitializationValues()
				.AllowAudioPlayback(false)
				.CreatePhysicsScene(true)
				.CreateNavigation(false)
				.CreateAISystem(false)
				.ShouldSimulatePhysics(true);
			World.Reset(UWorld::CreateWorld(EWorldType::Game, false, WorldName,
				GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
			if (!World.IsValid())
			{
				return false;
			}
			if (GEngine)
			{
				FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
				Context.SetCurrentWorld(World.Get());
			}
			return true;
		}

		void TickWorld(float Dt)
		{
			UWorld* W = World.Get();
			FChaosScene* Scene = W->GetPhysicsScene();
			const FVector Gravity(0.f, 0.f, -981.f);
			// Idiom 2: timers tick only once per session without this.
			++GFrameCounter;
			W->Tick(LEVELTICK_All, Dt);
			if (Scene)
			{
				// Idiom 1 (green-fixture order): bare World->Tick does not step
				// the Chaos solver; drive an explicit scene frame afterwards.
				Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
				Scene->StartFrame();
				Scene->WaitPhysScenes();
				Scene->EndFrame();
				Scene->WaitSolverTasks();
			}
		}

		void Destroy()
		{
			if (World.IsValid())
			{
				World->DestroyWorld(false);
				if (GEngine)
				{
					GEngine->DestroyWorldContext(World.Get());
				}
				World.Reset();
			}
		}
	};

	// Idiom 8 (green-fixture idiom): fresh Movable UBoxComponent configured
	// BEFORE RegisterComponent — valid physics body setup from the start, no
	// SetStaticMesh-on-static-mobility warning. MaterialStateComponent::
	// OnRegister feeds the thermal body registry (no explicit re-register).
	AActor* EMNetworkSpawnBlock(UWorld* World, const FVector& Location, const FVector& HalfExtentCm, const FMaterialProfile& Profile, bool bSimulate, bool bWithMaterial)
	{
		AActor* Block = World->SpawnActor<AActor>();
		if (!Block)
		{
			return nullptr;
		}
		UBoxComponent* Shape = NewObject<UBoxComponent>(Block);
		Block->SetRootComponent(Shape);
		Shape->SetBoxExtent(HalfExtentCm);
		Shape->SetMobility(EComponentMobility::Movable);
		Shape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Shape->SetCollisionObjectType(ECC_PhysicsBody);
		Shape->SetCollisionResponseToAllChannels(ECR_Block);
		Shape->RegisterComponent();
		Block->SetActorLocation(Location);
		if (bSimulate)
		{
			Shape->SetSimulatePhysics(true);
		}
		if (bWithMaterial)
		{
			UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Block);
			Material->Profile = Profile;
			Block->AddInstanceComponent(Material);
			Material->RegisterComponent();
		}
		return Block;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMNetworkContactGraphCurrentTest, "Game.Physics.EM.ContactGraphCurrent", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMNetworkContactGraphCurrentTest::RunTest(const FString& Parameters)
{
	FEMNetworkWorldFixture Fixture;
	if (!Fixture.Create())
	{
		AddError(TEXT("failed to create transient test world"));
		return false;
	}
	UWorld* World = Fixture.World.Get();
	UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
	UEMNetworkSubsystem* EMNetwork = World->GetSubsystem<UEMNetworkSubsystem>();
	if (!Thermal || !EMNetwork)
	{
		AddError(TEXT("material/EM world subsystems missing"));
		Fixture.Destroy();
		return false;
	}

	// Static floor slab (no material node), top surface at z = 0:
	// 20 m x 20 m x 1 m box centered half a meter below the origin.
	AActor* Floor = EMNetworkSpawnBlock(World, FVector(0.f, 0.f, -50.f), FVector(1000.f, 1000.f, 50.f), MakeStoneProfile(), false, false);
	if (!Floor)
	{
		AddError(TEXT("floor spawn failed"));
		Fixture.Destroy();
		return false;
	}

	// Vertical stack of 1 m cubes, faces touching, gravity presses the
	// contacts: Soil (ground sink) -> Copper -> Iron (injection node).
	FMaterialProfile SoilProfile = MakeStoneProfile();
	SoilProfile.MaterialName = FName(TEXT("Soil"));
	SoilProfile.ElectricalConductivity = 1.f;
	AActor* Soil = EMNetworkSpawnBlock(World, FVector(0.f, 0.f, 50.f), FVector(50.f), SoilProfile, true, true);
	AActor* Copper = EMNetworkSpawnBlock(World, FVector(0.f, 0.f, 150.f), FVector(50.f), MakeCopperProfile(), true, true);
	AActor* Iron = EMNetworkSpawnBlock(World, FVector(0.f, 0.f, 250.f), FVector(50.f), MakeIronProfile(), true, true);
	if (!Soil || !Copper || !Iron)
	{
		AddError(TEXT("stack spawn failed"));
		Fixture.Destroy();
		return false;
	}

	// Green-fixture idiom: PropagateHeat registers the Chaos sim callback
	// before stepping and drains contact batches into the graph afterwards.
	// The world never BeginPlays (Buoyancy crash fix), so no subsystem timer
	// does this for us.
	Thermal->PropagateHeat();

	// Idiom 3: fixed dt = 0.1. Settle the stack so resting contacts enter the
	// persistent graph (sleeping contacts included).
	const float Dt = 0.1f;
	for (int32 Step = 0; Step < 40; ++Step)
	{
		Fixture.TickWorld(Dt);
	}
	Thermal->PropagateHeat();

	if (Thermal->GetRegisteredBodyCount() < 3)
	{
		AddError(FString::Printf(TEXT("contact graph registered only %d bodies"), Thermal->GetRegisteredBodyCount()));
		Fixture.Destroy();
		return false;
	}

	UMaterialStateComponent* SoilMaterial = Soil->FindComponentByClass<UMaterialStateComponent>();
	UMaterialStateComponent* CopperMaterial = Copper->FindComponentByClass<UMaterialStateComponent>();
	UMaterialStateComponent* IronMaterial = Iron->FindComponentByClass<UMaterialStateComponent>();
	const TArray<FMaterialContactEdgeView> Edges = Thermal->GetContactEdges();
	auto HasContact = [&Edges](const UMaterialStateComponent* X, const UMaterialStateComponent* Y)
	{
		for (const FMaterialContactEdgeView& Edge : Edges)
		{
			if ((Edge.A == X && Edge.B == Y) || (Edge.A == Y && Edge.B == X))
			{
				return Edge.AreaM2 > 0.f;
			}
		}
		return false;
	};
	if (!HasContact(IronMaterial, CopperMaterial) || !HasContact(CopperMaterial, SoilMaterial))
	{
		AddError(FString::Printf(TEXT("stack contacts missing from graph (edges=%d)"), Edges.Num()));
		Fixture.Destroy();
		return false;
	}

	// Long injection window: only the manual StepNetwork calls below consume
	// it (no BeginPlay -> no subsystem timer), so the source cannot expire
	// mid-assertion.
	EMNetwork->InjectCurrent(Iron, 2.f, 100.f);
	for (int32 Step = 0; Step < 10; ++Step)
	{
		Fixture.TickWorld(Dt);
		Thermal->PropagateHeat();
		EMNetwork->StepNetwork(Dt);
	}

	// Series path Iron -> Copper -> Soil(ground): the full 2 A must flow
	// through both real contacts; Soil is pinned to 0 V.
	const float IronCopperCurrent = EMNetwork->GetContactCurrent(Iron, Copper);
	const float CopperSoilCurrent = EMNetwork->GetContactCurrent(Copper, Soil);
	const float SoilPotential = EMNetwork->GetNodePotential(Soil);
	const float CopperPotential = EMNetwork->GetNodePotential(Copper);
	const float IronPotential = EMNetwork->GetNodePotential(Iron);

	TestEqual(TEXT("current through real Iron-Copper contact"), IronCopperCurrent, 2.f, 0.05f);
	TestEqual(TEXT("current through real Copper-Soil contact"), CopperSoilCurrent, 2.f, 0.05f);
	TestEqual(TEXT("Soil node grounded at 0 V"), SoilPotential, 0.f, 1e-3f);
	TestTrue(TEXT("Copper node rises above ground"), CopperPotential > 0.05f);
	TestTrue(TEXT("Iron node above Copper"), IronPotential > CopperPotential);

	Fixture.Destroy();
	return true;
}
