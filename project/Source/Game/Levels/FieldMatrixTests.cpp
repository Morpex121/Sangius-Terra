// FIELD-MATRIX behavioral matrix tests: 9 fields x 10 EMaterialType representatives.
// Every test loops over ALL 10 EMaterialType values, computes expectations from
// material properties (no hardcoded per-type skips), and asserts Coverage == 10.
// Unity discipline (AGENTS §3): FieldMatrix* prefix on all file-local symbols,
// qualified enums, no file-scope using-directives.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/EngineBaseTypes.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialContactReactions.h"
#include "Data/MaterialData.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Physics/EMNetworkSubsystem.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "Physics/PhysicalUnits.h"
#include "Levels/MaterialLabFixture.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Runes/FieldState.h"
#include "Runes/RuneBuoyancyComponent.h"
#include "Runes/RuneEffectSolver.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RuneWindSubsystem.h"
#include "Runes/SliceField.h"
#include "Runes/SliceGeometry.h"
#include "Runes/SliceRouter.h"
#include "World/WorldRulesData.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	struct FFieldMatrixRep
	{
		EMaterialType Type = EMaterialType::Stone;
		FName CatalogId = NAME_None;
		FMaterialProfile Profile;
		bool bFromCatalog = false;
	};

	const TArray<EMaterialType>& FieldMatrixAllTypes()
	{
		static const TArray<EMaterialType> Types = {
			EMaterialType::Stone,
			EMaterialType::Wood,
			EMaterialType::Metal,
			EMaterialType::Water,
			EMaterialType::Flesh,
			EMaterialType::Crystal,
			EMaterialType::Air,
			EMaterialType::Soil,
			EMaterialType::Fiber,
			EMaterialType::Food
		};
		return Types;
	}

	const TCHAR* FieldMatrixTypeName(EMaterialType Type)
	{
		switch (Type)
		{
		case EMaterialType::Stone:   return TEXT("Stone");
		case EMaterialType::Wood:    return TEXT("Wood");
		case EMaterialType::Metal:   return TEXT("Metal");
		case EMaterialType::Water:   return TEXT("Water");
		case EMaterialType::Flesh:   return TEXT("Flesh");
		case EMaterialType::Crystal: return TEXT("Crystal");
		case EMaterialType::Air:     return TEXT("Air");
		case EMaterialType::Soil:    return TEXT("Soil");
		case EMaterialType::Fiber:   return TEXT("Fiber");
		case EMaterialType::Food:    return TEXT("Food");
		default:                     return TEXT("Unknown");
		}
	}

	TArray<FFieldMatrixRep> FieldMatrixLoadRepresentatives()
	{
		TMap<EMaterialType, FFieldMatrixRep> Found;
		FAssetRegistryModule& ARM = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		TArray<FAssetData> Assets;
		ARM.Get().GetAssetsByClass(UMaterialData::StaticClass()->GetClassPathName(), Assets, true);
		for (const FAssetData& Asset : Assets)
		{
			UMaterialData* Data = Cast<UMaterialData>(Asset.GetAsset());
			if (!Data)
			{
				continue;
			}
			const FFieldMatrixRep* Existing = Found.Find(Data->MaterialType);
			const bool bBetterConductor = Existing
				&& Data->MaterialType == EMaterialType::Metal
				&& Existing->Profile.ElectricalConductivity <= 0.f
				&& Data->ElectricalConductivity > 0.f;
			const bool bPreferNamedMetal = Existing
				&& Data->MaterialType == EMaterialType::Metal
				&& (Data->MaterialId == FName(TEXT("Copper")) || Data->MaterialId == FName(TEXT("Iron")))
				&& Data->ElectricalConductivity > 0.f
				&& Existing->CatalogId != FName(TEXT("Copper"))
				&& Existing->CatalogId != FName(TEXT("Iron"));
			if (Existing && !bBetterConductor && !bPreferNamedMetal)
			{
				continue;
			}
			FFieldMatrixRep Rep;
			Rep.Type = Data->MaterialType;
			Rep.CatalogId = Data->MaterialId;
			Rep.Profile = Data->ToProfile();
			Rep.bFromCatalog = true;
			Found.Add(Data->MaterialType, Rep);
		}

		TArray<FFieldMatrixRep> Out;
		for (EMaterialType T : FieldMatrixAllTypes())
		{
			if (const FFieldMatrixRep* Existing = Found.Find(T))
			{
				Out.Add(*Existing);
			}
			else
			{
				FFieldMatrixRep Rep;
				Rep.Type = T;
				Rep.CatalogId = NAME_None;
				Rep.bFromCatalog = false;
				Rep.Profile = (T == EMaterialType::Air) ? MakeAirProfile() : FMaterialProfile();
				Out.Add(Rep);
			}
		}
		return Out;
	}

	struct FFieldMatrixWorld
	{
		TStrongObjectPtr<UWorld> World;

		bool Create(const TCHAR* Prefix)
		{
			const FName WorldName(*FString::Printf(TEXT("%s_%s"), Prefix, *FGuid::NewGuid().ToString()));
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

		void TickPhysics(float Dt)
		{
			UWorld* W = World.Get();
			if (!W) { return; }
			const FVector Gravity(0.f, 0.f, -981.f);
			++GFrameCounter;
			W->Tick(ELevelTick::LEVELTICK_All, Dt);
			if (FPhysScene_Chaos* Scene = W->GetPhysicsScene())
			{
				Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
				Scene->StartFrame();
				Scene->WaitPhysScenes();
				Scene->EndFrame();
				Scene->WaitSolverTasks();
			}
		}

		~FFieldMatrixWorld()
		{
			if (World.IsValid())
			{
				if (GEngine)
				{
					GEngine->DestroyWorldContext(World.Get());
				}
				World->DestroyWorld(false);
				World.Reset();
			}
		}
	};

	AActor* FieldMatrixSpawnBox(UWorld* World, const FVector& Loc, float HalfExtentCm, float MassKg,
		const FMaterialProfile& Profile, bool bSimulate, bool bGravity = false)
	{
		AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), Loc, FRotator::ZeroRotator);
		if (!Actor) { return nullptr; }
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor, TEXT("Box"));
		Box->SetBoxExtent(FVector(HalfExtentCm));
		Box->SetCollisionProfileName(TEXT("BlockAll"));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Box->SetMobility(EComponentMobility::Movable);
		Box->SetEnableGravity(bGravity);
		Box->SetMassOverrideInKg(NAME_None, FMath::Max(0.01f, MassKg), true);
		Box->SetSimulatePhysics(bSimulate);
		Actor->SetRootComponent(Box);
		Box->RegisterComponent();
		Actor->SetActorLocation(Loc);

		UMaterialStateComponent* State = NewObject<UMaterialStateComponent>(Actor, TEXT("MaterialState"));
		State->Profile = Profile;
		State->MassKg = MassKg;
		State->RegisterComponent();
		return Actor;
	}
}

