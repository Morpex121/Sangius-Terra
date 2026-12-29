// OWNER universal fracture: ONE production backend (FractureGCProductionFracture:
// GC cut of the target's own mesh + material + live T/Phase/Charge inheritance,
// voxel source-mesh debris fallback) fed by MULTIPLE triggers, all reachable in
// normal gameplay:
//   1. CUT RUNE (Claw) — real CastAtCursor shatters the aimed prop directly,
//      no thermal shock / pre-heated fixture required;
//   2. GRAVITY TIDAL — a resonance-scaled well tears simulating bodies whose
//      differential-gravity stress exceeds their material strength (low R no);
//   3. PUBLIC TRIGGER — FractureGCTriggerFracture / ApplyFractureStress, the
//      melee-stub interface any future stress source calls;
//   4. THERMAL GRADIENT — the D2 decision (sigma = E*alpha*dT > tensile) from a
//      plain fire cast reaches production fracture (granite 15.78 MPa reachable).
// Unity discipline (AGENTS §3): UnivFract* prefix on every file-local helper,
// no file-scope using-directives, qualified enums. Fixture idiom: transient
// FWorld + NotifyBeginPlay (production spawn sequence), real Chaos frames +
// explicit coordinator tick (ImpactFractStepPhysics idiom), possessed
// ATestRoomPlayerCharacter with forced camera POV (PenCast idiom).

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RuneVoxelBlock.h"
#include "Runes/GravityWellActor.h"
#include "Runes/HealthComponent.h"
#include "Materials/FractureGC.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Levels/TestRoomGameMode.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "UObject/Package.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "GeometryCollection/GeometryCollection.h"
#include "PhysicsProxy/GeometryCollectionPhysicsProxy.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

namespace UnivFract
{
	// Charge marker below EMTuning::LightningChargeThreshold (10) so no discharge
	// zeroes it mid-pump; distinctive against the nominal 0 (ImpactFract idiom).
	constexpr float ChargeMarker = 7.5f;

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
			// Explicit fixed-step drive: the transient world's tickable-subsystem
			// gating must not decide whether the fracture triggers run.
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

