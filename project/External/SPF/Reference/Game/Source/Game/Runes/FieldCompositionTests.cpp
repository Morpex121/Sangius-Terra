// FIELD-INTERACTION COMPOSITION (canon §6): fields are operators on body state,
// effects EMERGE from their composition — no enumerated material pairs.
//   1. FIRE -> FREEZE: a production fire cast soaks the granite core, a production
//      freeze cast then drops the bulk; the cooling gradient (surface cold, core
//      hot) crosses tensile and the fixed step fractures through the shared
//      backend. Water freezes to Solid (SolidFraction 1) and melts back via the
//      enthalpy model — phase is operator output, not a scripted pair.
//   2. FIRE + WATER -> STEAM: the fire cast's enthalpy crosses the vaporization
//      plateau (Gas), the freeze cast deposits it back to Solid. Steam emerges
//      from latent heat, not a reaction-table entry.
//   3. GRAVITY + THERMAL: a well-pulled impact fractures a pre-heated body and
//      the fragments carry the fire's LIVE thermal state — two field operators
//      compose on one body through state inheritance.
// Unity discipline (AGENTS §3): FieldComp* prefix on every file-local helper,
// no file-scope using-directives, qualified enums. Fixture idiom: transient
// FWorld + NotifyBeginPlay, real Chaos frames + explicit coordinator tick
// (ImpactFractStepPhysics idiom).

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneTypes.h"
#include "Runes/RuneVoxelBlock.h"
#include "Runes/GravityWellActor.h"
#include "Materials/FractureGC.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Components/StaticMeshComponent.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "UObject/Package.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "GeometryCollection/GeometryCollection.h"
#include "PhysicsProxy/GeometryCollectionPhysicsProxy.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

namespace FieldComp
{
	constexpr float ChargeMarker = 7.5f;

	// Zero-restitution on both contact sides so the solver impulse J = m*v
	// exactly (ImpactFractZeroRestitutionMaterial idiom): the engine default 0.3
	// inflates a dead stop to 1.3*m*v and the free-fall control would fracture.
	UPhysicalMaterial* ZeroRestitutionMaterial()
	{
		static UPhysicalMaterial* PhysMat = []()
		{
			UPhysicalMaterial* Mat = NewObject<UPhysicalMaterial>(GetTransientPackage());
			Mat->Restitution = 0.f;
			Mat->Friction = 0.7f;
			Mat->AddToRoot();
			return Mat;
		}();
		return PhysMat;
	}

	void StepPhysics(UWorld* World, float Seconds)
	{
		constexpr float Dt = 1.f / 30.f;
		const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
		FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
		URunePhysicsWorldSubsystem* Coordinator = World ? World->GetSubsystem<URunePhysicsWorldSubsystem>() : nullptr;
		const FVector Gravity(0.f, 0.f, -981.f);
		for (int32 i = 0; i < Steps; ++i)
		{
			World->Tick(ELevelTick::LEVELTICK_All, Dt);
			if (Coordinator) { Coordinator->Tick(Dt); }
			if (Scene)
			{
				Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
				Scene->StartFrame();
				Scene->WaitPhysScenes();
				Scene->EndFrame();
			}
		}
		if (Scene) { Scene->WaitSolverTasks(); }
	}

	bool BeginPlay(UWorld* World)
	{
		if (!World || !World->GetWorldSettings()) { return false; }
		if (!World->HasBegunPlay()) { World->GetWorldSettings()->NotifyBeginPlay(); }
		return World->HasBegunPlay();
	}

	struct FProp
	{
		AActor* Actor = nullptr;
		UStaticMeshComponent* Mesh = nullptr;
		URunePhysicsComponent* Physics = nullptr;
		UMaterialStateComponent* Material = nullptr;
	};

	// Cube prop with rune physics + material state (production AddToActor path).
	// Simulating bodies get a density-derived mass override and the PhysicsActor
	// profile; static bodies keep BlockAll so casts/traces hit them.
	FProp SpawnProp(UWorld* World, const FVector& Location, float Scale,
		EMaterialType Material, const FMaterialProfile& Profile, bool bSimulate)
	{
		FProp Prop;
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!World || !Cube) { return Prop; }
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Prop.Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
		if (!Prop.Actor) { return Prop; }
		Prop.Mesh = NewObject<UStaticMeshComponent>(Prop.Actor);
		Prop.Actor->SetRootComponent(Prop.Mesh);
		Prop.Mesh->SetStaticMesh(Cube);
		Prop.Mesh->SetRelativeScale3D(FVector(Scale));
		Prop.Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Prop.Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Prop.Mesh->RegisterComponent();
		if (bSimulate)
		{
			Prop.Mesh->SetCollisionProfileName(TEXT("PhysicsActor"));
			Prop.Mesh->SetPhysMaterialOverride(ZeroRestitutionMaterial());
			Prop.Mesh->SetSimulatePhysics(true);
			Prop.Mesh->SetLinearDamping(0.f);
			Prop.Mesh->SetAngularDamping(0.f);
			const FRunePhysicsProfile RuneProfile = FRunePhysicsProfile::FromMaterial(Material, 0.f);
			Prop.Mesh->SetMassOverrideInKg(NAME_None, RuneProfile.DensityKgPerM3 * FMath::Cube(Scale), true);
		}
		Prop.Physics = URunePhysicsComponent::AddToActor(Prop.Actor, Material, 0.f);
		Prop.Material = NewObject<UMaterialStateComponent>(Prop.Actor);
		Prop.Material->Profile = Profile;
		Prop.Material->MassKg = 10.f;
		Prop.Actor->AddInstanceComponent(Prop.Material);
		Prop.Material->RegisterComponent();
		Prop.Actor->SetActorLocation(Location);
		return Prop;
	}

	// CANON §7 granite: E=50 GPa, alpha=8e-6 1/K, tensile 15.78 MPa.
	FMaterialProfile Granite()
	{
		FMaterialProfile P = MakeStoneProfile();
		P.MaterialName = FName(TEXT("Granite"));
		P.YoungModulus_GPa = 50.f;
		P.ThermalExpansion_1perK = 8.0e-6f;
		P.TensileStrength_MPa = 15.78f;
		return P;
	}

	// Liquid water at 293.15 K: enthalpy uninitialized so the first AddHeatEnergy
	// derives it from Temperature_K (legacy-state path), Phase/SolidFraction set
	// to the liquid state the temperature implies.
	FMaterialProfile LiquidWater()
	{
		FMaterialProfile P = MakeWaterProfile();
		P.Temperature_K = 293.15f;
		P.Phase = EMaterialPhase::Liquid;
		P.SolidFraction = 0.f;
		P.InternalEnergy_J = 0.f;
		return P;
	}

	// Static ground slab, 1000 cm thick (defeats discrete-step tunnelling).
	AActor* SpawnGround(UWorld* World)
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!World || !Cube) { return nullptr; }
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Ground = World->SpawnActor<AActor>(FVector(0.f, 0.f, -500.f), FRotator::ZeroRotator, Params);
		if (!Ground) { return nullptr; }
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Ground);
		Ground->SetRootComponent(Mesh);
		Mesh->SetStaticMesh(Cube);
		Mesh->SetRelativeScale3D(FVector(40.f, 40.f, 10.f));
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Mesh->SetPhysMaterialOverride(ZeroRestitutionMaterial());
		Mesh->RegisterComponent();
		Mesh->SetSimulatePhysics(false);
		Ground->SetActorLocation(FVector(0.f, 0.f, -500.f));
		return Ground;
	}

	void FindFragments(UWorld* World, const FVector& Center, float RadiusCm,
		UGeometryCollectionComponent*& OutGc, AActor*& OutGcActor, ARuneVoxelBlock*& OutVoxel)
	{
		OutGc = nullptr; OutGcActor = nullptr; OutVoxel = nullptr;
		if (!World) { return; }
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = *It;
			if (!Actor || FVector::Dist(Actor->GetActorLocation(), Center) > RadiusCm) { continue; }
			if (UGeometryCollectionComponent* Gc = Actor->FindComponentByClass<UGeometryCollectionComponent>())
			{
				OutGc = Gc; OutGcActor = Actor;
			}
			if (ARuneVoxelBlock* Voxel = Cast<ARuneVoxelBlock>(Actor))
			{
				OutVoxel = Voxel;
			}
		}
	}

	bool PumpUntilFractured(UWorld* World, URunePhysicsComponent* Physics, float MaxSeconds)
	{
		if (!Physics) { return false; }
		const float Chunk = 0.1f;
		for (float Elapsed = 0.f; Elapsed < MaxSeconds && !Physics->IsImpactFractured(); Elapsed += Chunk)
		{
			StepPhysics(World, Chunk);
		}
		return Physics->IsImpactFractured();
	}
}

// 1. FIRE -> FREEZE composition: heat soaks the core, freeze drops the bulk, the
// COOLING gradient (surface < core) crosses tensile and fractures the granite.
// Water cycles Liquid -> Solid -> Liquid through the enthalpy model.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldCompFireThenFreezeTest,
	"Game.Runes.FieldComposition.FireThenFreeze",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldCompFireThenFreezeTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("FieldCompFireFreeze"));
	UWorld* W = World.Get();
	if (!TestTrue(TEXT("world begun play"), FieldComp::BeginPlay(W))) { return false; }

	// Thin body (1 cm cube): core tau ~ h^2/diffusivity is small enough that a
	// sustained fire soaks the core in ~60 s — the cooling-shock composition is
	// reachable in gameplay time (a thick core never heats, so cooling it cannot
	// build a gradient).
	FieldComp::FProp Granite = FieldComp::SpawnProp(W, FVector(0.f, 0.f, 50.f), 0.01f,
		EMaterialType::Stone, FieldComp::Granite(), false);
	if (!TestNotNull(TEXT("granite physics"), Granite.Physics) || !TestNotNull(TEXT("granite material"), Granite.Material))
	{
		return false;
	}
	Granite.Material->UpdateThermalNodes(0.016f);
	TestFalse(TEXT("no shock at equilibrium"), Granite.Material->bThermalShock);

	FRuneCastContext Ctx;
	Ctx.CastDirection = FVector::ForwardVector;
	Ctx.HitPosition = Granite.Actor->GetActorLocation();

	// PRODUCTION fire cast, then sustained node integration so the core soaks
	// hot (compressed time: the same integrator the thermal subsystem runs each
	// tick; a held fire on the body is the gameplay analogue).
	Granite.Physics->ApplyCast({ FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector } }, Ctx);
	const float HotBulkT = Granite.Material->Profile.Temperature_K;
	TestTrue(TEXT("fire cast heated the granite"), HotBulkT > 350.f);
	for (int32 i = 0; i < 12; ++i) { Granite.Material->UpdateThermalNodes(5.f); }
	TestTrue(TEXT("sustained fire soaked the core hot (>330 K)"), Granite.Material->CoreTemperatureK > 330.f);

	// PRODUCTION freeze cast on the hot body: bulk drops, surface follows fast,
	// core lags — the cooling gradient is the composition signature.
	Granite.Physics->ApplyCast({ FRune{ ERuneId::Isa, 1.0f, FVector::ZeroVector } }, Ctx);
	TestTrue(TEXT("freeze cast dropped the bulk temperature"),
		Granite.Material->Profile.Temperature_K < HotBulkT - 50.f);
	for (int32 i = 0; i < 4; ++i) { Granite.Material->UpdateThermalNodes(0.25f); }
	TestTrue(TEXT("cooling gradient: surface colder than core (fire->freeze composition)"),
		Granite.Material->SurfaceTemperatureK < Granite.Material->CoreTemperatureK - 30.f);
	TestTrue(TEXT("fire->freeze reaches the D2 tensile decision"), Granite.Material->bThermalShock);
	TestTrue(TEXT("cooling stress is real SI (> tensile 15.78 MPa)"),
		Granite.Material->GetThermalShockStressPa() > 15.78e6f);

	// The fixed step consumes the decision through the shared production trigger.
	FieldComp::StepPhysics(W, 0.3f);
	TestTrue(TEXT("fire->freeze gradient fractured the granite"), Granite.Physics->IsImpactFractured());
	TestTrue(TEXT("fractured granite is hidden"), Granite.Actor->IsHidden());
	UGeometryCollectionComponent* Gc = nullptr; AActor* GcActor = nullptr; ARuneVoxelBlock* Voxel = nullptr;
	FieldComp::FindFragments(W, Granite.Actor->GetActorLocation(), 500.f, Gc, GcActor, Voxel);
	TestTrue(TEXT("thermal-shock fracture produced source fragments (GC or voxel)"), Gc != nullptr || Voxel != nullptr);

	// Control: gentle -5 K cooling stays far below tensile — the body holds.
	FieldComp::FProp Cool = FieldComp::SpawnProp(W, FVector(1500.f, 0.f, 50.f), 0.5f,
		EMaterialType::Stone, FieldComp::Granite(), false);
	if (!TestNotNull(TEXT("control physics"), Cool.Physics) || !TestNotNull(TEXT("control material"), Cool.Material))
	{
		return false;
	}
	Cool.Material->UpdateThermalNodes(0.016f);
	Cool.Material->ApplyHeat(-5.f);
	for (int32 i = 0; i < 4; ++i) { Cool.Material->UpdateThermalNodes(0.25f); }
	TestFalse(TEXT("gentle cooling does not reach the tensile decision"), Cool.Material->bThermalShock);
	FieldComp::StepPhysics(W, 0.3f);
	TestFalse(TEXT("gently cooled granite does NOT fracture"), Cool.Physics->IsImpactFractured());
	TestFalse(TEXT("gently cooled granite stays visible"), Cool.Actor->IsHidden());

	// Water phase cycle through the SAME production casts: freeze -> Solid with
	// SolidFraction 1, fire back -> Liquid. Phase is enthalpy output, not a pair.
	FieldComp::FProp Water = FieldComp::SpawnProp(W, FVector(3000.f, 0.f, 50.f), 0.5f,
		EMaterialType::Water, FieldComp::LiquidWater(), false);
	if (!TestNotNull(TEXT("water physics"), Water.Physics) || !TestNotNull(TEXT("water material"), Water.Material))
	{
		return false;
	}
	TestEqual(TEXT("water starts liquid"), Water.Material->GetPhase(), EMaterialPhase::Liquid);
	Water.Physics->ApplyCast({ FRune{ ERuneId::Isa, 1.0f, FVector::ZeroVector } }, Ctx);
	TestEqual(TEXT("freeze cast turned water to Solid"), Water.Material->GetPhase(), EMaterialPhase::Solid);
	TestEqual(TEXT("frozen water is fully solid (SolidFraction 1)"), Water.Material->Profile.SolidFraction, 1.f, 1e-3f);
	TestTrue(TEXT("frozen water is below the melting point"), Water.Material->Profile.Temperature_K < 273.15f);
	Water.Physics->ApplyCast({ FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector } }, Ctx);
	TestEqual(TEXT("fire cast melted the ice back to Liquid"), Water.Material->GetPhase(), EMaterialPhase::Liquid);
	return true;
}