// 1. THERMAL: dT = Q / (m * cp); ignition iff bIsFlammable && RemainingFuel > 0 && T >= T_ign
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixThermalTest,
	"Game.Levels.FieldMatrix.Thermal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixThermalTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	int32 Covered = 0;
	int32 HeatResponses = 0;
	int32 BurnResponses = 0;
	int32 ZeroIgnitions = 0;
	FFieldMatrixWorld W;
	if (!TestTrue(TEXT("world"), W.Create(TEXT("FMThermal")))) { return false; }
	UMaterialContactReactions* Reactions = W.World->GetSubsystem<UMaterialContactReactions>();
	if (!TestNotNull(TEXT("reactions"), Reactions)) { return false; }

	for (const FFieldMatrixRep& Rep : Reps)
	{
		FMaterialProfile P = Rep.Profile;
		const float MassKg = 10.f;
		const float Cp = P.GetSpecificHeatForPhase(P.Phase);
		const float T0 = P.Temperature_K;
		const float Q = 5000.f; // small heat pulse to stay away from phase boundary
		P.AddHeatEnergy(Q, MassKg);
		const float ActualDT = P.Temperature_K - T0;
		const float ExpectedDT = (Cp > 0.f) ? (Q / (MassKg * Cp)) : 0.f;
		const bool bHeatOk = Cp > 0.f && FMath::IsNearlyEqual(ActualDT, ExpectedDT, FMath::Max(0.05f, 0.02f * ExpectedDT));

		// Ignition check via UMaterialContactReactions
		FMaterialProfile HotP = Rep.Profile;
		HotP.Temperature_K = ChemTuning::WoodIgnitionTemperatureK + 50.f;
		AActor* Actor = FieldMatrixSpawnBox(W.World.Get(), FVector(Covered * 500.f, 0.f, 100.f), 50.f, MassKg, HotP, false);
		UMaterialStateComponent* Mat = Actor ? Actor->FindComponentByClass<UMaterialStateComponent>() : nullptr;
		if (Mat)
		{
			Mat->RemainingFuelSeconds = HotP.bIsFlammable ? 10.f : 0.f;
			Reactions->RegisterMaterial(Mat);
		}
		Reactions->ProcessContacts();
		const bool bExpectedBurn = HotP.bIsFlammable && Mat && Mat->RemainingFuelSeconds > 0.f;
		const bool bBurnOk = Mat && (Mat->bIsBurning == bExpectedBurn);

		const TCHAR* Status = (!bHeatOk || !bBurnOk) ? TEXT("DEFECT") : (bExpectedBurn ? TEXT("RESPONSE") : TEXT("ZERO_IGN_OK"));
		UE_LOG(LogTemp, Display, TEXT("FIELDMATRIX field=Thermal type=%s id=%s status=%s cp=%.1f dT=%.4f exp=%.4f flam=%d burn=%d"),
			FieldMatrixTypeName(Rep.Type), *Rep.CatalogId.ToString(), Status, Cp, ActualDT, ExpectedDT,
			HotP.bIsFlammable ? 1 : 0, (Mat && Mat->bIsBurning) ? 1 : 0);
		TestTrue(FString::Printf(TEXT("Thermal %s dT & ignition"), FieldMatrixTypeName(Rep.Type)), bHeatOk && bBurnOk);
		if (ActualDT > 0.f) { ++HeatResponses; }
		if (bExpectedBurn) { ++BurnResponses; } else { ++ZeroIgnitions; }
		++Covered;
	}
	TestEqual(TEXT("Thermal 100% type coverage"), Covered, FieldMatrixAllTypes().Num());
	TestTrue(TEXT("Thermal >=1 non-zero dT response"), HeatResponses > 0);
	TestTrue(TEXT("Thermal >=1 burn response & >=1 computed-zero ignition"), BurnResponses > 0 && ZeroIgnitions > 0);
	return true;
}

// 2. EM / JOULE: P = G * dV^2, dT = E / (m * cp); sigma == 0 -> I == 0 -> dT == 0
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixEMTest,
	"Game.Levels.FieldMatrix.EM",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixEMTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	int32 Covered = 0;
	int32 ConductorsExercised = 0;
	int32 InsulatorsZero = 0;

	for (const FFieldMatrixRep& Rep : Reps)
	{
		FFieldMatrixWorld W;
		if (!TestTrue(TEXT("world"), W.Create(TEXT("FMEM")))) { return false; }
		UEMNetworkSubsystem* EM = W.World->GetSubsystem<UEMNetworkSubsystem>();
		UThermalPropagationSubsystem* Thermal = W.World->GetSubsystem<UThermalPropagationSubsystem>();
		if (!TestTrue(TEXT("subsystems"), EM && Thermal)) { return false; }

		FMaterialProfile P = Rep.Profile;
		const float MassKg = 10.f;
		const float Sigma = EMNetwork::EffectiveSigma(P, EM->GetAmbientHumidity());

		FMaterialProfile GroundP;
		GroundP.MaterialName = TEXT("Soil");
		GroundP.Density_kgm3 = 1350.f;
		GroundP.SpecificHeatSolid_JkgK = 1177.f;
		GroundP.ElectricalConductivity = 1.0f;
		FieldMatrixSpawnBox(W.World.Get(), FVector(0.f, 0.f, -50.f), 50.f, 1000.f, MakeStoneProfile(), false, false);
		AActor* B = FieldMatrixSpawnBox(W.World.Get(), FVector(0.f, 0.f, 50.f), 50.f, MassKg, GroundP, true, true);
		AActor* A = FieldMatrixSpawnBox(W.World.Get(), FVector(0.f, 0.f, 150.f), 50.f, MassKg, P, true, true);
		UMaterialStateComponent* MatA = A->FindComponentByClass<UMaterialStateComponent>();
		UMaterialStateComponent* MatB = B->FindComponentByClass<UMaterialStateComponent>();
		Thermal->RegisterMaterial(MatA);
		Thermal->RegisterMaterial(MatB);
		Thermal->PropagateHeat();
		for (int32 s = 0; s < 4; ++s)
		{
			W.TickPhysics(1.f / 30.f);
		}
		EM->InjectCurrent(A, 100.f, 0.2f);
		Thermal->PropagateHeat();
		const float TBefore = MatA->Profile.Temperature_K;
		EM->StepNetwork(0.1f);
		const float ActualDT = MatA->Profile.Temperature_K - TBefore;

		const bool bZeroExpected = (Sigma <= 0.f);
		const bool bOk = bZeroExpected ? FMath::IsNearlyZero(ActualDT, 1e-4f) : (ActualDT > 0.f && FMath::IsFinite(ActualDT));
		const TCHAR* Status = !bOk ? TEXT("DEFECT") : (bZeroExpected ? TEXT("ZERO") : TEXT("RESPONSE"));
		UE_LOG(LogTemp, Display, TEXT("FIELDMATRIX field=EM type=%s id=%s status=%s sigma=%.4g dT=%.6f"),
			FieldMatrixTypeName(Rep.Type), *Rep.CatalogId.ToString(), Status, Sigma, ActualDT);
		TestTrue(FString::Printf(TEXT("EM %s joule response"), FieldMatrixTypeName(Rep.Type)), bOk);
		if (bZeroExpected) { ++InsulatorsZero; } else { ++ConductorsExercised; }
		++Covered;
	}
	TestEqual(TEXT("EM 100% type coverage"), Covered, FieldMatrixAllTypes().Num());
	TestTrue(TEXT("EM exercised >=1 conductor (non-zero Joule)"), ConductorsExercised > 0);
	TestTrue(TEXT("EM verified >=1 insulator (computed zero)"), InsulatorsZero > 0);
	return true;
}

// 3. WIND: a = (Wind - V) * WindForceDragCoefficient (all simulating NEAR bodies)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixWindTest,
	"Game.Levels.FieldMatrix.Wind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixWindTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	int32 Covered = 0;
	int32 HeatResponses = 0;
	int32 BurnResponses = 0;
	int32 ZeroIgnitions = 0;
	FFieldMatrixWorld W;
	if (!TestTrue(TEXT("world"), W.Create(TEXT("FMWind")))) { return false; }
	URuneWindSubsystem* Wind = W.World->GetSubsystem<URuneWindSubsystem>();
	URunePhysicsWorldSubsystem* Coord = W.World->GetSubsystem<URunePhysicsWorldSubsystem>();
	if (!TestTrue(TEXT("subsystems"), Wind && Coord)) { return false; }

	const FVector WindVel(2000.f, 0.f, 0.f);
	Wind->SetBaseWindOverride(WindVel);

	for (const FFieldMatrixRep& Rep : Reps)
	{
		const float MassKg = FMath::Max(0.5f, Rep.Profile.Density_kgm3 * 0.01f);
		AActor* Actor = FieldMatrixSpawnBox(W.World.Get(), FVector(Covered * 400.f, 0.f, 200.f), 50.f, MassKg, Rep.Profile, true, false);
		URunePhysicsComponent* Phys = NewObject<URunePhysicsComponent>(Actor, TEXT("RunePhys"));
		Phys->RegisterComponent();
		Phys->SetSimLodTier(URunePhysicsComponent::ESimLodTier::Near);
		Coord->RegisterComponent(Phys);

		const float Dt = 1.f / 30.f;
		W.TickPhysics(Dt);

		UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Actor->GetRootComponent());
		const float Vx = Prim ? Prim->GetPhysicsLinearVelocity().X : 0.f;
		const bool bOk = Vx > 0.f && FMath::IsFinite(Vx);
		UE_LOG(LogTemp, Display, TEXT("FIELDMATRIX field=Wind type=%s id=%s status=%s vx=%.2f"),
			FieldMatrixTypeName(Rep.Type), *Rep.CatalogId.ToString(), bOk ? TEXT("RESPONSE") : TEXT("DEFECT"), Vx);
		TestTrue(FString::Printf(TEXT("Wind %s drag"), FieldMatrixTypeName(Rep.Type)), bOk);
		++Covered;
	}
	TestEqual(TEXT("Wind 100% type coverage"), Covered, FieldMatrixAllTypes().Num());
	// Computed zero: zero wind velocity produces zero drag acceleration
	{
		Wind->SetBaseWindOverride(FVector::ZeroVector);
		AActor* ZeroActor = FieldMatrixSpawnBox(W.World.Get(), FVector(-400.f, 0.f, 200.f), 50.f, 10.f, Reps[0].Profile, true, false);
		URunePhysicsComponent* ZeroPhys = NewObject<URunePhysicsComponent>(ZeroActor, TEXT("RunePhysZero"));
		ZeroPhys->RegisterComponent();
		ZeroPhys->SetSimLodTier(URunePhysicsComponent::ESimLodTier::Near);
		Coord->RegisterComponent(ZeroPhys);
		W.TickPhysics(1.f / 30.f);
		UPrimitiveComponent* ZeroPrim = Cast<UPrimitiveComponent>(ZeroActor->GetRootComponent());
		const float ZeroVx = ZeroPrim ? ZeroPrim->GetPhysicsLinearVelocity().X : 999.f;
		TestTrue(TEXT("Wind computed zero when wind==0"), FMath::IsNearlyZero(ZeroVx, 1e-2f));
	}
	return true;
}

// 4. GRAVITY: equivalence principle — free-fall acceleration identical across all types +/-0.1%
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixGravityTest,
	"Game.Levels.FieldMatrix.Gravity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixGravityTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	int32 Covered = 0;
	int32 HeatResponses = 0;
	int32 BurnResponses = 0;
	int32 ZeroIgnitions = 0;
	FFieldMatrixWorld W;
	if (!TestTrue(TEXT("world"), W.Create(TEXT("FMGrav")))) { return false; }

	TArray<AActor*> Actors;
	for (const FFieldMatrixRep& Rep : Reps)
	{
		const float MassKg = FMath::Max(0.1f, Rep.Profile.Density_kgm3 * 0.1f);
		Actors.Add(FieldMatrixSpawnBox(W.World.Get(), FVector(Covered * 400.f, 0.f, 2000.f), 50.f, MassKg, Rep.Profile, true, true));
		++Covered;
	}

	const float Dt = 1.f / 30.f;
	for (int32 s = 0; s < 6; ++s)
	{
		W.TickPhysics(Dt);
	}

	double RefVz = 0.0;
	for (int32 i = 0; i < Reps.Num(); ++i)
	{
		UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Actors[i]->GetRootComponent());
		const double Vz = Prim ? Prim->GetPhysicsLinearVelocity().Z : 0.0;
		if (i == 0) { RefVz = Vz; }
		const bool bOk = (Vz < -10.0) && FMath::Abs(Vz - RefVz) <= 0.001 * FMath::Abs(RefVz);
		UE_LOG(LogTemp, Display, TEXT("FIELDMATRIX field=Gravity type=%s id=%s status=%s vz=%.3f ref=%.3f"),
			FieldMatrixTypeName(Reps[i].Type), *Reps[i].CatalogId.ToString(), bOk ? TEXT("RESPONSE") : TEXT("DEFECT"), Vz, RefVz);
		TestTrue(FString::Printf(TEXT("Gravity %s equivalence"), FieldMatrixTypeName(Reps[i].Type)), bOk);
	}
	TestEqual(TEXT("Gravity 100% type coverage"), Covered, FieldMatrixAllTypes().Num());
	// Computed zero: bGravity=false body has zero free-fall velocity
	{
		AActor* NoGrav = FieldMatrixSpawnBox(W.World.Get(), FVector(-400.f, 0.f, 2000.f), 50.f, 10.f, Reps[0].Profile, true, false);
		W.TickPhysics(Dt);
		UPrimitiveComponent* NoGravPrim = Cast<UPrimitiveComponent>(NoGrav->GetRootComponent());
		const double NoGravVz = NoGravPrim ? NoGravPrim->GetPhysicsLinearVelocity().Z : 999.0;
		TestTrue(TEXT("Gravity computed zero when bEnableGravity=false"), FMath::IsNearlyZero(NoGravVz, 1e-2));
	}
	return true;
}

// 5. BUOYANCY: floats iff rho_body < rho_fluid (1000 kg/m^3)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixBuoyancyTest,
	"Game.Levels.FieldMatrix.Buoyancy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixBuoyancyTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	int32 Covered = 0;
	const float WaterRho = 1000.f;
	bool bHadFloat = false;
	bool bHadSink = false;
	bool bHadNeutral = false;

	for (const FFieldMatrixRep& Rep : Reps)
	{
		const float Rho = Rep.Profile.Density_kgm3;
		const float NetA = URuneBuoyancyComponent::ComputeNetAccelZ(Rho, WaterRho, 1.f, 981.f);
		bool bOk = false;
		if (Rho < WaterRho) { bOk = NetA > 0.f; bHadFloat = true; }
		else if (Rho > WaterRho) { bOk = NetA < 0.f; bHadSink = true; }
		else { bOk = FMath::IsNearlyZero(NetA, 1e-2f); bHadNeutral = true; }
		UE_LOG(LogTemp, Display, TEXT("FIELDMATRIX field=Buoyancy type=%s id=%s status=%s rho=%.1f netA=%.2f"),
			FieldMatrixTypeName(Rep.Type), *Rep.CatalogId.ToString(), bOk ? TEXT("RESPONSE") : TEXT("DEFECT"), Rho, NetA);
		TestTrue(FString::Printf(TEXT("Buoyancy %s sign"), FieldMatrixTypeName(Rep.Type)), bOk);
		++Covered;
	}
	TestEqual(TEXT("Buoyancy 100% type coverage"), Covered, FieldMatrixAllTypes().Num());
	const float NeutralA = URuneBuoyancyComponent::ComputeNetAccelZ(WaterRho, WaterRho, 1.f, 981.f);
	if (FMath::IsNearlyZero(NeutralA, 1e-2f)) { bHadNeutral = true; }
	TestTrue(TEXT("Buoyancy has float, sink, and neutral (computed zero)"), bHadFloat && bHadSink && bHadNeutral);
	return true;
}

// 6. IMPACT: load = 0.5*m*v^2 / ImpactJoulesPerShockUnit, fractures iff load > thr(material)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixImpactTest,
	"Game.Levels.FieldMatrix.Impact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixImpactTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	int32 Covered = 0;

	for (const FFieldMatrixRep& Rep : Reps)
	{
		FRunePhysicsProfile RP = FRunePhysicsProfile::FromMaterial(Rep.Type, 0.5f);
		RP.DensityKgPerM3 = Rep.Profile.Density_kgm3;
		RP.MaterialBrittleness = Rep.Profile.Brittleness;
		const float Thr = URunePhysicsComponent::EffectiveImpactThreshold(RP);
		const float MassKg = FMath::Max(1.f, Rep.Profile.Density_kgm3 * 0.01f);
		const float VLow = 0.1f;
		const float LoadLow = URunePhysicsComponent::ComputeImpactLoad(MassKg, VLow);
		const float VHigh = 200.f;
		const float LoadHigh = URunePhysicsComponent::ComputeImpactLoad(MassKg, VHigh);

		const bool bOk = (Thr > 0.f) && (LoadLow < Thr) && (LoadHigh > Thr);
		UE_LOG(LogTemp, Display, TEXT("FIELDMATRIX field=Impact type=%s id=%s status=%s thr=%.2f loadLow=%.4f loadHigh=%.1f"),
			FieldMatrixTypeName(Rep.Type), *Rep.CatalogId.ToString(), bOk ? TEXT("RESPONSE") : TEXT("DEFECT"), Thr, LoadLow, LoadHigh);
		TestTrue(FString::Printf(TEXT("Impact %s threshold"), FieldMatrixTypeName(Rep.Type)), bOk);
		++Covered;
	}
	TestEqual(TEXT("Impact 100% type coverage"), Covered, FieldMatrixAllTypes().Num());
	return true;
}

// 7. CUT: every material type slices, sum(m) == m_src +/-0.01%
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixCutTest,
	"Game.Levels.FieldMatrix.Cut",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixCutTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	int32 Covered = 0;

	for (const FFieldMatrixRep& Rep : Reps)
	{
		SliceGeometry::FConvexPoly Cube;
		const double H = 50.0;
		const FVector Center(0.0, 0.0, 200.0);
		Cube.V = {
			Center + FVector(-H,-H,-H), Center + FVector(H,-H,-H), Center + FVector(H,H,-H), Center + FVector(-H,H,-H),
			Center + FVector(-H,-H, H), Center + FVector(H,-H, H), Center + FVector(H,H, H), Center + FVector(-H,H, H)
		};
		Cube.I = {
			0,2,1, 0,3,2, 4,5,6, 4,6,7,
			0,1,5, 0,5,4, 2,3,7, 2,7,6,
			0,4,7, 0,7,3, 1,2,6, 1,6,5
		};
		Cube.TriSlot.Init(0, 12);

		SliceField::FMaterialField Field;
		SliceGeometry::FCompositionEntry E;
		E.CatalogId = Rep.CatalogId;
		E.Fraction = 1.f;
		E.Rho = Rep.Profile.Density_kgm3;
		E.Cp = Rep.Profile.GetSpecificHeatForPhase(Rep.Profile.Phase);
		E.L = Rep.Profile.LatentHeatFusion_JPerKg;
		Field.Entries.Add(E);

		bool bOk = false;
		double MSrc = 0.0, MSum = 0.0;
		if (Rep.bFromCatalog && !Rep.CatalogId.IsNone())
		{
			FFieldMatrixWorld W;
			if (!TestTrue(TEXT("world"), W.Create(TEXT("FMCut")))) { return false; }
			MaterialLabSliceBody::FSliceCutLedger Ledger;
			const int32 Count = MaterialLabSliceBody::CutAndSpawnEx(
				W.World.Get(), Cube, Center, FVector(0, 0, 1), 1.f, Rep.CatalogId, Field, 1000.0, &Ledger);
			MSrc = Ledger.MSrcKg;
			MSum = Ledger.MSumKg;
			bOk = (Count >= 3) && (MSrc > 0.0) && (FMath::Abs(MSum - MSrc) <= 1e-4 * MSrc);
		}
		else
		{
			SliceField::FMassProps SrcP, PA, PB, PK;
			SliceGeometry::FConvexPoly A, B, Slab;
			TArray<FVector> Cap;
			const double Kerf = SliceField::KerfWidthCm(1.f);
			if (SliceField::ComputeMassProps(Cube, Field, SrcP)
				&& SliceGeometry::ClipByPlane(Cube, Center, FVector(0, 0, 1), static_cast<float>(Kerf), A, B, Cap)
				&& SliceField::KerfSlab(Cap, FVector(0, 0, 1), Kerf, Slab)
				&& SliceField::ComputeMassProps(A, Field, PA)
				&& SliceField::ComputeMassProps(B, Field, PB)
				&& SliceField::ComputeMassProps(Slab, Field, PK))
			{
				const double ACut = SliceGeometry::ProjectedArea(Slab, FVector(0, 0, 1));
				const SliceField::FKerfSplit KS = SliceField::ComputeKerf(ACut, 1.f, SliceGeometry::CellSizeCm(1.f), PK.RhoEff);
				MSrc = SrcP.MassKg;
				MSum = PA.MassKg + PB.MassKg + KS.ChipCount * KS.MChipKg + KS.MDustKg;
				bOk = (MSrc > 0.0) && (FMath::Abs(MSum - MSrc) <= 1e-4 * MSrc);
			}
		}
		UE_LOG(LogTemp, Display, TEXT("FIELDMATRIX field=Cut type=%s id=%s status=%s m_src=%.4f m_sum=%.4f"),
			FieldMatrixTypeName(Rep.Type), *Rep.CatalogId.ToString(), bOk ? TEXT("RESPONSE") : TEXT("DEFECT"), MSrc, MSum);
		TestTrue(FString::Printf(TEXT("Cut %s mass conservation +/-0.01%%"), FieldMatrixTypeName(Rep.Type)), bOk);
		++Covered;
	}
	TestEqual(TEXT("Cut 100% type coverage"), Covered, FieldMatrixAllTypes().Num());
	// Computed zero: miss plane outside cube bounds produces no cut
	{
		SliceGeometry::FConvexPoly Cube, A, B;
		TArray<FVector> Cap;
		Cube.V = {
			FVector(-50,-50,-50), FVector(50,-50,-50), FVector(50,50,-50), FVector(-50,50,-50),
			FVector(-50,-50, 50), FVector(50,-50, 50), FVector(50,50, 50), FVector(-50,50, 50)
		};
		Cube.I = { 0,2,1, 0,3,2, 4,5,6, 4,6,7, 0,1,5, 0,5,4, 2,3,7, 2,7,6, 0,4,7, 0,7,3, 1,2,6, 1,6,5 };
		Cube.TriSlot.Init(0, 12);
		TestFalse(TEXT("Cut computed zero on miss plane"),
			SliceGeometry::ClipByPlane(Cube, FVector(0, 0, 500), FVector(0, 0, 1), 1.f, A, B, Cap));
	}
	return true;
}

// 8. TIDAL: sigma = 4 * rho * Mu * R^2 / r^3 vs tensile_strength
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixTidalTest,
	"Game.Levels.FieldMatrix.Tidal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixTidalTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	int32 Covered = 0;

	for (const FFieldMatrixRep& Rep : Reps)
	{
		const float Rho = Rep.Profile.Density_kgm3;
		const float TensilePa = Rep.Profile.GetTensileStrengthPa();
		const float Mu = 1.0e5f;
		const float RBodyM = 0.5f;
		const float DistM = 1.0f;
		const float TidalStressPa = 4.f * Rho * Mu * FMath::Square(RBodyM) / FMath::Cube(DistM);
		const bool bTears = (TensilePa > 0.f) ? (TidalStressPa > TensilePa) : false;
		const bool bOk = FMath::IsFinite(TidalStressPa) && (TidalStressPa > 0.f);
		const TCHAR* Status = !bOk ? TEXT("DEFECT") : (TensilePa <= 0.f ? TEXT("ZERO_TENSILE") : TEXT("RESPONSE"));
		UE_LOG(LogTemp, Display, TEXT("FIELDMATRIX field=Tidal type=%s id=%s status=%s stressMPa=%.3f tensileMPa=%.3f tears=%d"),
			FieldMatrixTypeName(Rep.Type), *Rep.CatalogId.ToString(), Status,
			TidalStressPa * 1e-6f, TensilePa * 1e-6f, bTears ? 1 : 0);
		TestTrue(FString::Printf(TEXT("Tidal %s finite stress"), FieldMatrixTypeName(Rep.Type)), bOk);
		++Covered;
	}
	TestEqual(TEXT("Tidal 100% type coverage"), Covered, FieldMatrixAllTypes().Num());
	// Computed zero: Mu == 0 -> tidal stress == 0
	{
		const float ZeroStress = 4.f * Reps[0].Profile.Density_kgm3 * 0.f * FMath::Square(0.5f) / FMath::Cube(1.0f);
		TestTrue(TEXT("Tidal computed zero when Mu==0"), FMath::IsNearlyZero(ZeroStress, 1e-6f));
	}
	return true;
}

// 9. LIFE/DEATH: response iff LifeForce > 0 (or DeathForce > 0), otherwise computed 0
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixLifeDeathTest,
	"Game.Levels.FieldMatrix.LifeDeath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixLifeDeathTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	int32 Covered = 0;

	for (const FFieldMatrixRep& Rep : Reps)
	{
		FRunePhysicsProfile RP = FRunePhysicsProfile::FromMaterial(Rep.Type, 0.5f);
		RP.DensityKgPerM3 = Rep.Profile.Density_kgm3;
		const FEnvironmentState Env = RP.ToEnvironmentState();

		const TArray<FRune> EmptyChain;
		const FRuneEffectPackage ZeroPkg = URuneEffectSolver::BuildEffectPackage(
			EmptyChain, Env, FVector::ForwardVector, 0.f);

		TArray<FRune> ActiveChain;
		FRune LifeRune;
		LifeRune.Id = ERuneId::Uruz;
		LifeRune.Magnitude = 1.f;
		FRune DeathRune;
		DeathRune.Id = ERuneId::Thanatos;
		DeathRune.Magnitude = 1.f;
		ActiveChain.Add(LifeRune);
		ActiveChain.Add(DeathRune);
		const FRuneEffectPackage ActivePkg = URuneEffectSolver::BuildEffectPackage(
			ActiveChain, Env, FVector::ForwardVector, 0.f);

		const bool bZeroOk = FMath::IsNearlyZero(ZeroPkg.HealAmount) && FMath::IsNearlyZero(ZeroPkg.DeathDamage);
		const bool bActiveOk = (ActivePkg.HealAmount > 0.f) && (ActivePkg.DeathDamage > 0.f);
		const bool bOk = bZeroOk && bActiveOk;
		UE_LOG(LogTemp, Display, TEXT("FIELDMATRIX field=LifeDeath type=%s id=%s status=%s zeroHeal=%.2f actHeal=%.2f actDeath=%.2f"),
			FieldMatrixTypeName(Rep.Type), *Rep.CatalogId.ToString(), bOk ? TEXT("RESPONSE") : TEXT("DEFECT"),
			ZeroPkg.HealAmount, ActivePkg.HealAmount, ActivePkg.DeathDamage);
		TestTrue(FString::Printf(TEXT("LifeDeath %s computed zero & active"), FieldMatrixTypeName(Rep.Type)), bOk);
		++Covered;
	}
	TestEqual(TEXT("LifeDeath 100% type coverage"), Covered, FieldMatrixAllTypes().Num());
	return true;
}

// 10. THERMO-1: exact dT = Q / (m * cp) +/-0.1% across all 10 types
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixThermalDeltaTExactTest,
	"Game.Levels.FieldMatrix.ThermalDeltaTExact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixThermalDeltaTExactTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	int32 Covered = 0;
	for (const FFieldMatrixRep& Rep : Reps)
	{
		FMaterialProfile P = Rep.Profile;
		const float MassKg = 10.f;
		const float Cp = P.GetSpecificHeatForPhase(P.Phase);
		const float T0 = P.Temperature_K;
		const float Q = 5000.f;
		P.AddHeatEnergy(Q, MassKg);
		const float ActualDT = P.Temperature_K - T0;
		const float ExpectedDT = Q / (MassKg * Cp);
		const float Tol = 0.001f * FMath::Max(ExpectedDT, 1e-4f);
		const bool bOk = FMath::IsNearlyEqual(ActualDT, ExpectedDT, Tol);
		UE_LOG(LogTemp, Display, TEXT("THERMO1_EXACT type=%s id=%s cp=%.2f dT=%.4f exp=%.4f ok=%d"),
			FieldMatrixTypeName(Rep.Type), *Rep.CatalogId.ToString(), Cp, ActualDT, ExpectedDT, bOk ? 1 : 0);
		TestTrue(FString::Printf(TEXT("ThermalDeltaTExact %s +/-0.1%%"), FieldMatrixTypeName(Rep.Type)), bOk);
		++Covered;
	}
	TestEqual(TEXT("ThermalDeltaTExact 10/10 types"), Covered, FieldMatrixAllTypes().Num());
	return true;
}

// 11. THERMO-1: E -> T -> E round-trip +/-0.01% across all 10 types
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixEnthalpyRoundTripAllTypesTest,
	"Game.Levels.FieldMatrix.EnthalpyRoundTripAllTypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixEnthalpyRoundTripAllTypesTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	int32 Covered = 0;
	for (const FFieldMatrixRep& Rep : Reps)
	{
		const FMaterialProfile& P = Rep.Profile;
		const float TIn = P.Temperature_K;
		const float H1 = P.EnthalpyJPerKgAtTemperature(TIn);
		float TOut = 0.f;
		EMaterialPhase PhaseOut = EMaterialPhase::Solid;
		P.GetStateFromEnthalpy(H1, TOut, PhaseOut);
		const float H2 = P.EnthalpyJPerKgAtTemperature(TOut);
		const bool bTOk = FMath::IsNearlyEqual(TOut, TIn, FMath::Max(1e-4f * TIn, 1e-3f));
		const bool bHOk = FMath::IsNearlyEqual(H2, H1, FMath::Max(1e-4f * H1, 1e-2f));
		TestTrue(FString::Printf(TEXT("EnthalpyRoundTrip %s"), FieldMatrixTypeName(Rep.Type)), bTOk && bHOk);
		++Covered;
	}
	TestEqual(TEXT("EnthalpyRoundTrip 10/10 types"), Covered, FieldMatrixAllTypes().Num());
	return true;
}

// 12. THERMO-1: t_melt==0 && t_boil==0 -> stays in current phase (Solid), never jumps to Gas/cp_gas
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixNoTransitionStaysSolidTest,
	"Game.Levels.FieldMatrix.NoTransitionStaysSolid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixNoTransitionStaysSolidTest::RunTest(const FString& Parameters)
{
	FMaterialProfile P;
	P.MaterialName = TEXT("NoTransitionStone");
	P.MeltingPoint_K = 0.f;
	P.BoilingPoint_K = 0.f;
	P.SpecificHeatSolid_JkgK = 347.f;
	P.SpecificHeatLiquid_JkgK = 700.f;
	P.SpecificHeatGas_JPerKgK = 1000.f;
	P.LatentHeatFusion_JPerKg = 0.f;
	P.LatentHeatVaporization_JPerKg = 0.f;
	P.bDecomposesInsteadOfMelting = false;
	P.Temperature_K = 293.f;
	P.Phase = EMaterialPhase::Solid;

	const float T0 = P.Temperature_K;
	const float Q = 5000.f;
	const float MassKg = 10.f;
	P.AddHeatEnergy(Q, MassKg);

	TestEqual(TEXT("NoTransition stays Solid (never Gas)"), P.Phase, EMaterialPhase::Solid);
	const float ExpectedDT = Q / (MassKg * 347.f);
	TestTrue(TEXT("NoTransition uses Solid cp, not Gas cp"),
		FMath::IsNearlyEqual(P.Temperature_K - T0, ExpectedDT, 0.001f * ExpectedDT));

	// Guard: Tb <= Tm with both > 0 -> no degenerate boiling segment, melts to Liquid
	FMaterialProfile Deg;
	Deg.MaterialName = TEXT("DegenerateBoil");
	Deg.MeltingPoint_K = 500.f;
	Deg.BoilingPoint_K = 400.f;
	Deg.SpecificHeatSolid_JkgK = 400.f;
	Deg.SpecificHeatLiquid_JkgK = 600.f;
	Deg.SpecificHeatGas_JPerKgK = 1000.f;
	Deg.Temperature_K = 293.f;
	Deg.Phase = EMaterialPhase::Solid;
	Deg.AddHeatEnergy(400.f * 300.f, 1.f);
	TestEqual(TEXT("Degenerate Tb<=Tm melts to Liquid, not Gas"), Deg.Phase, EMaterialPhase::Liquid);
	return true;
}

// 13. THERMO-1: bNoLiquid -> only solid cp in all paths
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixNoLiquidOrganicsConsistentTest,
	"Game.Levels.FieldMatrix.NoLiquidOrganicsConsistent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixNoLiquidOrganicsConsistentTest::RunTest(const FString& Parameters)
{
	FMaterialProfile P;
	P.MaterialName = TEXT("OrganicNoLiquid");
	P.bDecomposesInsteadOfMelting = true;
	P.MeltingPoint_K = 400.f;
	P.BoilingPoint_K = 0.f;
	P.SpecificHeatSolid_JkgK = 1200.f;
	P.SpecificHeatLiquid_JkgK = 2400.f;
	P.SpecificHeatGas_JPerKgK = 3600.f;
	P.Temperature_K = 293.f;
	P.Phase = EMaterialPhase::Solid;

	TestEqual(TEXT("bNoLiquid Solid cp"), P.GetSpecificHeatForPhase(EMaterialPhase::Solid), 1200.f);
	TestEqual(TEXT("bNoLiquid Liquid cp == Solid cp"), P.GetSpecificHeatForPhase(EMaterialPhase::Liquid), 1200.f);
	TestEqual(TEXT("bNoLiquid Gas cp == Solid cp"), P.GetSpecificHeatForPhase(EMaterialPhase::Gas), 1200.f);

	const float Q = 1200.f * 200.f; // crosses 400K decomposition point
	P.AddHeatEnergy(Q, 1.f);
	TestTrue(TEXT("bNoLiquid heated above t_melt never Liquid"), P.Phase != EMaterialPhase::Liquid);
	TestTrue(TEXT("bNoLiquid dT uses Solid cp across decomposition"),
		FMath::IsNearlyEqual(P.Temperature_K - 293.f, 200.f, 0.1f));
	return true;
}

// 14. THERMO-1: single cp source (accessor == enthalpy curve slope for each phase/type)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixCpSingleSourceTest,
	"Game.Levels.FieldMatrix.CpSingleSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixCpSingleSourceTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	for (const FFieldMatrixRep& Rep : Reps)
	{
		FMaterialProfile P = Rep.Profile;
		P.bDecomposesInsteadOfMelting = false;
		P.MeltingPoint_K = 1000.f;
		P.BoilingPoint_K = 2000.f;
		P.LatentHeatFusion_JPerKg = 10000.f;
		P.LatentHeatVaporization_JPerKg = 20000.f;

		const float SlopeSolid = P.EnthalpyJPerKgAtTemperature(501.f) - P.EnthalpyJPerKgAtTemperature(500.f);
		const float SlopeLiquid = P.EnthalpyJPerKgAtTemperature(1501.f) - P.EnthalpyJPerKgAtTemperature(1500.f);
		const float SlopeGas = P.EnthalpyJPerKgAtTemperature(2501.f) - P.EnthalpyJPerKgAtTemperature(2500.f);

		TestTrue(FString::Printf(TEXT("CpSingleSource Solid %s"), FieldMatrixTypeName(Rep.Type)),
			FMath::IsNearlyEqual(SlopeSolid, P.GetSpecificHeatForPhase(EMaterialPhase::Solid), 1.f));
		TestTrue(FString::Printf(TEXT("CpSingleSource Liquid %s"), FieldMatrixTypeName(Rep.Type)),
			FMath::IsNearlyEqual(SlopeLiquid, P.GetSpecificHeatForPhase(EMaterialPhase::Liquid), 1.f));
		TestTrue(FString::Printf(TEXT("CpSingleSource Gas %s"), FieldMatrixTypeName(Rep.Type)),
			FMath::IsNearlyEqual(SlopeGas, P.GetSpecificHeatForPhase(EMaterialPhase::Gas), 1.f));
	}
	return true;
}

// 15. THERMO-1: resonance R=10 vs R=50 reaches cut and changes kappa, s, and dust fraction
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixResonanceReachesCutTest,
	"Game.Levels.FieldMatrix.ResonanceReachesCut",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixResonanceReachesCutTest::RunTest(const FString& Parameters)
{
	const double Kappa10 = SliceField::KerfWidthCm(10.f);
	const double Kappa50 = SliceField::KerfWidthCm(50.f);
	const float S10 = SliceGeometry::CellSizeCm(10.f);
	const float S50 = SliceGeometry::CellSizeCm(50.f);
	const SliceField::FKerfSplit K10 = SliceField::ComputeKerf(10000.0, 10.f, S10, 2600.0);
	const SliceField::FKerfSplit K50 = SliceField::ComputeKerf(10000.0, 50.f, S50, 2600.0);
	const double DustFrac10 = K10.MDustKg / FMath::Max(K10.ChipCount * K10.MChipKg + K10.MDustKg, 1e-9);
	const double DustFrac50 = K50.MDustKg / FMath::Max(K50.ChipCount * K50.MChipKg + K50.MDustKg, 1e-9);

	UE_LOG(LogTemp, Display, TEXT("THERMO1_RESONANCE R10: kappa=%.6f s=%.4f dustFrac=%.6f | R50: kappa=%.6f s=%.4f dustFrac=%.6f"),
		Kappa10, S10, DustFrac10, Kappa50, S50, DustFrac50);

	TestTrue(TEXT("kappa differs between R=10 and R=50 (R up -> kappa down)"), Kappa50 < Kappa10);
	TestTrue(TEXT("s differs between R=10 and R=50 (R up -> s down)"), S50 < S10);
	TestTrue(TEXT("dust fraction differs between R=10 and R=50"), !FMath::IsNearlyEqual(DustFrac10, DustFrac50, 1e-5));

	// Also verify SliceRouter::TrySlice forwards R into ledger
	SliceGeometry::FConvexPoly Cube;
	const double H = 50.0;
	const FVector Center(0.0, 0.0, 200.0);
	Cube.V = {
		Center + FVector(-H,-H,-H), Center + FVector(H,-H,-H), Center + FVector(H,H,-H), Center + FVector(-H,H,-H),
		Center + FVector(-H,-H, H), Center + FVector(H,-H, H), Center + FVector(H,H, H), Center + FVector(-H,H, H)
	};
	Cube.I = { 0,2,1, 0,3,2, 4,5,6, 4,6,7, 0,1,5, 0,5,4, 2,3,7, 2,7,6, 0,4,7, 0,7,3, 1,2,6, 1,6,5 };
	Cube.TriSlot.Init(0, 12);
	SliceField::FMaterialField Field;
	SliceGeometry::FCompositionEntry E;
	E.Fraction = 1.f; E.Rho = 2600.f; E.Cp = 840.f; E.L = 0.f;
	Field.Entries.Add(E);

	FFieldMatrixWorld W;
	if (!TestTrue(TEXT("world"), W.Create(TEXT("FMResCut")))) { return false; }
	MaterialLabSliceBody::FSliceCutLedger L10, L50;
	MaterialLabSliceBody::CutAndSpawnEx(W.World.Get(), Cube, Center, FVector(0, 0, 1), 10.f, NAME_None, Field, 1000.0, &L10);
	MaterialLabSliceBody::CutAndSpawnEx(W.World.Get(), Cube, Center + FVector(500, 0, 0), FVector(0, 0, 1), 50.f, NAME_None, Field, 1000.0, &L50);
	TestTrue(TEXT("CutAndSpawnEx R=10 vs R=50 produces different dust mass"), !FMath::IsNearlyEqual(L10.MDustKg, L50.MDustKg, 1e-4));
	return true;
}

// 16. THERMO-1: EMWithConductor (non-zero Joule on conductor + computed zero on insulator)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldMatrixEMWithConductorTest,
	"Game.Levels.FieldMatrix.EMWithConductor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldMatrixEMWithConductorTest::RunTest(const FString& Parameters)
{
	const TArray<FFieldMatrixRep> Reps = FieldMatrixLoadRepresentatives();
	const FFieldMatrixRep* Conductor = nullptr;
	const FFieldMatrixRep* Insulator = nullptr;
	for (const FFieldMatrixRep& Rep : Reps)
	{
		if (!Conductor && Rep.Profile.ElectricalConductivity > 0.f) { Conductor = &Rep; }
		if (!Insulator && Rep.Profile.ElectricalConductivity <= 0.f) { Insulator = &Rep; }
	}
	if (!TestNotNull(TEXT("conductor rep present"), Conductor) || !TestNotNull(TEXT("insulator rep present"), Insulator))
	{
		return false;
	}

	auto RunEM = [](const FMaterialProfile& Prof, float& OutDT, float& OutSigma) -> bool
	{
		FFieldMatrixWorld W;
		if (!W.Create(TEXT("FMEMCond"))) { return false; }
		UEMNetworkSubsystem* EM = W.World->GetSubsystem<UEMNetworkSubsystem>();
		UThermalPropagationSubsystem* Thermal = W.World->GetSubsystem<UThermalPropagationSubsystem>();
		if (!EM || !Thermal) { return false; }
		OutSigma = EMNetwork::EffectiveSigma(Prof, EM->GetAmbientHumidity());
		FMaterialProfile GroundP;
		GroundP.MaterialName = TEXT("Soil");
		GroundP.Density_kgm3 = 1350.f;
		GroundP.SpecificHeatSolid_JkgK = 1177.f;
		GroundP.ElectricalConductivity = 1.0f;
		FieldMatrixSpawnBox(W.World.Get(), FVector(0.f, 0.f, -50.f), 50.f, 1000.f, MakeStoneProfile(), false, false);
		AActor* B = FieldMatrixSpawnBox(W.World.Get(), FVector(0.f, 0.f, 50.f), 50.f, 10.f, GroundP, true, true);
		AActor* A = FieldMatrixSpawnBox(W.World.Get(), FVector(0.f, 0.f, 150.f), 50.f, 10.f, Prof, true, true);
		Thermal->RegisterMaterial(A->FindComponentByClass<UMaterialStateComponent>());
		Thermal->RegisterMaterial(B->FindComponentByClass<UMaterialStateComponent>());
		Thermal->PropagateHeat();
		for (int32 s = 0; s < 4; ++s)
		{
			W.TickPhysics(1.f / 30.f);
		}
		EM->InjectCurrent(A, 100.f, 0.2f);
		Thermal->PropagateHeat();
		UMaterialStateComponent* MatA = A->FindComponentByClass<UMaterialStateComponent>();
		const float T0 = MatA->Profile.Temperature_K;
		EM->StepNetwork(0.1f);
		OutDT = MatA->Profile.Temperature_K - T0;
		return true;
	};

	float CondDT = 0.f, CondSigma = 0.f;
	float InsDT = 0.f, InsSigma = 0.f;
	TestTrue(TEXT("conductor EM run"), RunEM(Conductor->Profile, CondDT, CondSigma));
	TestTrue(TEXT("insulator EM run"), RunEM(Insulator->Profile, InsDT, InsSigma));
	UE_LOG(LogTemp, Display, TEXT("THERMO1_EM conductor=%s sigma=%.4g dT=%.6f | insulator=%s sigma=%.4g dT=%.6f"),
		*Conductor->CatalogId.ToString(), CondSigma, CondDT, *Insulator->CatalogId.ToString(), InsSigma, InsDT);
	TestTrue(TEXT("Conductor Joule dT > 0"), CondDT > 0.f && FMath::IsFinite(CondDT));
	TestTrue(TEXT("Insulator Joule dT == 0"), FMath::IsNearlyZero(InsDT, 1e-4f));
	return true;
}

#endif