	// Stone cube prop (Scale = side in metres; the engine cube is 1 m) with rune
	// physics (threshold + live-state authority) and a material-state component
	// (T/Phase inheritance source). Visibility blocks so the cursor trace hits it.
	FProp SpawnStoneProp(UWorld* World, const FVector& Location, float Scale,
		bool bSimulate, float LinearDamping = 0.f)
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
			Prop.Mesh->SetSimulatePhysics(true);
			Prop.Mesh->SetEnableGravity(false);
			Prop.Mesh->SetLinearDamping(LinearDamping);
			Prop.Mesh->SetAngularDamping(LinearDamping);
			const FRunePhysicsProfile Profile = FRunePhysicsProfile::FromMaterial(EMaterialType::Stone, 0.f);
			Prop.Mesh->SetMassOverrideInKg(NAME_None, Profile.DensityKgPerM3 * FMath::Cube(Scale), true);
		}
		Prop.Physics = URunePhysicsComponent::AddToActor(Prop.Actor, EMaterialType::Stone, 0.f);
		Prop.Material = NewObject<UMaterialStateComponent>(Prop.Actor);
		Prop.Material->Profile = MakeStoneProfile();
		Prop.Material->MassKg = 100.f;
		Prop.Actor->AddInstanceComponent(Prop.Material);
		Prop.Material->RegisterComponent();
		Prop.Actor->SetActorLocation(Location);
		return Prop;
	}

	// Production fragment carriers land in TWO places: the voxel fallback anchors
	// at the source, the GC path spawns a bare AActor carrier that can sit at the
	// world origin (ImpactFractFindFragments idiom). Search both neighbourhoods.
	void FindFragmentsNear(UWorld* World, const FVector& Center, float RadiusCm,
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

	void FindFragments(UWorld* World, const FVector& SourceCenter, float RadiusCm,
		UGeometryCollectionComponent*& OutGc, AActor*& OutGcActor, ARuneVoxelBlock*& OutVoxel)
	{
		FindFragmentsNear(World, SourceCenter, RadiusCm, OutGc, OutGcActor, OutVoxel);
		if (!OutGc && !OutVoxel)
		{
			FindFragmentsNear(World, FVector::ZeroVector, RadiusCm, OutGc, OutGcActor, OutVoxel);
		}
	}

	// Leaf pieces of the rest collection: the cut of the SOURCE mesh produced
	// them (PlaneCutter), not a generic cube spawn. ConvexHull attribute proves
	// the runtime clustered-collection pipeline ran on the extracted arrays.
	int32 CountLeafPieces(UGeometryCollectionComponent* Comp)
	{
		const UGeometryCollection* Rest = Comp ? Comp->GetRestCollection() : nullptr;
		if (!Rest) { return 0; }
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = Rest->GetGeometryCollection();
		if (!Coll.IsValid()) { return 0; }
		const FGeometryCollection* C = Coll.Get();
		int32 Count = 0;
		for (int32 Index = 0; Index < C->Parent.Num(); ++Index)
		{
			if (C->Children[Index].Num() == 0 && C->TransformToGeometryIndex[Index] != INDEX_NONE) { ++Count; }
		}
		return Count;
	}

	bool HasConvexHull(UGeometryCollectionComponent* Comp)
	{
		const UGeometryCollection* Rest = Comp ? Comp->GetRestCollection() : nullptr;
		if (!Rest) { return false; }
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = Rest->GetGeometryCollection();
		return Coll.IsValid()
			&& Coll->HasAttribute(FGeometryCollection::ConvexHullAttribute, FGeometryCollection::ConvexGroup);
	}

	// Broken-piece count (ImpactFractCountDynamicLeaves idiom): leaf transforms
	// whose particle became dynamic after the crumble released them.
	int32 CountDynamicLeaves(UGeometryCollectionComponent* Comp)
	{
		FGeometryCollectionPhysicsProxy* Proxy = Comp ? Comp->GetPhysicsProxy() : nullptr;
		const UGeometryCollection* Rest = Comp ? Comp->GetRestCollection() : nullptr;
		if (!Proxy || !Rest) { return 0; }
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = Rest->GetGeometryCollection();
		if (!Coll.IsValid()) { return 0; }
		const FGeometryCollection* C = Coll.Get();
		int32 Count = 0;
		for (int32 Index = 0; Index < C->Parent.Num(); ++Index)
		{
			if (C->Children[Index].Num() == 0 && C->TransformToGeometryIndex[Index] != INDEX_NONE)
			{
				FGeometryCollectionPhysicsProxy::FClusterHandle* Handle = Proxy->GetParticle_Internal(Index);
				if (Handle && Handle->IsDynamic()) { ++Count; }
			}
		}
		return Count;
	}

	// CANON §7 granite: E=50 GPa, alpha=8e-6 1/K, tensile 15.78 MPa (ThermalShock
	// idiom). The tensile datum is what makes the D2 gradient decision reachable.
	FMaterialProfile CanonGranite()
	{
		FMaterialProfile P = MakeStoneProfile();
		P.MaterialName = FName(TEXT("Granite"));
		P.YoungModulus_GPa = 50.f;
		P.ThermalExpansion_1perK = 8.0e-6f;
		P.TensileStrength_MPa = 15.78f;
		return P;
	}
}

// 1. CUT RUNE: a real production CastAtCursor with a lead Claw rune shatters the
// aimed visible mesh prop into GC source-mesh fragments (not generic cubes) with
// live T/Charge inheritance — no thermal shock, no pre-heated fixture.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnivFractCutRuneShattersTest,
	"Game.Runes.CutRuneShatters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnivFractCutRuneShattersTest::RunTest(const FString& Parameters)
{
	using namespace UnivFract;
	CreatureFightFixture::FWorld World(TEXT("UnivFractCutRune"));
	UWorld* W = World.Get();
	if (!TestTrue(TEXT("world begun play (production spawn sequence)"), BeginPlay(W))) { return false; }

	// Possessed pawn + forced camera POV along +X (PenCast production idiom).
	ATestRoomPlayerCharacter* Pawn = W->SpawnActor<ATestRoomPlayerCharacter>(
		FVector(0, 0, 80), FRotator::ZeroRotator);
	APlayerController* PC = W->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("pawn"), Pawn) || !TestNotNull(TEXT("controller"), PC)) { return false; }
	PC->Possess(Pawn);
	if (USpringArmComponent* Boom = Pawn->FindComponentByClass<USpringArmComponent>())
	{
		Boom->TargetArmLength = 0.f;
	}
	PC->SetControlRotation(FRotator::ZeroRotator);
	Pawn->SetActorRotation(FRotator::ZeroRotator);
	if (PC->PlayerCameraManager) { PC->PlayerCameraManager->UpdateCamera(0.f); }
	FVector ViewLoc; FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);
	const FVector Dir = ViewRot.Vector();

	// Visible stone prop ON the camera ray, at ambient temperature (no pre-heat).
	const FVector PropLoc = ViewLoc + Dir * 1000.f;
	FProp Prop = SpawnStoneProp(W, PropLoc, 0.5f, false);
	if (!TestNotNull(TEXT("prop physics"), Prop.Physics) || !TestNotNull(TEXT("prop material"), Prop.Material))
	{
		return false;
	}
	Prop.Physics->ApplyContactChargeDelta(ChargeMarker);
	Prop.Physics->ApplyContactHeatDelta(40.f);
	const float SourceT = Prop.Physics->GetTemperature();
	const float SourceCharge = Prop.Physics->GetStoredCharge();
	TestTrue(TEXT("prop starts at ambient-ish temperature (no pre-heated fixture)"), SourceT < 350.f);
	UMaterialInterface* PropMaterial = Prop.Mesh->GetMaterial(0);

	URuneLoadoutComponent* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
	URuneCasterComponent* Caster = Pawn->FindComponentByClass<URuneCasterComponent>();
	UResonanceComponent* Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
	if (!TestNotNull(TEXT("loadout"), Loadout) || !TestNotNull(TEXT("caster"), Caster)
		|| !TestNotNull(TEXT("resonance"), Resonance))
	{
		return false;
	}
	Caster->TraceDistance = 3000.f;
	Resonance->DebugSetStateForTesting(10.f, 0.f);
	TestTrue(TEXT("Claw is the cut rune (picker mapping)"), RuneCutMapping::IsCutRune(ERuneId::Claw));

	// PRODUCTION cast: Q -> CastAtCursor -> trace -> cut dispatch -> payment.
	Loadout->DebugSetPendingChainForTesting({ FRune{ ERuneId::Claw, 1.0f, FVector::ZeroVector } });
	TestTrue(TEXT("cut-rune cast accepted (the cut IS a physical outcome)"), Caster->CastAtCursor());
	TestTrue(TEXT("cut source is hidden (production fracture signal)"), Prop.Actor->IsHidden());

	UGeometryCollectionComponent* Gc = nullptr; AActor* GcActor = nullptr; ARuneVoxelBlock* Voxel = nullptr;
	FindFragments(W, PropLoc, 500.f, Gc, GcActor, Voxel);
	if (!TestNotNull(TEXT("cut produced GC source-mesh fragments (primary path)"), Gc)) { return false; }
	TestEqual(TEXT("GC fragments carry the prop's OWN material"), Gc->GetMaterial(0), PropMaterial);
	TestTrue(TEXT("fragments are a cut of the source mesh (>=4 leaf pieces)"), CountLeafPieces(Gc) >= 4);
	TestTrue(TEXT("runtime convex-hull pipeline ran on the extracted source arrays"), HasConvexHull(Gc));
	URunePhysicsComponent* FragPhys = GcActor->FindComponentByClass<URunePhysicsComponent>();
	if (TestNotNull(TEXT("GC fragment carries rune physics"), FragPhys))
	{
		TestEqual(TEXT("fragment inherits the source temperature"), FragPhys->GetTemperature(), SourceT, 0.5f);
		TestTrue(TEXT("fragment inherits a substantial live charge"), FragPhys->GetStoredCharge() > 0.5f * ChargeMarker);
		TestEqual(TEXT("fragment charge matches the source live charge"), FragPhys->GetStoredCharge(), SourceCharge, 0.5f);
	}
	UMaterialStateComponent* FragMat = GcActor->FindComponentByClass<UMaterialStateComponent>();
	if (TestNotNull(TEXT("GC fragment carries material state (T/Phase parity)"), FragMat))
	{
		TestEqual(TEXT("fragment material profile matches the source"), FragMat->Profile.MaterialName, Prop.Material->Profile.MaterialName);
	}

	// The deferred production crumble releases the pieces on real Chaos frames.
	StepPhysics(W, 1.5f);
	TestTrue(TEXT("GC root broke into its pieces (IsRootBroken)"), Gc->IsRootBroken());
	TestTrue(TEXT("source-mesh pieces released (dynamic leaves)"), CountDynamicLeaves(Gc) > 0);
	return true;
}

// 2. GRAVITY TIDAL: a high-resonance star's field tears a simulating stone whose
// differential-gravity stress exceeds its strength; a low-resonance star's small
// field never reaches the same body. Resonance scaling is the SpawnWell contract
// (Mu and RadiusCm scale with the cosmic radius), so higher R tears more.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnivFractGravityTidalTearsTest,
	"Game.Levels.GravityTidalTears",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnivFractGravityTidalTearsTest::RunTest(const FString& Parameters)
{
	using namespace UnivFract;
	CreatureFightFixture::FWorld World(TEXT("UnivFractTidal"));
	UWorld* W = World.Get();
	if (!TestTrue(TEXT("world begun play"), BeginPlay(W))) { return false; }

	const FRunePhysicsProfile StoneProfile = FRunePhysicsProfile::FromMaterial(EMaterialType::Stone, 0.f);
	const float StoneThr = URunePhysicsComponent::EffectiveImpactThreshold(StoneProfile);

	// High R (900): star radius 1400 uu, Mu resonance-scaled ~10720. Low R (1):
	// radius 240 uu, Mu ~1838. Wells 200 m apart so neither pulls the other's body
	// (pull reach floor 4000 uu). Bodies: 1 m stone cubes 3 m from each centre —
	// INSIDE the high-R field, OUTSIDE the low-R field. Heavy damping holds them
	// near their start for the pump window (the well pull is a velocity change).
	const float HighRadius = RunePhysicsTuning::CosmicRadiusUU(900.f);
	const float LowRadius = RunePhysicsTuning::CosmicRadiusUU(1.f);
	const float MuScaleHigh = HighRadius / RunePhysicsTuning::CosmicRadiusUU(10.f);
	const float MuHigh = 2500.f * MuScaleHigh;

	// Bodies FIRST so each well's BeginPlay candidate gather sees its own body
	// immediately (the periodic re-gather would otherwise delay the first pull).
	FProp HighBody = SpawnStoneProp(W, FVector(300.f, 0.f, 0.f), 1.f, true, 500.f);
	FProp LowBody = SpawnStoneProp(W, FVector(20300.f, 0.f, 0.f), 1.f, true, 500.f);
	if (!TestNotNull(TEXT("high-R body physics"), HighBody.Physics)
		|| !TestNotNull(TEXT("low-R body physics"), LowBody.Physics))
	{
		return false;
	}
	HighBody.Physics->ApplyContactChargeDelta(ChargeMarker);
	const float SourceCharge = HighBody.Physics->GetStoredCharge();

	AGravityWellActor* HighWell = AGravityWellActor::SpawnWell(W, FVector::ZeroVector,
		HighRadius, 2500.f, 30.f, FString(), 1);
	AGravityWellActor* LowWell = AGravityWellActor::SpawnWell(W, FVector(20000.f, 0.f, 0.f),
		LowRadius, 2500.f, 30.f, FString(), 1);
	if (!TestNotNull(TEXT("high-R star spawned"), HighWell) || !TestNotNull(TEXT("low-R star spawned"), LowWell))
	{
		return false;
	}
	if (!HighWell->HasActorBegunPlay()) { HighWell->DispatchBeginPlay(); }
	if (!LowWell->HasActorBegunPlay()) { LowWell->DispatchBeginPlay(); }

	// The tidal math itself: sigma = 4*rho*Mu*R_body^2/dist^3 at 3 m for the 1 m
	// cube (sphere radius sqrt(3)/2 m) exceeds the stone threshold at high R.
	const float BodyRadiusM = FMath::Sqrt(3.f) * 0.5f;
	const float SigmaHighPa = 4.f * StoneProfile.DensityKgPerM3 * MuHigh
		* FMath::Square(BodyRadiusM) / FMath::Cube(3.f);
	const float LoadHigh = SigmaHighPa * 1.0e-6f * FractureGC::FractureGCShockUnitsPerMPa;
	TestTrue(TEXT("high-R tidal stress exceeds the stone effective threshold"), LoadHigh > StoneThr);
	TestTrue(TEXT("low-R body starts OUTSIDE its small field (300 > 240 uu)"), 300.f > LowRadius);

	// Isolate birth before either the world or the explicit coordinator drive advances decay.
	HighWell->Tick(RunePhysicsTuning::FixedStepSeconds);
	UGeometryCollectionComponent* BirthGc = nullptr;
	AActor* BirthActor = nullptr;
	ARuneVoxelBlock* BirthVoxel = nullptr;
	FindFragments(W, HighBody.Actor->GetActorLocation(), 500.f, BirthGc, BirthActor, BirthVoxel);
	if (!TestTrue(TEXT("tidal debris exists at birth"), BirthGc || BirthVoxel)) { return false; }
	if (BirthGc)
	{
		auto* Born = BirthActor->FindComponentByClass<URunePhysicsComponent>();
		if (!TestNotNull(TEXT("born GC carries rune physics"), Born)) { return false; }
		TestEqual(TEXT("fragment charge matches the source live charge"), Born->GetStoredCharge(), SourceCharge, 0.001f);
	}
	auto* GravityClock = W->GetSubsystem<URunePhysicsWorldSubsystem>();
	if (!TestNotNull(TEXT("gravity test coordinator"), GravityClock)) { return false; }
	const int32 StartStep = GravityClock->GetExchangeSteps();
	StepPhysics(W, 0.5f);
	TestTrue(TEXT("high-R tidal field tore the stone (public trigger fired)"), HighBody.Physics->IsImpactFractured());
	TestTrue(TEXT("torn stone is hidden (production fracture signal)"), HighBody.Actor->IsHidden());
	TestFalse(TEXT("low-R field does NOT tear the same stone"), LowBody.Physics->IsImpactFractured());
	TestFalse(TEXT("low-R stone stays visible"), LowBody.Actor->IsHidden());
	// Both wells die before the crumble pump: a living low-R well would keep
	// pulling its body into the small field over the longer window.
	LowWell->Destroy();
	HighWell->Destroy();

	UGeometryCollectionComponent* Gc = nullptr; AActor* GcActor = nullptr; ARuneVoxelBlock* Voxel = nullptr;
	FindFragments(W, HighBody.Actor->GetActorLocation(), 500.f, Gc, GcActor, Voxel);
	if (!TestTrue(TEXT("tidal tear produced source fragments (GC or voxel)"), Gc != nullptr || Voxel != nullptr))
	{
		return false;
	}
	if (Gc)
	{
		TestEqual(TEXT("GC fragments carry the stone's material"), Gc->GetMaterial(0), HighBody.Mesh->GetMaterial(0));
		URunePhysicsComponent* FragPhys = GcActor->FindComponentByClass<URunePhysicsComponent>();
		if (TestNotNull(TEXT("GC fragment carries rune physics"), FragPhys))
		{
			TestTrue(TEXT("fragment inherits a substantial live charge"), FragPhys->GetStoredCharge() > 0.5f * ChargeMarker);
			TestTrue(TEXT("same GC survives the pump"), Gc == BirthGc);
			const int32 ElapsedSteps = GravityClock->GetExchangeSteps() - StartStep;
			TestTrue(TEXT("fragment clock advanced"), ElapsedSteps > 0);
			const float ExpectedCharge = SourceCharge * FMath::Exp(-ElapsedSteps * RunePhysicsTuning::FixedStepSeconds
				/ RunePhysicsTuning::ChargeDecayTauSeconds);
			TestEqual(TEXT("fragment retains charge after passive decay"), FragPhys->GetStoredCharge(), ExpectedCharge, 0.001f);
		}
		StepPhysics(W, 1.5f);
		TestTrue(TEXT("GC root broke into its pieces (IsRootBroken)"), Gc->IsRootBroken());
		TestTrue(TEXT("source-mesh pieces released (dynamic leaves)"), CountDynamicLeaves(Gc) > 0);
	}
	else
	{
		TestTrue(TEXT("voxel debris cells use the stone's OWN mesh"),
			Voxel->GetDebrisCellMesh(0) == HighBody.Mesh->GetStaticMesh());
	}
	TestFalse(TEXT("low-R stone still intact after the full pump"), LowBody.Physics->IsImpactFractured());
	return true;
}

// 3. PUBLIC TRIGGER (melee stub): FractureGCTriggerFracture and the component's
// ApplyFractureStress are callable by any future stress source; below threshold
// refuses, above threshold breaks through the production paths with inheritance.
// Creatures and mesh-less actors refuse cleanly (no side effects).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnivFractTriggerInterfaceTest,
	"Game.Runes.FractureTriggerInterface",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnivFractTriggerInterfaceTest::RunTest(const FString& Parameters)
{
	using namespace UnivFract;
	CreatureFightFixture::FWorld World(TEXT("UnivFractTrigger"));
	UWorld* W = World.Get();
	if (!TestTrue(TEXT("world begun play"), BeginPlay(W))) { return false; }

	const FRunePhysicsProfile StoneProfile = FRunePhysicsProfile::FromMaterial(EMaterialType::Stone, 0.f);
	const float StoneThr = URunePhysicsComponent::EffectiveImpactThreshold(StoneProfile);

	// Static prop (a melee hit does not require the body to be simulating).
	FProp Prop = SpawnStoneProp(W, FVector(0.f, 0.f, 50.f), 0.5f, false);
	if (!TestNotNull(TEXT("prop physics"), Prop.Physics)) { return false; }
	Prop.Physics->ApplyContactChargeDelta(ChargeMarker);
	Prop.Physics->ApplyContactHeatDelta(40.f);
	const float SourceT = Prop.Physics->GetTemperature();

	// Below threshold: refuses, no side effects.
	TestFalse(TEXT("sub-threshold stress refuses"),
		FractureGC::FractureGCTriggerFracture(Prop.Actor, 10.f, Prop.Actor->GetActorLocation(), FVector::ForwardVector));
	TestFalse(TEXT("refused prop stays visible"), Prop.Actor->IsHidden());

	// Above threshold: the public interface fractures through the production path.
	const float MeleeStress = StoneThr + 25.f;
	TestTrue(TEXT("super-threshold stress fractures via the public trigger"),
		FractureGC::FractureGCTriggerFracture(Prop.Actor, MeleeStress, Prop.Actor->GetActorLocation(), FVector::ForwardVector));
	TestTrue(TEXT("fractured prop is hidden"), Prop.Actor->IsHidden());
	TestTrue(TEXT("body retired one-shot (second trigger refuses)"),
		!FractureGC::FractureGCTriggerFracture(Prop.Actor, MeleeStress, Prop.Actor->GetActorLocation(), FVector::ForwardVector));

	UGeometryCollectionComponent* Gc = nullptr; AActor* GcActor = nullptr; ARuneVoxelBlock* Voxel = nullptr;
	FindFragments(W, Prop.Actor->GetActorLocation(), 500.f, Gc, GcActor, Voxel);
	if (!TestTrue(TEXT("trigger produced source fragments (GC or voxel)"), Gc != nullptr || Voxel != nullptr))
	{
		return false;
	}
	if (Gc)
	{
		TestEqual(TEXT("GC fragments carry the prop's material"), Gc->GetMaterial(0), Prop.Mesh->GetMaterial(0));
		URunePhysicsComponent* FragPhys = GcActor->FindComponentByClass<URunePhysicsComponent>();
		if (TestNotNull(TEXT("GC fragment carries rune physics"), FragPhys))
		{
			TestEqual(TEXT("fragment inherits the source temperature"), FragPhys->GetTemperature(), SourceT, 0.5f);
			TestTrue(TEXT("fragment inherits a substantial live charge"), FragPhys->GetStoredCharge() > 0.5f * ChargeMarker);
		}
		StepPhysics(W, 1.5f);
		TestTrue(TEXT("GC root broke into its pieces (IsRootBroken)"), Gc->IsRootBroken());
		TestTrue(TEXT("source-mesh pieces released (dynamic leaves)"), CountDynamicLeaves(Gc) > 0);
	}
	else
	{
		TestTrue(TEXT("voxel debris cells use the prop's OWN mesh"),
			Voxel->GetDebrisCellMesh(0) == Prop.Mesh->GetStaticMesh());
	}

	// Direct component entry (the interface the melee weapon will call).
	FProp PropB = SpawnStoneProp(W, FVector(1500.f, 0.f, 50.f), 0.5f, false);
	if (!TestNotNull(TEXT("second prop physics"), PropB.Physics)) { return false; }
	TestTrue(TEXT("ApplyFractureStress is publicly callable and fractures"),
		PropB.Physics->ApplyFractureStress(MeleeStress, PropB.Actor->GetActorLocation(), FVector::ForwardVector));
	TestTrue(TEXT("second prop hidden"), PropB.Actor->IsHidden());

	// Creature guard: a Health-bearing body keeps the cast damage channel.
	FProp Creature = SpawnStoneProp(W, FVector(3000.f, 0.f, 50.f), 0.5f, false);
	if (!TestNotNull(TEXT("creature prop physics"), Creature.Physics)) { return false; }
	UHealthComponent* Health = NewObject<UHealthComponent>(Creature.Actor);
	Creature.Actor->AddInstanceComponent(Health);
	Health->RegisterComponent();
	TestFalse(TEXT("creature refuses fracture (damage channel preserved)"),
		FractureGC::FractureGCTriggerFracture(Creature.Actor, 1000.f, Creature.Actor->GetActorLocation(), FVector::ForwardVector));
	TestFalse(TEXT("creature stays visible"), Creature.Actor->IsHidden());

	// No physics component: the trigger refuses (no threshold authority).
	FProp Bare = SpawnStoneProp(W, FVector(4500.f, 0.f, 50.f), 0.5f, false);
	if (!TestNotNull(TEXT("bare prop actor"), Bare.Actor)) { return false; }
	Bare.Physics->DestroyComponent();
	TestFalse(TEXT("mesh actor without rune physics refuses"),
		FractureGC::FractureGCTriggerFracture(Bare.Actor, 1000.f, Bare.Actor->GetActorLocation(), FVector::ForwardVector));
	TestFalse(TEXT("bare prop stays visible"), Bare.Actor->IsHidden());
	return true;
}

// 4. THERMAL REACHABILITY: a plain fire cast's heat pulse creates a surface/core
// gradient whose D2 stress (E*alpha*dT) exceeds granite tensile (15.78 MPa); the
// fixed step now routes that decision into production fracture. A gentle pulse
// stays below tensile and the body holds — not everything breaks from a sneeze.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnivFractThermalGradientTest,
	"Game.Runes.ThermalGradientFracture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnivFractThermalGradientTest::RunTest(const FString& Parameters)
{
	using namespace UnivFract;
	CreatureFightFixture::FWorld World(TEXT("UnivFractThermal"));
	UWorld* W = World.Get();
	if (!TestTrue(TEXT("world begun play"), BeginPlay(W))) { return false; }

	// Granite prop with the CANON tensile datum (the asset-exported profile shape).
	FProp Hot = SpawnStoneProp(W, FVector(0.f, 0.f, 50.f), 0.5f, false);
	if (!TestNotNull(TEXT("granite physics"), Hot.Physics) || !TestNotNull(TEXT("granite material"), Hot.Material))
	{
		return false;
	}
	Hot.Material->Profile = CanonGranite();
	Hot.Material->UpdateThermalNodes(0.016f); // nodes initialize at equilibrium
	TestFalse(TEXT("no shock at equilibrium"), Hot.Material->bThermalShock);

	// PRODUCTION plain fire cast (ApplyCast -> enthalpy ApplyHeat), magnitude 1.
	FRuneCastContext Ctx;
	Ctx.CastDirection = FVector::ForwardVector;
	Ctx.HitPosition = Hot.Actor->GetActorLocation();
	Hot.Physics->ApplyCast({ FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector } }, Ctx);
	TestTrue(TEXT("fire cast heated the granite"), Hot.Material->Profile.Temperature_K > 350.f);
	// Thermal-subsystem node idiom: surface outruns the slow core after the pulse.
	Hot.Material->UpdateThermalNodes(0.25f);
	Hot.Material->UpdateThermalNodes(0.25f);
	TestTrue(TEXT("plain fire cast reaches the D2 gradient decision (sigma > tensile 15.78 MPa)"),
		Hot.Material->bThermalShock);
	TestTrue(TEXT("gradient stress is real SI (E*alpha*dT > 15.78 MPa)"),
		Hot.Material->GetThermalShockStressPa() > 15.78e6f);

	// The fixed step consumes the decision through the public trigger.
	StepPhysics(W, 0.3f);
	TestTrue(TEXT("thermal gradient fractured the granite (production wire)"), Hot.Physics->IsImpactFractured());
	TestTrue(TEXT("fractured granite is hidden"), Hot.Actor->IsHidden());
	UGeometryCollectionComponent* Gc = nullptr; AActor* GcActor = nullptr; ARuneVoxelBlock* Voxel = nullptr;
	FindFragments(W, Hot.Actor->GetActorLocation(), 500.f, Gc, GcActor, Voxel);
	TestTrue(TEXT("thermal fracture produced source fragments (GC or voxel)"), Gc != nullptr || Voxel != nullptr);
	if (Gc)
	{
		TestEqual(TEXT("GC fragments carry the granite's material"), Gc->GetMaterial(0), Hot.Mesh->GetMaterial(0));
	}

	// Control: a gentle +5 K pulse stays far below tensile — the body holds.
	FProp Warm = SpawnStoneProp(W, FVector(1500.f, 0.f, 50.f), 0.5f, false);
	if (!TestNotNull(TEXT("control physics"), Warm.Physics) || !TestNotNull(TEXT("control material"), Warm.Material))
	{
		return false;
	}
	Warm.Material->Profile = CanonGranite();
	Warm.Material->UpdateThermalNodes(0.016f);
	Warm.Material->ApplyHeat(5.f);
	Warm.Material->UpdateThermalNodes(0.25f);
	Warm.Material->UpdateThermalNodes(0.25f);
	TestFalse(TEXT("gentle warmth does not reach the tensile decision"), Warm.Material->bThermalShock);
	StepPhysics(W, 0.3f);
	TestFalse(TEXT("gently warmed granite does NOT fracture"), Warm.Physics->IsImpactFractured());
	TestFalse(TEXT("gently warmed granite stays visible"), Warm.Actor->IsHidden());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS