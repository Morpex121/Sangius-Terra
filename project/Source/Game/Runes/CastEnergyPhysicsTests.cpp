// OWNER FEATURE 14 refinement + FEATURE 19: cast energy is REAL MATERIAL PHYSICS.
//
// CastEnergyPhysicsModel (pure values): the per-school cost reads the enthalpy
// model (Fire ignite / Ice freeze incl. latent fusion) and the FFieldState delta
// (Gravity work, Life/Death/Chaos/... per kg, charge*voltage, Void price); the
// budget maps to Joules (1 unit = 1 kJ) and R10 affords one wood branch.
//
// LightningMeltsMetal (world): Lightning InjectCurrent -> EM network Joule heat
// I^2*R*t -> ApplyHeatEnergy -> enthalpy -> t_melt + latent fusion -> molten metal.
// The impulse amperes are calibrated from the resonance-derived physics budget
// (RunePhysicsTuning::CastPhysicsLightningAmperes): high resonance melts iron,
// low resonance only heats it. Emergent from conductivity/cp/t_melt/latent, not
// scripted. Fixture mirrors the green EMJouleTests pattern (explicit scene frames,
// ++GFrameCounter, dt = 0.1, unique world names, NO World->BeginPlay).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Runes/RunePhysicsTypes.h"
#include "Physics/EMNetworkSubsystem.h"
#include "Physics/ChemTuning.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialContactReactions.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Materials/MaterialProfile.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Actor.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	// Unity-blob: CastPhys* prefix for every file-local helper.
	constexpr float CastPhysIronMassKg = 0.01f;
	constexpr float CastPhysIronCpSolid = 449.f;
	constexpr float CastPhysIronCpLiquid = 820.f;
	constexpr float CastPhysIronLatentFusion = 247000.f; // J/kg (iron, literature)
	constexpr float CastPhysIronMeltK = 1811.f;

	// RAII physics-enabled test world (green EMJoule fixture pattern). No BeginPlay.
	struct FCastPhysFixture
	{
		TStrongObjectPtr<UWorld> World;
		UThermalPropagationSubsystem* Thermal = nullptr;
		UEMNetworkSubsystem* EM = nullptr;
		UMaterialContactReactions* Reactions = nullptr;

		bool Create()
		{
			const FName WorldName(*FString::Printf(TEXT("CastPhysWorld_%s"), *FGuid::NewGuid().ToString()));
			const UWorld::InitializationValues Settings = UWorld::InitializationValues()
				.AllowAudioPlayback(false)
				.CreatePhysicsScene(true)
				.CreateNavigation(false)
				.CreateAISystem(false)
				.ShouldSimulatePhysics(true);
			World.Reset(UWorld::CreateWorld(EWorldType::Game, false, WorldName,
				GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
			if (!World.IsValid()) { return false; }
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
			++GFrameCounter;
			W->Tick(LEVELTICK_All, Dt);
			if (Scene)
			{
				Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
				Scene->StartFrame();
				Scene->WaitPhysScenes();
				Scene->EndFrame();
				Scene->WaitSolverTasks();
			}
		}

		AActor* SpawnBlock(const FVector& Location, const FVector& HalfExtentCm,
			const FMaterialProfile& Profile, bool bSimulate, bool bWithMaterial, float MassKg)
		{
			AActor* Block = World->SpawnActor<AActor>();
			if (!Block) { return nullptr; }
			UBoxComponent* Shape = NewObject<UBoxComponent>(Block);
			Block->SetRootComponent(Shape);
			Shape->SetBoxExtent(HalfExtentCm);
			Shape->SetMobility(EComponentMobility::Movable);
			Shape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Shape->SetCollisionObjectType(ECC_PhysicsBody);
			Shape->SetCollisionResponseToAllChannels(ECR_Block);
			Shape->RegisterComponent();
			Block->SetActorLocation(Location);
			if (bSimulate) { Shape->SetSimulatePhysics(true); }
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
				if (GEngine) { GEngine->DestroyWorldContext(World.Get()); }
				World.Reset();
			}
		}
	};

	FMaterialProfile CastPhysResistorProfile(FName Name, float SigmaSm, float Cp)
	{
		FMaterialProfile Profile = MakeStoneProfile();
		Profile.MaterialName = Name;
		Profile.ElectricalConductivity = SigmaSm;
		Profile.HeatCapacity_JkgK = Cp;
		Profile.SpecificHeatSolid_JkgK = Cp;
		Profile.SpecificHeatLiquid_JkgK = Cp;
		Profile.bCanOxidize = false;
		return Profile;
	}

	// Iron with explicit enthalpy fields (asset fields may be zero until reimport —
	// data, not code): cp solid/liquid + latent fusion give a real fusion plateau.
	FMaterialProfile CastPhysIronMeltProfile()
	{
		FMaterialProfile Profile = MakeIronProfile();
		Profile.ElectricalConductivity = 0.5f; // S/m at humidity 1 (game-scale network)
		Profile.HeatCapacity_JkgK = CastPhysIronCpSolid;
		Profile.SpecificHeatSolid_JkgK = CastPhysIronCpSolid;
		Profile.SpecificHeatLiquid_JkgK = CastPhysIronCpLiquid;
		Profile.LatentHeatFusion_JPerKg = CastPhysIronLatentFusion;
		Profile.MeltingPoint_K = CastPhysIronMeltK;
		Profile.bCanOxidize = false; // isolate the melt seam from FI2 oxidation
		return Profile;
	}

	bool CastPhysSettle(FCastPhysFixture& Fixture, int32 ExpectedBodies)
	{
		Fixture.Thermal->PropagateHeat();
		for (int32 Step = 0; Step < 40; ++Step) { Fixture.TickWorld(0.1f); }
		Fixture.Thermal->PropagateHeat();
		return Fixture.Thermal->GetRegisteredBodyCount() >= ExpectedBodies;
	}

	bool CastPhysHasContact(FCastPhysFixture& Fixture, const UMaterialStateComponent* X, const UMaterialStateComponent* Y)
	{
		const TArray<FMaterialContactEdgeView> Edges = Fixture.Thermal->GetContactEdges();
		for (const FMaterialContactEdgeView& Edge : Edges)
		{
			if ((Edge.A == X && Edge.B == Y) || (Edge.A == Y && Edge.B == X)) { return Edge.AreaM2 > 0.f; }
		}
		return false;
	}

	UMaterialStateComponent* CastPhysMaterial(AActor* Actor)
	{
		return Actor ? Actor->FindComponentByClass<UMaterialStateComponent>() : nullptr;
	}

	// Energy (J) the iron body must absorb to reach t_melt AND fully fuse:
	// m*cp_s*(t_melt - T0) + m*LatentFusion. Below this -> heating/partial, not molten.
	float CastPhysIronMeltEnergyJ()
	{
		return CastPhysIronMassKg * (CastPhysIronCpSolid * (CastPhysIronMeltK - 293.15f) + CastPhysIronLatentFusion);
	}

	struct FCastPhysLightningResult
	{
		bool bSetupOk = false;
		EMaterialPhase Phase = EMaterialPhase::Solid;
		float TemperatureK = 0.f;
		float SolidFraction = 1.f;
		float BodyJouleJ = 0.f;
		float ResistanceOhm = 0.f;
		float Amperes = 0.f;
	};

	FCastPhysLightningResult CastPhysRunLightning(const TCHAR* WorldName, float Resonance)
	{
		FCastPhysLightningResult Result;
		FCastPhysFixture Fixture;
		if (!Fixture.Create()) { return Result; }

		AActor* Floor = Fixture.SpawnBlock(FVector(0.f, 0.f, -50.f), FVector(1000.f, 1000.f, 50.f), MakeStoneProfile(), false, false, 0.f);
		AActor* Soil = Fixture.SpawnBlock(FVector(0.f, 0.f, 50.f), FVector(50.f), CastPhysResistorProfile(FName(TEXT("Soil")), 0.5f, 400.f), true, true, CastPhysIronMassKg);
		AActor* Iron = Fixture.SpawnBlock(FVector(0.f, 0.f, 150.f), FVector(50.f), CastPhysIronMeltProfile(), true, true, CastPhysIronMassKg);
		if (!Floor || !Soil || !Iron || !CastPhysSettle(Fixture, 2))
		{
			Fixture.Destroy();
			return Result;
		}
		UMaterialStateComponent* IronMaterial = CastPhysMaterial(Iron);
		UMaterialStateComponent* SoilMaterial = CastPhysMaterial(Soil);
		if (!CastPhysHasContact(Fixture, IronMaterial, SoilMaterial))
		{
			Fixture.Destroy();
			return Result;
		}

		Fixture.EM->SetAmbientHumidity(1.f);
		// Probe step: measure the real contact resistance (manifold area), negligible heat.
		Fixture.EM->InjectCurrent(Iron, 2.f, 1e-4f);
		Fixture.EM->StepNetwork(1e-4f);
		const float ProbeCurrentA = Fixture.EM->GetContactCurrent(Iron, Soil);
		const float ProbeDeltaV = Fixture.EM->GetNodePotential(Iron) - Fixture.EM->GetNodePotential(Soil);
		Result.ResistanceOhm = ProbeDeltaV / FMath::Max(ProbeCurrentA, 1e-6f);
		Fixture.EM->ResetJouleStatistics();

		// Calibrated lightning impulse: amperes from the resonance physics budget.
		Result.Amperes = RunePhysicsTuning::CastPhysicsLightningAmperes(Resonance);
		Fixture.EM->InjectCurrent(Iron, Result.Amperes, RunePhysicsTuning::CastPhysLightningImpulseSeconds);
		// Two half-steps consume the 0.1 s impulse window exactly.
		Fixture.EM->StepNetwork(0.05f);
		Fixture.EM->StepNetwork(0.05f);

		Result.Phase = IronMaterial->GetPhase();
		Result.TemperatureK = IronMaterial->Profile.Temperature_K;
		Result.SolidFraction = IronMaterial->Profile.SolidFraction;
		Result.BodyJouleJ = Fixture.EM->GetBodyJouleEnergyJ(Iron);
		Result.bSetupOk = true;
		Fixture.Destroy();
		return Result;
	}
}

// ---------------------------------------------------------------------------
// Pure physics-energy model: no world needed.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastEnergyPhysicsModelTest,
	"Game.Runes.CastEnergyPhysicsModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastEnergyPhysicsModelTest::RunTest(const FString& Parameters)
{
	using namespace RunePhysicsTuning; // test-local alias only; no file-scope using

	const FMaterialProfile Wood = MakeWoodProfile();
	const FMaterialProfile Stone = MakeStoneProfile();
	const FMaterialProfile Water = MakeWaterProfile();
	const FMaterialProfile Iron = MakeIronProfile();

	// Fire cost is the enthalpy to ignition: m*cp*(450 - T0) for a solid below melt.
	const float WoodFireJ = CastPhysFireEnergyJ(Wood, 1.f, 293.15f);
	TestEqual(TEXT("fire energy = m*cp*(T_ignition - T0)"), WoodFireJ,
		1700.f * (ChemTuning::WoodIgnitionTemperatureK - 293.15f), 1.f);
	TestTrue(TEXT("fire energy positive"), WoodFireJ > 0.f);

	// Ice on liquid water includes the latent fusion plateau + sensible cooling.
	const float WaterIceJ = CastPhysIceEnergyJ(Water, 1.f, 293.15f);
	const float WaterCpLiquid = Water.GetSpecificHeatForPhase(EMaterialPhase::Liquid);
	const float ExpectedIceJ = Water.LatentHeatFusion_JPerKg + WaterCpLiquid * (293.15f - Water.MeltingPoint_K);
	TestEqual(TEXT("ice energy = latent fusion + sensible cooling to freeze"), WaterIceJ, ExpectedIceJ, 0.01f * ExpectedIceJ);
	TestTrue(TEXT("ice energy exceeds latent alone (sensible included)"), WaterIceJ > Water.LatentHeatFusion_JPerKg);

	// Reference penetration toll: wood cheaper than stone; R10 affords one branch.
	const float WoodCost = RuneCastEnergyCost(Wood);
	const float StoneCost = RuneCastEnergyCost(Stone);
	TestTrue(TEXT("wood cheaper to penetrate than stone"), WoodCost < StoneCost);
	TestTrue(TEXT("R10 budget affords one wood hit but not two"),
		CastEnergyBudget(10.f) >= WoodCost && CastEnergyBudget(10.f) < 2.f * WoodCost);
	TestTrue(TEXT("R100 budget affords at least three wood hits"), CastEnergyBudget(100.f) >= 3.f * WoodCost);
	TestEqual(TEXT("fire school toll equals the reference toll"), RuneCastEnergyCost(EElement::Fire, Wood), WoodCost, 0.01f);

	// Budget units map to Joules (1 unit = 1 kJ).
	TestEqual(TEXT("wood toll in Joules = units * 1000"), WoodCost * CastEnergyJoulesPerUnit,
		CastPhysFireEnergyJ(Wood, CastPhysReferenceMassKg(Wood), DefaultAmbientTemperatureK), 1.f);

	// Field-delta schools price their channel in Joules.
	FFieldState Current;
	FFieldState Delta;
	Delta.Gravity = FVector(0.f, 0.f, -10.f);
	TestEqual(TEXT("gravity work = m*|g|*d"), RuneCastEnergyCostJ(EElement::Gravity, Iron, Current, Delta, 2.f), 20.f, 0.01f);

	FFieldState ChargeDelta;
	ChargeDelta.Charge = 5.f;
	Current.ElectricPotential = 100.f;
	TestEqual(TEXT("charge energy = dQ * V"), RuneCastEnergyCostJ(EElement::None, Iron, Current, ChargeDelta, 1.f), 500.f, 0.01f);

	FFieldState LifeDelta;
	LifeDelta.LifeForce = 0.5f;
	TestEqual(TEXT("life energy = m*dLifeForce*coeff"), RuneCastEnergyCostJ(EElement::Life, Iron, Current, LifeDelta, 2.f),
		2.f * 0.5f * CastPhysLifeEnergyJPerKg, 0.01f);

	FFieldState VoidDelta;
	VoidDelta.Void = 3.f;
	TestEqual(TEXT("void price = dVoid*coeff (LOG-43)"), RuneCastEnergyCostJ(EElement::None, Iron, Current, VoidDelta, 1.f),
		3.f * CastPhysVoidEnergyJPerUnit, 0.01f);

	// Lightning calibration grows with resonance.
	TestTrue(TEXT("lightning amperes grow with resonance"),
		CastPhysicsLightningAmperes(100.f) > CastPhysicsLightningAmperes(10.f));
	TestTrue(TEXT("lightning amperes positive"), CastPhysicsLightningAmperes(10.f) > 0.f);
	return true;
}

// ---------------------------------------------------------------------------
// FEATURE 19: lightning melts metal at sufficient resonance; only heats at low.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastPhysLightningMeltsMetalTest,
	"Game.Runes.LightningMeltsMetal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastPhysLightningMeltsMetalTest::RunTest(const FString& Parameters)
{
	const FCastPhysLightningResult High = CastPhysRunLightning(TEXT("CastPhysMeltHighR"), 100.f);
	const FCastPhysLightningResult Low = CastPhysRunLightning(TEXT("CastPhysMeltLowR"), 10.f);
	if (!TestTrue(TEXT("high-R fixture setup"), High.bSetupOk) ||
		!TestTrue(TEXT("low-R fixture setup"), Low.bSetupOk))
	{
		return false;
	}
	TestTrue(TEXT("high-R contact resistance near nominal 2 Ohm"), High.ResistanceOhm > 0.5f && High.ResistanceOhm < 8.f);
	TestTrue(TEXT("low-R contact resistance near nominal 2 Ohm"), Low.ResistanceOhm > 0.5f && Low.ResistanceOhm < 8.f);

	const float MeltJ = CastPhysIronMeltEnergyJ();

	// Sufficient resonance: Joule heat reaches t_melt + latent fusion -> molten.
	TestTrue(TEXT("high-R lightning delivers at least the melt energy"), High.BodyJouleJ >= MeltJ);
	TestTrue(TEXT("high-R iron becomes Liquid (molten)"), High.Phase == EMaterialPhase::Liquid);
	TestTrue(TEXT("high-R iron reaches t_melt"), High.TemperatureK >= CastPhysIronMeltK);
	TestTrue(TEXT("high-R iron fully fused (SolidFraction 0)"), High.SolidFraction <= 0.001f);

	// Insufficient resonance: only heating, NOT melting.
	TestTrue(TEXT("low-R lightning delivers less than the melt energy"), Low.BodyJouleJ < MeltJ);
	TestTrue(TEXT("low-R iron stays Solid (not molten)"), Low.Phase == EMaterialPhase::Solid);
	TestTrue(TEXT("low-R iron was heated above ambient"), Low.TemperatureK > 294.15f);
	TestTrue(TEXT("low-R iron stays mostly solid"), Low.SolidFraction > 0.5f);

	// Higher resonance couples more Joule energy into the body.
	TestTrue(TEXT("high-R couples more joules than low-R"), High.BodyJouleJ > Low.BodyJouleJ);
	TestTrue(TEXT("high-R impulse amperes exceed low-R"), High.Amperes > Low.Amperes);
	return true;
}
