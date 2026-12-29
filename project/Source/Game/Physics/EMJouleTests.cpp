// C3/EM2 gate tests: Joule heating P = G*dV^2 -> enthalpy through
// ApplyHeatEnergy(E/2) per endpoint body (grounded bodies included), impulse
// E = R*Integral(I^2 dt), the analytical thermal seam (the SI ledger does not
// track heat, LOG-21), the MAT-H1 fusion plateau and FI2 oxidation through
// the EXISTING UMaterialContactReactions path (no parallel oxidation).
//
// Fixture: the green EMNetworkTests.cpp pattern (MAT-C2 reference) — explicit
// scene frames, ++GFrameCounter, dt = 0.1, unique world names, explicit root
// components, NO World->BeginPlay (Buoyancy crash, run-20261121-172529).
// Contacts are settled once with PropagateHeat; the energy phase then calls
// StepNetwork only, so thermal propagation/dissipation cannot contaminate
// the joule/enthalpy seam. Contact area comes from the Chaos manifold, so
// tests measure the real resistance with a probe step and deliver exact
// energy instead of assuming the nominal geometry value. Profiles are set
// explicitly (asset enthalpy fields may be zero until reimport — data, not
// code).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Physics/EMNetworkSubsystem.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialContactReactions.h"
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
	// RAII physics-enabled test world (green EMNetworkWorldFixture pattern,
	// EMJoule-prefixed for unity-blob uniqueness). No BeginPlay anywhere.
	struct FEMJouleFixture
	{
		TStrongObjectPtr<UWorld> World;
		UThermalPropagationSubsystem* Thermal = nullptr;
		UEMNetworkSubsystem* EM = nullptr;
		UMaterialContactReactions* Reactions = nullptr;

		bool Create()
		{
			// Idiom 6: unique world name (NAME_None is fatal).
			const FName WorldName(*FString::Printf(TEXT("EMJouleWorld_%s"), *FGuid::NewGuid().ToString()));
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
			Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
			EM = World->GetSubsystem<UEMNetworkSubsystem>();
			Reactions = World->GetSubsystem<UMaterialContactReactions>();
			return Thermal && EM && Reactions;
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
				// Idiom 1: bare World->Tick does not step the Chaos solver.
				Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
				Scene->StartFrame();
				Scene->WaitPhysScenes();
				Scene->EndFrame();
				Scene->WaitSolverTasks();
			}
		}

		// Idiom 8: fresh Movable UBoxComponent configured BEFORE
		// RegisterComponent; explicit root so the spawn transform survives.
		// MassKg <= 0 keeps the component's volume-derived fallback.
		AActor* SpawnBlock(const FVector& Location, const FVector& HalfExtentCm, const FMaterialProfile& Profile, bool bSimulate, bool bWithMaterial, float MassKg)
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
				Material->MassKg = MassKg;
				Block->AddInstanceComponent(Material);
				Material->RegisterComponent();
			}
			return Block;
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

	// Explicit resistor profile: sigma in S/m at humidity 1, explicit phase
	// specific heats (never exercises the legacy fallback), no oxidation.
	FMaterialProfile EMJouleResistorProfile(FName Name, float SigmaSm, float SpecificHeatJkgK)
	{
		FMaterialProfile Profile = MakeStoneProfile();
		Profile.MaterialName = Name;
		Profile.ElectricalConductivity = SigmaSm;
		Profile.HeatCapacity_JkgK = SpecificHeatJkgK;
		Profile.SpecificHeatSolid_JkgK = SpecificHeatJkgK;
		Profile.SpecificHeatLiquid_JkgK = SpecificHeatJkgK;
		Profile.bCanOxidize = false;
		return Profile;
	}

	// Green-fixture idiom: PropagateHeat registers the Chaos sim callback and
	// drains contact batches into the persistent graph. Settle the stack so
	// resting contacts (sleeping included) are in the graph; afterwards the
	// energy phase needs no further world ticks or propagation.
	bool EMJouleSettle(FEMJouleFixture& Fixture, int32 ExpectedBodies)
	{
		Fixture.Thermal->PropagateHeat();
		for (int32 Step = 0; Step < 40; ++Step)
		{
			Fixture.TickWorld(0.1f);
		}
		Fixture.Thermal->PropagateHeat();
		return Fixture.Thermal->GetRegisteredBodyCount() >= ExpectedBodies;
	}

	bool EMJouleHasContact(FEMJouleFixture& Fixture, const UMaterialStateComponent* X, const UMaterialStateComponent* Y)
	{
		const TArray<FMaterialContactEdgeView> Edges = Fixture.Thermal->GetContactEdges();
		for (const FMaterialContactEdgeView& Edge : Edges)
		{
			if ((Edge.A == X && Edge.B == Y) || (Edge.A == Y && Edge.B == X))
			{
				return Edge.AreaM2 > 0.f;
			}
		}
		return false;
	}

	UMaterialStateComponent* EMJouleMaterial(AActor* Actor)
	{
		return Actor ? Actor->FindComponentByClass<UMaterialStateComponent>() : nullptr;
	}
}

// ---------------------------------------------------------------------------
// JouleHeating: I = 2 A through R = 2 Ohm for t = 0.5 s -> E = I^2*R*t = 4 J.
// Model p.1 splits the edge energy EQUALLY: 2 J per endpoint body, grounded
// Soil included. With m = 0.01 kg and c = 400 J/(kg*K) each body rises
// 0.5 K; the spec's 1 K is the sum over both endpoint bodies (energy never
// vanishes into ground). R is measured with a probe step because the contact
// area comes from the Chaos manifold; the delivery time t = E/P is then
// exact (0.5 s at the nominal R = 2 Ohm).
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMJouleHeatingTest, "Game.Physics.EM.JouleHeating", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMJouleHeatingTest::RunTest(const FString& Parameters)
{
	FEMJouleFixture Fixture;
	if (!Fixture.Create())
	{
		AddError(TEXT("failed to create transient test world"));
		return false;
	}

	// Static floor slab without a material node; 1 m cubes stacked face to
	// face: Soil (ground sink, pinned 0 V) -> Iron (injection node). Nominal
	// sigma 0.5 S/m both, A = 1 m^2, L = 1 m -> G = 0.5 S, R = 2 Ohm.
	AActor* Floor = Fixture.SpawnBlock(FVector(0.f, 0.f, -50.f), FVector(1000.f, 1000.f, 50.f), MakeStoneProfile(), false, false, 0.f);
	AActor* Soil = Fixture.SpawnBlock(FVector(0.f, 0.f, 50.f), FVector(50.f), EMJouleResistorProfile(FName(TEXT("Soil")), 0.5f, 400.f), true, true, 0.01f);
	AActor* Iron = Fixture.SpawnBlock(FVector(0.f, 0.f, 150.f), FVector(50.f), EMJouleResistorProfile(FName(TEXT("Iron")), 0.5f, 400.f), true, true, 0.01f);
	if (!Floor || !Soil || !Iron || !EMJouleSettle(Fixture, 2))
	{
		AddError(TEXT("stack spawn/settle failed"));
		Fixture.Destroy();
		return false;
	}
	UMaterialStateComponent* IronMaterial = EMJouleMaterial(Iron);
	UMaterialStateComponent* SoilMaterial = EMJouleMaterial(Soil);
	if (!EMJouleHasContact(Fixture, IronMaterial, SoilMaterial))
	{
		AddError(TEXT("Iron-Soil contact missing from graph"));
		Fixture.Destroy();
		return false;
	}

	Fixture.EM->SetAmbientHumidity(1.f);
	Fixture.EM->InjectCurrent(Iron, 2.f, 100.f);

	// Probe step (negligible energy): measure the real contact resistance.
	Fixture.EM->StepNetwork(1e-4f);
	const float CurrentA = Fixture.EM->GetContactCurrent(Iron, Soil);
	const float DeltaV = Fixture.EM->GetNodePotential(Iron) - Fixture.EM->GetNodePotential(Soil);
	TestEqual(TEXT("series current equals injected 2 A"), CurrentA, 2.f, 0.02f);
	const float ResistanceOhm = DeltaV / FMath::Max(CurrentA, 1e-6f);
	TestTrue(TEXT("contact resistance near nominal 2 Ohm"), ResistanceOhm > 0.5f && ResistanceOhm < 8.f);
	const float PowerW = CurrentA * DeltaV; // = G*dV^2 = I^2*R

	// Deliver exactly E = 4 J over t = E/P. Probe heat is baked into the
	// temperature baseline; the statistics restart at zero.
	Fixture.EM->ResetJouleStatistics();
	const float T0Iron = IronMaterial->Profile.Temperature_K;
	const float T0Soil = SoilMaterial->Profile.Temperature_K;
	const float TargetJ = 4.f;
	const float TimeNeededS = TargetJ / FMath::Max(PowerW, 1e-6f);
	const int32 FullTicks = FMath::FloorToInt(TimeNeededS / 0.1f);
	for (int32 Step = 0; Step < FullTicks; ++Step)
	{
		Fixture.EM->StepNetwork(0.1f);
	}
	const float RemainderS = TimeNeededS - static_cast<float>(FullTicks) * 0.1f;
	if (RemainderS > 1e-6f)
	{
		Fixture.EM->StepNetwork(RemainderS);
	}

	TestEqual(TEXT("total Joule energy E = I^2*R*t = 4 J"), Fixture.EM->GetTotalJouleEnergyJ(), TargetJ, 0.04f);
	TestEqual(TEXT("injected body receives E/2 = 2 J"), Fixture.EM->GetBodyJouleEnergyJ(Iron), 2.f, 0.02f);
	TestEqual(TEXT("grounded body receives E/2 = 2 J"), Fixture.EM->GetBodyJouleEnergyJ(Soil), 2.f, 0.02f);
	TestTrue(TEXT("last-tick statistic positive"), Fixture.EM->GetLastTickJouleEnergyJ() > 0.f);

	const float DTIron = IronMaterial->Profile.Temperature_K - T0Iron;
	const float DTSoil = SoilMaterial->Profile.Temperature_K - T0Soil;
	TestEqual(TEXT("dT injected body = (E/2)/(m*c) = 0.5 K"), DTIron, 0.5f, 0.005f);
	TestEqual(TEXT("dT grounded body = (E/2)/(m*c) = 0.5 K"), DTSoil, 0.5f, 0.005f);
	TestEqual(TEXT("sum dT over both bodies = E/(m*c) = 1 K"), DTIron + DTSoil, 1.f, 0.01f);

	Fixture.Destroy();
	return true;
}

// ---------------------------------------------------------------------------
// JouleImpulseEnergy: E = R*Integral(I^2 dt). 2 A for 0.2 s then 4 A for
// 0.1 s -> E = R*(4*0.2 + 16*0.1) = 2.4*R, NOT the average-current shortcut
// R*(avg I)^2*t = 0.64*R. Sigma 1 S/m keeps the nominal R = 1 Ohm and the
// node potentials <= 4 V. The probe source window equals the probe dt, so it
// expires exactly and the phase injections start clean.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMJouleImpulseEnergyTest, "Game.Physics.EM.JouleImpulseEnergy", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMJouleImpulseEnergyTest::RunTest(const FString& Parameters)
{
	FEMJouleFixture Fixture;
	if (!Fixture.Create())
	{
		AddError(TEXT("failed to create transient test world"));
		return false;
	}

	AActor* Floor = Fixture.SpawnBlock(FVector(0.f, 0.f, -50.f), FVector(1000.f, 1000.f, 50.f), MakeStoneProfile(), false, false, 0.f);
	AActor* Soil = Fixture.SpawnBlock(FVector(0.f, 0.f, 50.f), FVector(50.f), EMJouleResistorProfile(FName(TEXT("Soil")), 1.f, 400.f), true, true, 0.01f);
	AActor* Iron = Fixture.SpawnBlock(FVector(0.f, 0.f, 150.f), FVector(50.f), EMJouleResistorProfile(FName(TEXT("Iron")), 1.f, 400.f), true, true, 0.01f);
	if (!Floor || !Soil || !Iron || !EMJouleSettle(Fixture, 2))
	{
		AddError(TEXT("stack spawn/settle failed"));
		Fixture.Destroy();
		return false;
	}
	UMaterialStateComponent* IronMaterial = EMJouleMaterial(Iron);
	UMaterialStateComponent* SoilMaterial = EMJouleMaterial(Soil);
	if (!EMJouleHasContact(Fixture, IronMaterial, SoilMaterial))
	{
		AddError(TEXT("Iron-Soil contact missing from graph"));
		Fixture.Destroy();
		return false;
	}

	Fixture.EM->SetAmbientHumidity(1.f);
	// Probe: window == dt, so RemainingS hits exactly 0 and the source is
	// removed before the impulse phases (0.2f = 2*0.1f exactly in float).
	Fixture.EM->InjectCurrent(Iron, 2.f, 1e-4f);
	Fixture.EM->StepNetwork(1e-4f);
	const float ProbeCurrentA = Fixture.EM->GetContactCurrent(Iron, Soil);
	const float ProbeDeltaV = Fixture.EM->GetNodePotential(Iron) - Fixture.EM->GetNodePotential(Soil);
	const float ResistanceOhm = ProbeDeltaV / FMath::Max(ProbeCurrentA, 1e-6f);
	TestTrue(TEXT("contact resistance near nominal 1 Ohm"), ResistanceOhm > 0.25f && ResistanceOhm < 3.f);
	Fixture.EM->ResetJouleStatistics();

	// Analytical oracle independent of the heating code path: |dV*I|*dt.
	float OracleJ = 0.f;
	auto StepAndAccumulate = [&Fixture, &OracleJ, Iron, Soil]()
	{
		Fixture.EM->StepNetwork(0.1f);
		const float EdgeCurrentA = Fixture.EM->GetContactCurrent(Iron, Soil);
		const float EdgeDeltaV = Fixture.EM->GetNodePotential(Iron) - Fixture.EM->GetNodePotential(Soil);
		OracleJ += FMath::Abs(EdgeCurrentA * EdgeDeltaV) * 0.1f;
	};

	// Phase 1: 2 A for exactly 0.2 s (two ticks, then the source expires).
	Fixture.EM->InjectCurrent(Iron, 2.f, 0.2f);
	StepAndAccumulate();
	StepAndAccumulate();
	const float Phase1J = Fixture.EM->GetTotalJouleEnergyJ();
	// Phase 2: 4 A for exactly 0.1 s (one tick).
	Fixture.EM->InjectCurrent(Iron, 4.f, 0.1f);
	StepAndAccumulate();

	const float ExpectedJ = ResistanceOhm * (4.f * 0.2f + 16.f * 0.1f); // 2.4*R
	TestEqual(TEXT("impulse energy E = R*Integral(I^2 dt)"), Fixture.EM->GetTotalJouleEnergyJ(), ExpectedJ, 0.01f * ExpectedJ);
	TestEqual(TEXT("phase 1 energy = R*4*0.2"), Phase1J, ResistanceOhm * 0.8f, 0.01f * ResistanceOhm * 0.8f);
	TestEqual(TEXT("last tick (4 A) energy = R*16*0.1"), Fixture.EM->GetLastTickJouleEnergyJ(), ResistanceOhm * 1.6f, 0.01f * ResistanceOhm * 1.6f);
	TestEqual(TEXT("electrical oracle sum |dV*I|*dt matches statistics"), Fixture.EM->GetTotalJouleEnergyJ(), OracleJ, 0.01f * OracleJ);
	TestTrue(TEXT("I^2 integral beats the (avg I)^2 shortcut"), Fixture.EM->GetTotalJouleEnergyJ() > 1.5f * (ResistanceOhm * 0.64f));

    Fixture.EM->InjectCurrent(Iron,2.f,.025f);
    Fixture.EM->StepNetwork(.1f);
    TestEqual(TEXT("25 ms pulse heats only its active interval"),
        Fixture.EM->GetLastTickJouleEnergyJ(),ResistanceOhm*.1f,ResistanceOhm*.001f);
    Fixture.EM->StepNetwork(.1f);
    TestEqual(TEXT("short source is not replayed"),Fixture.EM->GetLastTickJouleEnergyJ(),0.f);

	Fixture.Destroy();
	return true;
}

// ---------------------------------------------------------------------------
// ThermalSeamConservation: three bodies, two edges. Sum E_electr computed
// analytically from the solved potentials and currents (|dV*I|*dt per edge)
// must equal the energy delivered through ApplyHeatEnergy — both the public
// joule statistics and m*c*dT per body (1%). The SI ledger does not track
// heat (LOG-21), so this analytical seam is the conservation gate. The
// grounded Soil body must receive its share: energy never vanishes.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMJouleThermalSeamTest, "Game.Physics.EM.ThermalSeamConservation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMJouleThermalSeamTest::RunTest(const FString& Parameters)
{
	FEMJouleFixture Fixture;
	if (!Fixture.Create())
	{
		AddError(TEXT("failed to create transient test world"));
		return false;
	}

	AActor* Floor = Fixture.SpawnBlock(FVector(0.f, 0.f, -50.f), FVector(1000.f, 1000.f, 50.f), MakeStoneProfile(), false, false, 0.f);
	AActor* Soil = Fixture.SpawnBlock(FVector(0.f, 0.f, 50.f), FVector(50.f), EMJouleResistorProfile(FName(TEXT("Soil")), 0.5f, 400.f), true, true, 0.01f);
	AActor* Copper = Fixture.SpawnBlock(FVector(0.f, 0.f, 150.f), FVector(50.f), EMJouleResistorProfile(FName(TEXT("Copper")), 0.5f, 400.f), true, true, 0.01f);
	AActor* Iron = Fixture.SpawnBlock(FVector(0.f, 0.f, 250.f), FVector(50.f), EMJouleResistorProfile(FName(TEXT("Iron")), 0.5f, 400.f), true, true, 0.01f);
	if (!Floor || !Soil || !Copper || !Iron || !EMJouleSettle(Fixture, 3))
	{
		AddError(TEXT("stack spawn/settle failed"));
		Fixture.Destroy();
		return false;
	}
	UMaterialStateComponent* IronMaterial = EMJouleMaterial(Iron);
	UMaterialStateComponent* CopperMaterial = EMJouleMaterial(Copper);
	UMaterialStateComponent* SoilMaterial = EMJouleMaterial(Soil);
	if (!EMJouleHasContact(Fixture, IronMaterial, CopperMaterial) || !EMJouleHasContact(Fixture, CopperMaterial, SoilMaterial))
	{
		AddError(TEXT("stack contacts missing from graph"));
		Fixture.Destroy();
		return false;
	}

	Fixture.EM->SetAmbientHumidity(1.f);
	Fixture.EM->InjectCurrent(Iron, 2.f, 100.f);
	const float T0Iron = IronMaterial->Profile.Temperature_K;
	const float T0Copper = CopperMaterial->Profile.Temperature_K;
	const float T0Soil = SoilMaterial->Profile.Temperature_K;

	float OracleJ = 0.f;
	for (int32 Step = 0; Step < 10; ++Step)
	{
		Fixture.EM->StepNetwork(0.1f);
		const float IronCopperCurrentA = Fixture.EM->GetContactCurrent(Iron, Copper);
		const float CopperSoilCurrentA = Fixture.EM->GetContactCurrent(Copper, Soil);
		const float IronV = Fixture.EM->GetNodePotential(Iron);
		const float CopperV = Fixture.EM->GetNodePotential(Copper);
		const float SoilV = Fixture.EM->GetNodePotential(Soil);
		const float TickJ = (FMath::Abs((IronV - CopperV) * IronCopperCurrentA) + FMath::Abs((CopperV - SoilV) * CopperSoilCurrentA)) * 0.1f;
		OracleJ += TickJ;
		TestEqual(TEXT("per-tick statistic equals electrical input |dV*I|*dt"), Fixture.EM->GetLastTickJouleEnergyJ(), TickJ, 0.01f * TickJ + 1e-6f);
	}

	TestTrue(TEXT("current actually flowed"), OracleJ > 0.f);
	TestEqual(TEXT("sum E_electr = sum E_thermal (statistics, 1%)"), Fixture.EM->GetTotalJouleEnergyJ(), OracleJ, 0.01f * OracleJ);
	const float BodySumJ = Fixture.EM->GetBodyJouleEnergyJ(Iron) + Fixture.EM->GetBodyJouleEnergyJ(Copper) + Fixture.EM->GetBodyJouleEnergyJ(Soil);
	TestEqual(TEXT("per-body accumulation sums to edge energy (1%)"), BodySumJ, OracleJ, 0.01f * OracleJ);
	TestTrue(TEXT("grounded body received heat (energy does not vanish)"), Fixture.EM->GetBodyJouleEnergyJ(Soil) > 0.f);

	// Enthalpy seam: m*c*dT per body equals the received joules. No phase
	// change here (dT <= 2 K, melting points >= 1357 K), c explicit 400.
	const float MassKg = 0.01f;
	const float SpecificHeat = 400.f;
	const float DTIron = IronMaterial->Profile.Temperature_K - T0Iron;
	const float DTCopper = CopperMaterial->Profile.Temperature_K - T0Copper;
	const float DTSoil = SoilMaterial->Profile.Temperature_K - T0Soil;
	const float IronReceivedJ = Fixture.EM->GetBodyJouleEnergyJ(Iron);
	const float CopperReceivedJ = Fixture.EM->GetBodyJouleEnergyJ(Copper);
	const float SoilReceivedJ = Fixture.EM->GetBodyJouleEnergyJ(Soil);
	TestEqual(TEXT("iron m*c*dT = received J (1%)"), MassKg * SpecificHeat * DTIron, IronReceivedJ, 0.01f * IronReceivedJ + 1e-6f);
	TestEqual(TEXT("copper m*c*dT = received J (1%)"), MassKg * SpecificHeat * DTCopper, CopperReceivedJ, 0.01f * CopperReceivedJ + 1e-6f);
	TestEqual(TEXT("soil m*c*dT = received J (1%)"), MassKg * SpecificHeat * DTSoil, SoilReceivedJ, 0.01f * SoilReceivedJ + 1e-6f);
	TestEqual(TEXT("sum m*c*dT = sum E_electr (1%)"), MassKg * SpecificHeat * (DTIron + DTCopper + DTSoil), OracleJ, 0.01f * OracleJ);

	Fixture.Destroy();
	return true;
}

// ---------------------------------------------------------------------------
// PhasePlateau: ice at t_melt driven by Joule heat through a real contact.
// The MAT-H1 plateau lives inside ApplyHeatEnergy: T stands at 273.15 K and
// Phase stays Solid until LatentHeatFusion is fully absorbed, then T rises
// as Liquid. Profile is explicit (no asset dependency). Ice is Water class
// (grounded); its sigma_eff = 2e5 S/m * 1e-6 (ice phase factor) = 0.2 S/m at
// humidity 1, matching the iron partner so G = 0.2*A/L. m = 0.001 kg ->
// 334 J latent into the ice body; loops are statistics-driven, so they are
// robust to the manifold contact area and the potential clamp.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMJoulePhasePlateauTest, "Game.Physics.EM.PhasePlateau", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMJoulePhasePlateauTest::RunTest(const FString& Parameters)
{
	FEMJouleFixture Fixture;
	if (!Fixture.Create())
	{
		AddError(TEXT("failed to create transient test world"));
		return false;
	}

	FMaterialProfile IceProfile = MakeIceProfile();
	IceProfile.MaterialName = FName(TEXT("Ice"));
	IceProfile.Temperature_K = 273.15f;
	IceProfile.Phase = EMaterialPhase::Solid;
	IceProfile.MeltingPoint_K = 273.15f;
	IceProfile.BoilingPoint_K = 373.15f;
	IceProfile.HeatCapacity_JkgK = 2090.f;
	IceProfile.SpecificHeatSolid_JkgK = 2090.f;
	IceProfile.SpecificHeatLiquid_JkgK = 4186.f;
	IceProfile.LatentHeatFusion_JPerKg = 334000.f;
	IceProfile.LatentHeatVaporization_JPerKg = 2260000.f;
	IceProfile.ElectricalConductivity = 2e5f; // * 1e-6 ice phase factor = 0.2 S/m

	AActor* Floor = Fixture.SpawnBlock(FVector(0.f, 0.f, -50.f), FVector(1000.f, 1000.f, 50.f), MakeStoneProfile(), false, false, 0.f);
	AActor* Ice = Fixture.SpawnBlock(FVector(0.f, 0.f, 50.f), FVector(50.f), IceProfile, true, true, 0.001f);
	AActor* Iron = Fixture.SpawnBlock(FVector(0.f, 0.f, 150.f), FVector(50.f), EMJouleResistorProfile(FName(TEXT("Iron")), 0.2f, 400.f), true, true, 0.01f);
	if (!Floor || !Ice || !Iron || !EMJouleSettle(Fixture, 2))
	{
		AddError(TEXT("stack spawn/settle failed"));
		Fixture.Destroy();
		return false;
	}
	UMaterialStateComponent* IceMaterial = EMJouleMaterial(Ice);
	UMaterialStateComponent* IronMaterial = EMJouleMaterial(Iron);
	if (!EMJouleHasContact(Fixture, IronMaterial, IceMaterial))
	{
		AddError(TEXT("Iron-Ice contact missing from graph"));
		Fixture.Destroy();
		return false;
	}

	Fixture.EM->SetAmbientHumidity(1.f);
	Fixture.EM->InjectCurrent(Iron, 2.f, 500.f);

	const float IceMassKg = 0.001f;
	const float LatentJ = IceMassKg * 334000.f; // 334 J into the ice body

	// Phase 1: deliver half the latent heat; T must stand at t_melt.
	float MaxPlateauT = 0.f;
	int32 Steps = 0;
	while (Fixture.EM->GetBodyJouleEnergyJ(Ice) < 0.5f * LatentJ && Steps < 5000)
	{
		Fixture.EM->StepNetwork(0.1f);
		MaxPlateauT = FMath::Max(MaxPlateauT, IceMaterial->Profile.Temperature_K);
		++Steps;
	}
	TestTrue(TEXT("half the latent heat delivered"), Fixture.EM->GetBodyJouleEnergyJ(Ice) >= 0.5f * LatentJ);
	TestEqual(TEXT("T stands at t_melt during the plateau"), IceMaterial->Profile.Temperature_K, 273.15f, 0.01f);
	TestTrue(TEXT("T never left t_melt during the plateau"), MaxPlateauT <= 273.16f);
	TestTrue(TEXT("phase stays Solid on the fusion plateau"), IceMaterial->GetPhase() == EMaterialPhase::Solid);
	TestTrue(TEXT("iron partner actually heated"), IronMaterial->Profile.Temperature_K > 293.5f);

	// Phase 2: past the full latent heat + 50 J sensible -> Liquid, T rises.
	while (Fixture.EM->GetBodyJouleEnergyJ(Ice) < LatentJ + 50.f && Steps < 10000)
	{
		Fixture.EM->StepNetwork(0.1f);
		++Steps;
	}
	TestTrue(TEXT("full latent heat plus sensible energy delivered"), Fixture.EM->GetBodyJouleEnergyJ(Ice) >= LatentJ + 50.f);
	TestTrue(TEXT("phase becomes Liquid after the plateau"), IceMaterial->GetPhase() == EMaterialPhase::Liquid);
	TestTrue(TEXT("T rises after the plateau"), IceMaterial->Profile.Temperature_K > 274.15f);

	Fixture.Destroy();
	return true;
}

// ---------------------------------------------------------------------------
// JouleTriggersOxidation: bCanOxidize iron heated by current through a real
// water contact oxidizes via the EXISTING FI2 path
// (UMaterialContactReactions::RegisterMaterial + ProcessContacts). No
// parallel oxidation is invented here. Iron is driven to ~900 K; the water
// body receives the equal half and stays liquid (dT ~ 58 K < 80 K to boil).
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMJouleOxidationTest, "Game.Physics.EM.JouleTriggersOxidation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMJouleOxidationTest::RunTest(const FString& Parameters)
{
	FEMJouleFixture Fixture;
	if (!Fixture.Create())
	{
		AddError(TEXT("failed to create transient test world"));
		return false;
	}

	FMaterialProfile WaterProfile = MakeWaterProfile();
	WaterProfile.ElectricalConductivity = 0.5f;
	FMaterialProfile IronProfile = MakeIronProfile(); // bCanOxidize = true
	IronProfile.ElectricalConductivity = 0.5f;
	IronProfile.HeatCapacity_JkgK = 400.f;
	IronProfile.SpecificHeatSolid_JkgK = 400.f;

	AActor* Floor = Fixture.SpawnBlock(FVector(0.f, 0.f, -50.f), FVector(1000.f, 1000.f, 50.f), MakeStoneProfile(), false, false, 0.f);
	AActor* Water = Fixture.SpawnBlock(FVector(0.f, 0.f, 50.f), FVector(50.f), WaterProfile, true, true, 0.01f);
	AActor* Iron = Fixture.SpawnBlock(FVector(0.f, 0.f, 150.f), FVector(50.f), IronProfile, true, true, 0.01f);
	if (!Floor || !Water || !Iron || !EMJouleSettle(Fixture, 2))
	{
		AddError(TEXT("stack spawn/settle failed"));
		Fixture.Destroy();
		return false;
	}
	UMaterialStateComponent* IronMaterial = EMJouleMaterial(Iron);
	UMaterialStateComponent* WaterMaterial = EMJouleMaterial(Water);
	if (!EMJouleHasContact(Fixture, IronMaterial, WaterMaterial))
	{
		AddError(TEXT("Iron-Water contact missing from graph"));
		Fixture.Destroy();
		return false;
	}

	// Existing FI2 registration path; the world never BeginPlays, so the
	// reaction tick is driven manually below (fixture idiom).
	Fixture.Reactions->RegisterMaterial(IronMaterial);
	Fixture.Reactions->RegisterMaterial(WaterMaterial);
	TestEqual(TEXT("iron starts unoxidized"), IronMaterial->Profile.OxidationLevel, 0.f, 1e-6f);

	Fixture.EM->SetAmbientHumidity(1.f);
	Fixture.EM->InjectCurrent(Iron, 5.f, 500.f);
	int32 Steps = 0;
	while (IronMaterial->Profile.Temperature_K < 900.f && Steps < 2000)
	{
		Fixture.EM->StepNetwork(0.1f);
		++Steps;
	}
	TestTrue(TEXT("Joule heating raised iron to 900 K"), IronMaterial->Profile.Temperature_K >= 900.f);
	TestTrue(TEXT("iron received joules"), Fixture.EM->GetBodyJouleEnergyJ(Iron) > 0.f);
	TestTrue(TEXT("water partner stays liquid"), WaterMaterial->GetPhase() == EMaterialPhase::Liquid);

	// Existing contact-reaction path drives oxidation of the hot metal.
	for (int32 ReactionStep = 0; ReactionStep < 5; ++ReactionStep)
	{
		Fixture.Reactions->ProcessContacts();
	}
	TestTrue(TEXT("hot iron oxidized via existing contact-reaction path"), IronMaterial->Profile.OxidationLevel > 0.f);

	Fixture.Destroy();
	return true;
}