// 2. FIRE + WATER -> STEAM: the fire cast's enthalpy crosses the vaporization
// plateau (Gas emerges from latent heat, no reaction-table pair), the freeze
// cast deposits the steam back to Solid.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldCompFireWaterSteamTest,
	"Game.Runes.FieldComposition.FireWaterSteam",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldCompFireWaterSteamTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("FieldCompSteam"));
	UWorld* W = World.Get();
	if (!TestTrue(TEXT("world begun play"), FieldComp::BeginPlay(W))) { return false; }

	FieldComp::FProp Water = FieldComp::SpawnProp(W, FVector(0.f, 0.f, 50.f), 0.5f,
		EMaterialType::Water, FieldComp::LiquidWater(), false);
	if (!TestNotNull(TEXT("water physics"), Water.Physics) || !TestNotNull(TEXT("water material"), Water.Material))
	{
		return false;
	}
	TestEqual(TEXT("water starts liquid at 293 K"), Water.Material->GetPhase(), EMaterialPhase::Liquid);

	FRuneCastContext Ctx;
	Ctx.CastDirection = FVector::ForwardVector;
	Ctx.HitPosition = Water.Actor->GetActorLocation();

	// PRODUCTION sustained fire: waters SI heat capacity attenuates each cast
	// (TemperatureDelta / EffectiveHeatCapacity) and the vaporization plateau
	// absorbs 2.26 MJ/kg — steam EMERGES after enough casts, no scripted pair.
	int32 FireCasts = 0;
	while (Water.Material->GetPhase() != EMaterialPhase::Gas && FireCasts < 80)
	{
		Water.Physics->ApplyCast({ FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector } }, Ctx);
		++FireCasts;
	}
	TestEqual(TEXT("fire + water composed into steam (Gas phase)"), Water.Material->GetPhase(), EMaterialPhase::Gas);
	TestTrue(TEXT("steam is at/above the boiling point"), Water.Material->Profile.Temperature_K >= 373.15f);
	TestEqual(TEXT("steam carries no solid fraction"), Water.Material->Profile.SolidFraction, 0.f, 1e-3f);
	TestTrue(TEXT("latent-heat budget made steam cost more than one cast"), FireCasts > 1);
	TestFalse(TEXT("steam does not fracture (liquid/gas guard)"), Water.Physics->IsImpactFractured());

	// PRODUCTION sustained freeze: steam condenses, freezes, deposits to Solid.
	int32 IceCasts = 0;
	while (Water.Material->GetPhase() != EMaterialPhase::Solid && IceCasts < 80)
	{
		Water.Physics->ApplyCast({ FRune{ ERuneId::Isa, 1.0f, FVector::ZeroVector } }, Ctx);
		++IceCasts;
	}
	TestEqual(TEXT("freeze cast deposited steam back to Solid"), Water.Material->GetPhase(), EMaterialPhase::Solid);
	TestEqual(TEXT("deposited ice is fully solid"), Water.Material->Profile.SolidFraction, 1.f, 1e-3f);
	TestTrue(TEXT("deposited ice is below the melting point"), Water.Material->Profile.Temperature_K < 273.15f);
	return true;
}

// 3. GRAVITY + THERMAL composition: a well-pulled impact fractures a pre-heated
// body and the fragments carry the fire's LIVE thermal state (T/charge) — two
// field operators compose on one body through production state inheritance.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldCompGravityThermalTest,
	"Game.Runes.FieldComposition.GravityThermal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFieldCompGravityThermalTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("FieldCompGravTherm"));
	UWorld* W = World.Get();
	if (!TestTrue(TEXT("world begun play"), FieldComp::BeginPlay(W))) { return false; }
	if (!TestNotNull(TEXT("ground slab"), FieldComp::SpawnGround(W))) { return false; }
	const FRunePhysicsProfile StoneProfile = FRunePhysicsProfile::FromMaterial(EMaterialType::Stone, 0.f);
	const float StoneThr = URunePhysicsComponent::EffectiveImpactThreshold(StoneProfile);

	// Control: 20 cm stone, 10 m free fall WITHOUT a well -> load ~21 < 30, intact.
	FieldComp::FProp Control = FieldComp::SpawnProp(W, FVector(1500.f, 0.f, 1000.f), 0.2f,
		EMaterialType::Stone, MakeStoneProfile(), true);
	if (!TestNotNull(TEXT("control physics"), Control.Physics)) { return false; }
	FieldComp::StepPhysics(W, 2.f);
	TestFalse(TEXT("free-fall control does NOT fracture"), Control.Physics->IsImpactFractured());
	TestTrue(TEXT("control load below the stone threshold"),
		Control.Physics->GetLastImpactLoad() > 0.f && Control.Physics->GetLastImpactLoad() < StoneThr);
	const float ControlLoad = Control.Physics->GetLastImpactLoad();
	Control.Actor->Destroy();

	// Test body: same cube, PRE-HEATED by two production fire casts, then pulled
	// by the well into the ground. The thermal field and the gravity field act on
	// the SAME body; the fracture product must carry both effects.
	FieldComp::FProp Stone = FieldComp::SpawnProp(W, FVector(150.f, 0.f, 1000.f), 0.2f,
		EMaterialType::Stone, MakeStoneProfile(), true);
	if (!TestNotNull(TEXT("heated stone physics"), Stone.Physics) || !TestNotNull(TEXT("heated stone material"), Stone.Material))
	{
		return false;
	}
	FRuneCastContext Ctx;
	Ctx.CastDirection = FVector::ForwardVector;
	Ctx.HitPosition = Stone.Actor->GetActorLocation();
	Stone.Physics->ApplyCast({ FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector } }, Ctx);
	Stone.Physics->ApplyCast({ FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector } }, Ctx);
	TestTrue(TEXT("fire casts heated the stone above 450 K"), Stone.Material->Profile.Temperature_K > 450.f);
	Stone.Physics->ApplyContactChargeDelta(FieldComp::ChargeMarker);

	AGravityWellActor* Well = AGravityWellActor::SpawnWell(W, FVector(0.f, 0.f, -400.f),
		1500.f, 3000.f, 8.f, FString(), 0);
	if (!TestNotNull(TEXT("gravity well spawned"), Well)) { return false; }
	if (!Well->HasActorBegunPlay()) { Well->DispatchBeginPlay(); }

	TestTrue(TEXT("well-pulled heated stone fractures on ground impact"),
		FieldComp::PumpUntilFractured(W, Stone.Physics, 3.f));
	TestTrue(TEXT("impact load exceeded the stone threshold"), Stone.Physics->GetLastImpactLoad() > StoneThr);
	TestTrue(TEXT("well pull added impact energy beyond the free-fall control"),
		Stone.Physics->GetLastImpactLoad() > ControlLoad);

	UGeometryCollectionComponent* Gc = nullptr; AActor* GcActor = nullptr; ARuneVoxelBlock* Voxel = nullptr;
	FieldComp::FindFragments(W, Stone.Actor->GetActorLocation(), 400.f, Gc, GcActor, Voxel);
	if (!TestTrue(TEXT("gravity-thermal fracture produced source fragments"), Gc != nullptr || Voxel != nullptr))
	{
		Well->Destroy();
		return false;
	}
	if (Gc)
	{
		URunePhysicsComponent* FragPhys = GcActor->FindComponentByClass<URunePhysicsComponent>();
		if (TestNotNull(TEXT("GC fragment carries rune physics"), FragPhys))
		{
			TestTrue(TEXT("fragments carry the fire's LIVE heat (>350 K after the fall)"),
				FragPhys->GetTemperature() > 350.f);
			TestTrue(TEXT("fragments carry the live charge marker"),
				FragPhys->GetStoredCharge() > 0.5f * FieldComp::ChargeMarker);
		}
		UMaterialStateComponent* FragMat = GcActor->FindComponentByClass<UMaterialStateComponent>();
		if (TestNotNull(TEXT("GC fragment carries material state"), FragMat))
		{
			TestTrue(TEXT("fragment enthalpy profile inherited the fire's heat"),
				FragMat->Profile.Temperature_K > 350.f);
		}
	}
	else
	{
		URunePhysicsComponent* DebrisPhys = Voxel->GetDebrisPhysics();
		if (TestNotNull(TEXT("voxel debris physics"), DebrisPhys))
		{
			TestTrue(TEXT("voxel debris carries the fire's LIVE heat (>350 K)"),
				DebrisPhys->GetTemperature() > 350.f);
		}
	}
	Well->Destroy();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS