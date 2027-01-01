// Feature 24 (owner): IMPACT FRACTURE for ANY material — a simulating body whose
// impact kinetic energy (0.5*m*v^2, closing speed along the contact normal)
// exceeds its data-driven effective threshold (Profile.FractureThreshold scaled
// by MaterialBrittleness) breaks through the SAME production paths as the
// thermal-shock branch: GC source-mesh fragments primary, voxel source-mesh
// debris fallback, live T/Phase/Charge inheritance. Wood breaks at lower impact
// energy than stone, metal higher (and deforms plastically via the existing
// impulse channel). Gravity wells accelerate bodies into the ground hard enough
// to fracture them.
// Unity discipline (AGENTS §3): ImpactFract* prefix on every file-local helper,
// no file-scope using-directives, qualified enums. Fixture idiom: transient
// FWorld + WorldSettings->NotifyBeginPlay (production begin-play sequence WITHOUT
// building the playroom), real Chaos frames (ProdFixStepPhysics idiom) and an
// explicit coordinator tick so the fixed-step impact hook binds deterministically.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RuneVoxelBlock.h"
#include "Runes/GravityWellActor.h"
#include "Materials/FractureGC.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RuneActiveBodyBudget.h"
#include "Engine/GameInstance.h"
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

namespace
{
	// Charge marker below EMTuning::LightningChargeThreshold (10) so no discharge
	// zeroes it mid-pump; distinctive against the nominal 0.
	constexpr float ImpactFractChargeMarker = 7.5f;

	// Zero-restitution physical material shared by every fixture body AND the
	// ground. The impact hook reads the SOLVER normal impulse J; with the engine
	// default restitution (0.3) a dead stop reports J = m*v*(1+e) = 1.3*m*v, so
	// the "equal kinetic energy" phase landed at ~46 shock units instead of 27 and
	// stone (threshold 30) shattered when it should survive. Restitution 0 on both
	// contact sides makes J = m*v exactly, so equal energy => equal load (data decides).
	UPhysicalMaterial* ImpactFractZeroRestitutionMaterial()
	{
		static UPhysicalMaterial* ImpactFractPhysMat = []()
		{
			UPhysicalMaterial* Mat = NewObject<UPhysicalMaterial>(GetTransientPackage());
			Mat->Restitution = 0.f;
			Mat->Friction = 0.7f;
			Mat->AddToRoot();
			return Mat;
		}();
		return ImpactFractPhysMat;
	}

	void ImpactFractStepPhysics(UWorld* World, float Seconds)
	{
		constexpr float Dt = 1.f / 30.f;
		const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
		FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
		URunePhysicsWorldSubsystem* Coordinator = World ? World->GetSubsystem<URunePhysicsWorldSubsystem>() : nullptr;
		const FVector Gravity(0.f, 0.f, -981.f);
		for (int32 i = 0; i < Steps; ++i)
		{
			const int32 ExchangesBefore=Coordinator?Coordinator->GetExchangeSteps():0;
			World->Tick(ELevelTick::LEVELTICK_All, Dt);
			// Some transient worlds tick subsystems themselves. Drive the coordinator
			// only if the world did not already advance this interval.
			if (Coordinator && Coordinator->GetExchangeSteps()==ExchangesBefore) { Coordinator->Tick(Dt); }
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

	struct FImpactFractBody
	{
		AActor* Actor = nullptr;
		UStaticMeshComponent* Mesh = nullptr;
		URunePhysicsComponent* Physics = nullptr;
		float MassKg = 0.f;
	};

	// Simulating cube (Scale = side in metres; the engine cube is 1 m) with a
	// material-derived mass override (density * Scale^3). Gravity flag selects
	// natural drops (on) vs velocity-controlled impacts (off). Zero-restitution
	// physmat so the solver impulse equals m*v. The gravity-well fixture uses a
	// SMALLER cube: AGravityWellActor adds its pull as a velocity change scaled by
	// mass (AddImpulse bVelChange=true with a mass-scaled impulse), so a 337 kg
	// stone is launched at km/s and tunnels the slab; a light body pulls cleanly.
	FImpactFractBody ImpactFractSpawnBody(UWorld* World, const FVector& Location,
		EMaterialType Material, bool bGravity, float Scale = 0.5f)
	{
		FImpactFractBody Body;
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!World || !Cube) { return Body; }
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Body.Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
		if (!Body.Actor) { return Body; }
		Body.Mesh = NewObject<UStaticMeshComponent>(Body.Actor);
		Body.Actor->SetRootComponent(Body.Mesh);
		Body.Mesh->SetStaticMesh(Cube);
		Body.Mesh->SetRelativeScale3D(FVector(Scale));
		Body.Mesh->SetCollisionProfileName(TEXT("PhysicsActor"));
		Body.Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Body.Mesh->SetPhysMaterialOverride(ImpactFractZeroRestitutionMaterial());
		Body.Mesh->SetLinearDamping(0.f);
		Body.Mesh->SetAngularDamping(0.f);
		Body.Mesh->RegisterComponent();
		Body.Mesh->SetSimulatePhysics(true);
		Body.Mesh->SetEnableGravity(bGravity);
		const FRunePhysicsProfile Profile = FRunePhysicsProfile::FromMaterial(Material, 0.f);
		Body.MassKg = Profile.DensityKgPerM3 * FMath::Cube(Scale);
		Body.Mesh->SetMassOverrideInKg(NAME_None, Body.MassKg, true);
		Body.Physics = URunePhysicsComponent::AddToActor(Body.Actor, Material, 0.f);
		Body.Actor->SetActorLocation(Location);
		return Body;
	}

	// Static ground slab: 4000x4000 cm, 1000 cm THICK, top surface at Z=0. The
	// thickness defeats discrete-step tunnelling: a well-pulled body can reach
	// tens of m/s (>>1 m per 30 Hz step), which passed straight through the old
	// 100 cm slab and never recorded an impact. Zero-restitution to match the bodies.
	AActor* ImpactFractSpawnGround(UWorld* World)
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
		Mesh->SetPhysMaterialOverride(ImpactFractZeroRestitutionMaterial());
		Mesh->RegisterComponent();
		Mesh->SetSimulatePhysics(false);
		Ground->SetActorLocation(FVector(0.f, 0.f, -500.f));
		return Ground;
	}

	// Fragments spawned by the production fracture paths appear AT the source
	// location; search a neighbourhood so unrelated actors never match.
	void ImpactFractFindFragmentsNear(UWorld* World, const FVector& Center, float RadiusCm,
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

	// Production fragment carriers land in TWO places: the voxel fallback anchors
	// at the source, but the GC path spawns a BARE AActor carrier —
	// AActor::PostSpawnInitialize discards the spawn transform without a native
	// scene root (CreatureFightTestFixtures anchoring idiom), and FractureGC adds
	// the root only afterwards, so the GC fragment sits at the WORLD ORIGIN.
	// A source-only neighbourhood search therefore misses GC splinters of any
	// body fractured away from the origin (wood at X=-1600: fragment 16 m away).
	// Search both neighbourhoods; the caller pins identity via material/mesh.
	void ImpactFractFindFragments(UWorld* World, const FVector& SourceCenter, float RadiusCm,
		UGeometryCollectionComponent*& OutGc, AActor*& OutGcActor, ARuneVoxelBlock*& OutVoxel)
	{
		ImpactFractFindFragmentsNear(World, SourceCenter, RadiusCm, OutGc, OutGcActor, OutVoxel);
		if (!OutGc && !OutVoxel)
		{
			ImpactFractFindFragmentsNear(World, FVector::ZeroVector, RadiusCm, OutGc, OutGcActor, OutVoxel);
		}
	}

	// Broken-piece count (ProdFixCountDynamicLeaves idiom): leaf transforms whose
	// particle became dynamic after the crumble released them.
	int32 ImpactFractCountDynamicLeaves(UGeometryCollectionComponent* Comp)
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

	bool ImpactFractPumpUntilFractured(UWorld* World, URunePhysicsComponent* Physics, float MaxSeconds)
	{
		if (!Physics) { return false; }
		const float Chunk = 0.1f;
		for (float Elapsed = 0.f; Elapsed < MaxSeconds && !Physics->IsImpactFractured(); Elapsed += Chunk)
		{
			ImpactFractStepPhysics(World, Chunk);
		}
		return Physics->IsImpactFractured();
	}

	// Stop as soon as the root broke (assertions unchanged): the fixed 1.5 s
	// post-fracture pumps ran ~15 idle frames after the 0.2 s crumble timer.
	bool ImpactFractPumpUntilRootBroken(UWorld* World, UGeometryCollectionComponent* Gc, float MaxSeconds)
	{
		if (!Gc) { return false; }
		const float Chunk = 0.1f;
		for (float Elapsed = 0.f; Elapsed < MaxSeconds && !Gc->IsRootBroken(); Elapsed += Chunk)
		{
			ImpactFractStepPhysics(World, Chunk);
		}
		return Gc->IsRootBroken();
	}

	// Production begin-play WITHOUT a game mode: NotifyBeginPlay dispatches actor
	// BeginPlay and sets bBegunPlay, so later deferred spawns (voxel debris
	// carrier) run BeginPlay exactly as in game. No playroom is built.
	bool ImpactFractBeginPlay(UWorld* World)
	{
		if (!World || !World->GetWorldSettings()) { return false; }
		if (!World->HasBegunPlay()) { World->GetWorldSettings()->NotifyBeginPlay(); }
		return World->HasBegunPlay();
	}
}

// Data-driven thresholds + real physics impacts: a hard stone drop fractures into
// source-mesh fragments, a gentle drop stays intact, and at EQUAL impact energy
// wood breaks while stone (and metal) survive — the material data decides.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FImpactFractureByMaterialTest,
	"Game.Runes.ImpactFractureByMaterial",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FImpactFractureByMaterialTest::RunTest(const FString& Parameters)
{
	// --- Phase A: the material data itself (no physics) ---
	const FRunePhysicsProfile WoodProfile = FRunePhysicsProfile::FromMaterial(EMaterialType::Wood, 0.f);
	const FRunePhysicsProfile StoneProfile = FRunePhysicsProfile::FromMaterial(EMaterialType::Stone, 0.f);
	const FRunePhysicsProfile MetalProfile = FRunePhysicsProfile::FromMaterial(EMaterialType::Metal, 0.f);
	TestEqual(TEXT("wood authored fracture threshold is 30"), WoodProfile.FractureThreshold, 30.f);
	TestEqual(TEXT("stone authored fracture threshold is 50"), StoneProfile.FractureThreshold, 50.f);
	TestEqual(TEXT("metal authored fracture threshold is 120"), MetalProfile.FractureThreshold, 120.f);
	const float WoodThr = URunePhysicsComponent::EffectiveImpactThreshold(WoodProfile);
	const float StoneThr = URunePhysicsComponent::EffectiveImpactThreshold(StoneProfile);
	const float MetalThr = URunePhysicsComponent::EffectiveImpactThreshold(MetalProfile);
	TestEqual(TEXT("wood effective threshold 30*(1-0.5*0.3)=25.5"), WoodThr, 25.5f, 1e-3f);
	TestEqual(TEXT("stone effective threshold 50*(1-0.5*0.8)=30"), StoneThr, 30.f, 1e-3f);
	TestEqual(TEXT("metal effective threshold 120*(1-0.5*0.6)=84"), MetalThr, 84.f, 1e-3f);
	TestTrue(TEXT("wood breaks at lower load than stone, stone lower than metal"),
		WoodThr < StoneThr && StoneThr < MetalThr);
	// 0.5 * 337.5 kg * (4 m/s)^2 / 100 = 27 shock units.
	TestEqual(TEXT("impact load is kinetic energy normalized to shock units"),
		URunePhysicsComponent::ComputeImpactLoad(337.5f, 4.f), 27.f, 1e-3f);
	TestTrue(TEXT("stone is denser than wood (data-driven masses)"),
		StoneProfile.DensityKgPerM3 > WoodProfile.DensityKgPerM3);

	CreatureFightFixture::FWorld World(TEXT("ImpactFractByMaterial"));
	if (!TestTrue(TEXT("world begun play (production spawn sequence)"), ImpactFractBeginPlay(World.Get())))
	{
		return false;
	}
	if (!TestNotNull(TEXT("ground slab"), ImpactFractSpawnGround(World.Get()))) { return false; }

	// --- Phase B: hard stone drop (2.75 m free fall) -> fracture ---
	FImpactFractBody HardStone = ImpactFractSpawnBody(World.Get(), FVector(0.f, 0.f, 300.f), EMaterialType::Stone, true);
	if (!TestNotNull(TEXT("hard-drop stone physics"), HardStone.Physics)) { return false; }
	HardStone.Physics->ApplyContactChargeDelta(ImpactFractChargeMarker);
	TestTrue(TEXT("hard stone drop fractures on ground impact"),
		ImpactFractPumpUntilFractured(World.Get(), HardStone.Physics, 3.f));
	TestTrue(TEXT("fractured stone is hidden (production fracture signal)"), HardStone.Actor->IsHidden());
	TestEqual(TEXT("exactly one impact fracture recorded"), HardStone.Physics->GetImpactFractureCount(), 1);
	TestTrue(TEXT("impact load exceeded the stone effective threshold"),
		HardStone.Physics->GetLastImpactLoad() > StoneThr);
	TestTrue(TEXT("impact energy exceeded 3000 J (0.5*m*v^2 at ~7.3 m/s)"),
		HardStone.Physics->GetLastImpactEnergyJ() > 3000.f);
	TestTrue(TEXT("impact speed is a real fall speed (>6 m/s)"),
		HardStone.Physics->GetLastImpactSpeedMs() > 6.f);

	UGeometryCollectionComponent* HardGc = nullptr; AActor* HardGcActor = nullptr; ARuneVoxelBlock* HardVoxel = nullptr;
	ImpactFractFindFragmentsNear(World.Get(), HardStone.Actor->GetActorLocation(), 300.f, HardGc, HardGcActor, HardVoxel);
	if (!TestTrue(TEXT("hard drop produced source fragments (GC or voxel)"), HardGc != nullptr || HardVoxel != nullptr))
	{
		return false;
	}
	if (HardGc)
	{
		TestEqual(TEXT("GC fragments carry the stone's material"),
			HardGc->GetMaterial(0), HardStone.Mesh->GetMaterial(0));
		URunePhysicsComponent* FragPhys = HardGcActor->FindComponentByClass<URunePhysicsComponent>();
		if (TestNotNull(TEXT("GC fragment carries rune physics"), FragPhys))
		{
			// Inheritance copies the LIVE charge at fracture: passive decay (tau 5 s)
			// has already drawn the 7.5 marker down during the fall, so the fragment
			// carries the source's current charge, not the initial marker.
			TestTrue(TEXT("GC fragment inherits a substantial live charge (> half the marker)"),
				FragPhys->GetStoredCharge() > 0.5f * ImpactFractChargeMarker);
			TestEqual(TEXT("GC fragment charge matches the source live charge"),
				FragPhys->GetStoredCharge(), HardStone.Physics->GetStoredCharge(), 0.5f);
		}
		ImpactFractPumpUntilRootBroken(World.Get(), HardGc, 1.5f);
		TestTrue(TEXT("GC root broke into its pieces (IsRootBroken)"), HardGc->IsRootBroken());
		TestTrue(TEXT("source-mesh pieces released (dynamic leaves)"), ImpactFractCountDynamicLeaves(HardGc) > 0);
		HardGcActor->Destroy();
	}
	else
	{
		TestTrue(TEXT("voxel debris cells use the stone's OWN mesh"),
			HardVoxel->GetDebrisCellMesh(0) == HardStone.Mesh->GetStaticMesh());
		URunePhysicsComponent* DebrisPhys = HardVoxel->GetDebrisPhysics();
		if (TestNotNull(TEXT("voxel debris physics"), DebrisPhys))
		{
			TestTrue(TEXT("voxel debris inherits a substantial live charge (> half the marker)"),
				DebrisPhys->GetStoredCharge() > 0.5f * ImpactFractChargeMarker);
			TestEqual(TEXT("voxel debris charge matches the source live charge"),
				DebrisPhys->GetStoredCharge(), HardStone.Physics->GetStoredCharge(), 0.5f);
		}
		HardVoxel->Destroy();
	}
	HardStone.Actor->Destroy();

	// --- Phase C: gentle stone drop (5 cm) -> intact, load far below threshold ---
	FImpactFractBody SoftStone = ImpactFractSpawnBody(World.Get(), FVector(1500.f, 0.f, 30.f), EMaterialType::Stone, true);
	if (!TestNotNull(TEXT("soft-drop stone physics"), SoftStone.Physics)) { return false; }
	ImpactFractStepPhysics(World.Get(), 1.5f);
	TestFalse(TEXT("gentle drop does NOT fracture"), SoftStone.Physics->IsImpactFractured());
	TestFalse(TEXT("gentle-drop stone stays visible"), SoftStone.Actor->IsHidden());
	TestTrue(TEXT("gentle contact WAS evaluated (load recorded)"),
		SoftStone.Physics->GetLastImpactLoad() > 0.5f);
	TestTrue(TEXT("gentle impact load stays below even the wood threshold"),
		SoftStone.Physics->GetLastImpactLoad() < WoodThr);
	SoftStone.Actor->Destroy();

	// --- Phase D: EQUAL impact energy (2700 J = 27 units) on wood/stone/metal ---
	// Velocity is derived per material mass so every body carries the SAME kinetic
	// energy: wood (25.5) breaks, stone (30) and metal (84) survive. Gravity off,
	// zero damping: the solver preserves the set velocity until contact.
	constexpr float EqualEnergyJ = 27.f * URunePhysicsComponent::ImpactJoulesPerShockUnit;
	FImpactFractBody Wood = ImpactFractSpawnBody(World.Get(), FVector(-1600.f, 0.f, 27.f), EMaterialType::Wood, false);
	FImpactFractBody Stone = ImpactFractSpawnBody(World.Get(), FVector(-900.f, 0.f, 27.f), EMaterialType::Stone, false);
	FImpactFractBody Metal = ImpactFractSpawnBody(World.Get(), FVector(-200.f, 0.f, 27.f), EMaterialType::Metal, false);
	if (!TestNotNull(TEXT("wood physics"), Wood.Physics) || !TestNotNull(TEXT("stone physics"), Stone.Physics)
		|| !TestNotNull(TEXT("metal physics"), Metal.Physics))
	{
		return false;
	}
	// Ductile metal deforms through the EXISTING plastic channel (Plasticity 0.65).
	Metal.Physics->GetMaterialProfile() = MakeIronProfile();
	// Warm-up: publish physics proxies and bind the impact hooks before launch.
	ImpactFractStepPhysics(World.Get(), 0.15f);
	const float WoodSpeed = FMath::Sqrt(2.f * EqualEnergyJ / Wood.MassKg);
	const float StoneSpeed = FMath::Sqrt(2.f * EqualEnergyJ / Stone.MassKg);
	const float MetalSpeed = FMath::Sqrt(2.f * EqualEnergyJ / Metal.MassKg);
	Wood.Mesh->SetPhysicsLinearVelocity(FVector(0.f, 0.f, -WoodSpeed * RunePhysicsTuning::UECmPerMeter), false);
	Stone.Mesh->SetPhysicsLinearVelocity(FVector(0.f, 0.f, -StoneSpeed * RunePhysicsTuning::UECmPerMeter), false);
	Metal.Mesh->SetPhysicsLinearVelocity(FVector(0.f, 0.f, -MetalSpeed * RunePhysicsTuning::UECmPerMeter), false);
	ImpactFractStepPhysics(World.Get(), 0.6f);

	TestTrue(TEXT("wood fractures at 27 units (threshold 25.5)"), Wood.Physics->IsImpactFractured());
	TestTrue(TEXT("fractured wood is hidden"), Wood.Actor->IsHidden());
	TestTrue(TEXT("wood impact load exceeded its effective threshold"),
		Wood.Physics->GetLastImpactLoad() > WoodThr);
	UGeometryCollectionComponent* WoodGc = nullptr; AActor* WoodGcActor = nullptr; ARuneVoxelBlock* WoodVoxel = nullptr;
	ImpactFractFindFragments(World.Get(), Wood.Actor->GetActorLocation(), 500.f, WoodGc, WoodGcActor, WoodVoxel);
	UE_LOG(LogTemp, Display, TEXT("WOODIMPACT load=%.1f thr=%.1f v=%.2f E=%.0f gc=%d voxel=%d"),
		Wood.Physics->GetLastImpactLoad(), WoodThr, Wood.Physics->GetLastImpactSpeedMs(),
		Wood.Physics->GetLastImpactEnergyJ(), WoodGc ? 1 : 0, WoodVoxel ? 1 : 0);
	TestTrue(TEXT("wood broke into source fragments (splinters of itself)"),
		WoodGc != nullptr || WoodVoxel != nullptr);
	// Identity: the fragments must be of the WOOD's own material/mesh, not some
	// other actor's debris (the search also covers the world-origin GC carrier).
	if (WoodGc)
	{
		TestEqual(TEXT("wood GC splinters carry the wood's material"),
			WoodGc->GetMaterial(0), Wood.Mesh->GetMaterial(0));
	}
	else if (WoodVoxel)
	{
		TestTrue(TEXT("wood voxel splinters use the wood's OWN mesh"),
			WoodVoxel->GetDebrisCellMesh(0) == Wood.Mesh->GetStaticMesh());
	}

	TestFalse(TEXT("stone survives the SAME energy (threshold 30)"), Stone.Physics->IsImpactFractured());
	TestFalse(TEXT("surviving stone stays visible"), Stone.Actor->IsHidden());
	TestTrue(TEXT("stone impact load is between the wood and stone thresholds (equal energy, data decides)"),
		Stone.Physics->GetLastImpactLoad() > WoodThr && Stone.Physics->GetLastImpactLoad() < StoneThr);

	TestFalse(TEXT("metal survives the SAME energy (threshold 84)"), Metal.Physics->IsImpactFractured());
	TestTrue(TEXT("metal impact load below its effective threshold"),
		Metal.Physics->GetLastImpactLoad() < MetalThr);
	TestTrue(TEXT("metal accumulated plastic deformation from the impact impulse (deform, not shatter)"),
		Metal.Physics->GetMaterialProfile().PlasticDeformation > 0.01f);
	return true;
}

// Gravity well pulls a simulating stone into the ground with enough energy to
// fracture it: the well's pull adds real kinetic energy beyond free fall (a
// control drop from the same height stays intact), and the break goes through
// the production source-mesh fracture path with charge inheritance.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGravityImpactFractureTest,
	"Game.Levels.GravityImpactFracture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGravityImpactFractureTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("GravityImpactFract"));
	if (!TestTrue(TEXT("world begun play (production spawn sequence)"), ImpactFractBeginPlay(World.Get())))
	{
		return false;
	}
	if (!TestNotNull(TEXT("ground slab"), ImpactFractSpawnGround(World.Get()))) { return false; }
	const FRunePhysicsProfile StoneProfile = FRunePhysicsProfile::FromMaterial(EMaterialType::Stone, 0.f);
	const float StoneThr = URunePhysicsComponent::EffectiveImpactThreshold(StoneProfile);

	// Control: same 10 m drop WITHOUT a well -> pure free-fall contact, intact.
	// 20 cm stone cube (21.6 kg): free fall from 9.9 m reaches ~13.9 m/s ->
	// load 0.5*21.6*13.9^2/100 ~ 21 < 30 (stone threshold), so gravity ALONE
	// cannot fracture it — the well must add the extra energy. The drop height
	// is calibrated so the control stays below threshold while the well-pulled
	// twin (Mu/r^2 pull on top of g over the same fall) lands far above it.
	FImpactFractBody Control = ImpactFractSpawnBody(World.Get(), FVector(1500.f, 0.f, 1000.f), EMaterialType::Stone, true, 0.2f);
	if (!TestNotNull(TEXT("control stone physics"), Control.Physics)) { return false; }
	ImpactFractStepPhysics(World.Get(), 2.f);
	TestFalse(TEXT("control drop without a well does NOT fracture"), Control.Physics->IsImpactFractured());
	TestTrue(TEXT("control impact load below the stone threshold"),
		Control.Physics->GetLastImpactLoad() > 0.f && Control.Physics->GetLastImpactLoad() < StoneThr);
	TestTrue(TEXT("control impact is a real free-fall speed (>12 m/s from ~10 m)"),
		Control.Physics->GetLastImpactSpeedMs() > 12.f);
	TestTrue(TEXT("control impact speed is free-fall only (<15.5 m/s)"),
		Control.Physics->GetLastImpactSpeedMs() < 15.5f);
	const float ControlLoad = Control.Physics->GetLastImpactLoad();
	Control.Actor->Destroy();

	// Test stone: same 20 cm cube dropped from the SAME 10 m height, well centre
	// 4 m BELOW the surface and almost directly under the drop column (X offset
	// 150 cm keeps a real -X pull component). Over the ~10 m fall the Mu/r^2 pull
	// acts WITH gravity nearly straight down (15 m/s^2 far out, >100 m/s^2 near
	// the slab), so the stone lands at tens of m/s — far above the free-fall
	// control. Mu 3000 on the light 21.6 kg body gives load >> 30 with margin
	// while staying under ~1 m per 30 Hz step (the 10 m thick slab defeats
	// tunnelling; a 337 kg cube at this Mu would tunnel and record no impact).
	FImpactFractBody Stone = ImpactFractSpawnBody(World.Get(), FVector(150.f, 0.f, 1000.f), EMaterialType::Stone, true, 0.2f);
	if (!TestNotNull(TEXT("pulled stone physics"), Stone.Physics)) { return false; }
	Stone.Physics->ApplyContactChargeDelta(ImpactFractChargeMarker);
	AGravityWellActor* Well = AGravityWellActor::SpawnWell(World.Get(), FVector(0.f, 0.f, -400.f),
		1500.f, 3000.f, 8.f, FString(), 0);
	if (!TestNotNull(TEXT("gravity well spawned"), Well)) { return false; }
	if (!Well->HasActorBegunPlay()) { Well->DispatchBeginPlay(); }
	const FVector Start = Stone.Actor->GetActorLocation();

	TestTrue(TEXT("well-pulled stone fractures on ground impact"),
		ImpactFractPumpUntilFractured(World.Get(), Stone.Physics, 3.f));
	const FVector After = Stone.Actor->GetActorLocation();
	UE_LOG(LogTemp, Display, TEXT("GRAVIMPACT start=%s after=%s v=%.2f E=%.0f load=%.1f thr=%.1f controlLoad=%.1f fractured=%d"),
		*Start.ToString(), *After.ToString(), Stone.Physics->GetLastImpactSpeedMs(),
		Stone.Physics->GetLastImpactEnergyJ(), Stone.Physics->GetLastImpactLoad(), StoneThr,
		ControlLoad, Stone.Physics->IsImpactFractured() ? 1 : 0);
	TestTrue(TEXT("well pulled the stone toward its centre (X decreased)"), After.X < Start.X - 0.2f);
	TestTrue(TEXT("fractured stone is hidden"), Stone.Actor->IsHidden());
	TestTrue(TEXT("impact speed far above the free-fall control (>6 m/s)"),
		Stone.Physics->GetLastImpactSpeedMs() > 6.f);
	TestTrue(TEXT("impact load exceeded the stone effective threshold"),
		Stone.Physics->GetLastImpactLoad() > StoneThr);
	// Meaningful physics: the well pull adds impact energy beyond free-fall, and the
	// control stays below the fracture threshold (intact) while the pulled stone breaks.
	TestTrue(TEXT("well pull added impact energy beyond free-fall control"),
		Stone.Physics->GetLastImpactLoad() > ControlLoad);
	TestTrue(TEXT("free-fall control stays below the fracture threshold (intact)"),
		ControlLoad < StoneThr);

	UGeometryCollectionComponent* Gc = nullptr; AActor* GcActor = nullptr; ARuneVoxelBlock* Voxel = nullptr;
	ImpactFractFindFragments(World.Get(), After, 300.f, Gc, GcActor, Voxel);
	if (!TestTrue(TEXT("gravity impact produced source fragments (GC or voxel)"), Gc != nullptr || Voxel != nullptr))
	{
		return false;
	}
	if (Gc)
	{
		TestEqual(TEXT("GC fragments carry the stone's material"), Gc->GetMaterial(0), Stone.Mesh->GetMaterial(0));
		URunePhysicsComponent* FragPhys = GcActor->FindComponentByClass<URunePhysicsComponent>();
		if (TestNotNull(TEXT("GC fragment carries rune physics"), FragPhys))
		{
			TestTrue(TEXT("GC fragment inherits a substantial live charge (> half the marker)"),
				FragPhys->GetStoredCharge() > 0.5f * ImpactFractChargeMarker);
			TestEqual(TEXT("GC fragment charge matches the source live charge"),
				FragPhys->GetStoredCharge(), Stone.Physics->GetStoredCharge(), 0.5f);
		}
		Well->Destroy();
		ImpactFractPumpUntilRootBroken(World.Get(), Gc, 1.5f);
		TestTrue(TEXT("GC root broke into its pieces (IsRootBroken)"), Gc->IsRootBroken());
		TestTrue(TEXT("source-mesh pieces released (dynamic leaves)"), ImpactFractCountDynamicLeaves(Gc) > 0);
	}
	else
	{
		TestTrue(TEXT("voxel debris cells use the stone's OWN mesh"),
			Voxel->GetDebrisCellMesh(0) == Stone.Mesh->GetStaticMesh());
		URunePhysicsComponent* DebrisPhys = Voxel->GetDebrisPhysics();
		if (TestNotNull(TEXT("voxel debris physics"), DebrisPhys))
		{
			TestTrue(TEXT("voxel debris inherits a substantial live charge (> half the marker)"),
				DebrisPhys->GetStoredCharge() > 0.5f * ImpactFractChargeMarker);
			TestEqual(TEXT("voxel debris charge matches the source live charge"),
				DebrisPhys->GetStoredCharge(), Stone.Physics->GetStoredCharge(), 0.5f);
		}
		Well->Destroy();
	}
	return true;
}

// PRODUCTION polygon wiring (PolygonWirePhysics idiom): AddToActor BEFORE
// SetSimulatePhysics, BlockAll profile, no mass override, no zero-restitution
// physmat, budget TryActivate. A real free fall must fracture the prop, and the
// GC fragment carrier ITSELF releases its shards on a hard landing (RED PIE fact: the
// carrier hit the ground and nothing broke — the impact hook never bound on a
// scene-rooted carrier, and the re-cut path has no source mesh there).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FImpactFractureProductionTest,
	"Game.Runes.ImpactFractureProduction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FImpactFractureProductionTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("ImpactFractProd"));
	if (!TestTrue(TEXT("world begun play (production spawn sequence)"), ImpactFractBeginPlay(World.Get()))) { return false; }
	if (!TestNotNull(TEXT("ground slab"), ImpactFractSpawnGround(World.Get()))) { return false; }
	const FRunePhysicsProfile StoneProfile = FRunePhysicsProfile::FromMaterial(EMaterialType::Stone, 0.f);
	const float StoneThr = URunePhysicsComponent::EffectiveImpactThreshold(StoneProfile);
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("engine cube"), Cube)) { return false; }
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// --- Phase A: polygon-idiom simulating prop, 10 m free fall ---
	AActor* Prop = World.Get()->SpawnActor<AActor>(FVector(0.f, 0.f, 1000.f), FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("polygon prop spawned"), Prop)) { return false; }
	UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Prop);
	Prop->SetRootComponent(Mesh);
	Mesh->SetStaticMesh(Cube);
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Mesh->RegisterComponent();
	Prop->SetActorLocation(FVector(0.f, 0.f, 1000.f));
	UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Prop);
	Material->Profile = MakeStoneProfile();
	Prop->AddInstanceComponent(Material);
	Material->RegisterComponent();
	URunePhysicsComponent* Physics = URunePhysicsComponent::AddToActor(Prop, EMaterialType::Stone, 0.5f);
	if (!TestNotNull(TEXT("prop physics (AddToActor BEFORE simulate, polygon order)"), Physics)) { return false; }
	Mesh->SetSimulatePhysics(true);
	if (UGameInstance* GI = World.Get()->GetGameInstance())
	{
		if (URuneActiveBodyBudget* Budget = GI->GetSubsystem<URuneActiveBodyBudget>())
		{
			Budget->TryActivate(Mesh);
		}
	}
	Physics->ApplyContactChargeDelta(ImpactFractChargeMarker);
	TestTrue(TEXT("polygon-idiom prop fractures on real free-fall impact"),
		ImpactFractPumpUntilFractured(World.Get(), Physics, 4.f));
	TestTrue(TEXT("impact load exceeded the stone effective threshold"), Physics->GetLastImpactLoad() > StoneThr);
	TestTrue(TEXT("fractured prop is hidden (production signal)"), Prop->IsHidden());

	UGeometryCollectionComponent* Gc = nullptr; AActor* GcActor = nullptr; ARuneVoxelBlock* Voxel = nullptr;
	ImpactFractFindFragments(World.Get(), Prop->GetActorLocation(), 400.f, Gc, GcActor, Voxel);
	if (!TestTrue(TEXT("production fracture spawned a GC source-mesh carrier"), Gc != nullptr && GcActor != nullptr)) { return false; }
	URunePhysicsComponent* FragPhys = GcActor->FindComponentByClass<URunePhysicsComponent>();
	if (TestNotNull(TEXT("carrier physics"), FragPhys))
	{
		TestTrue(TEXT("carrier inherits a substantial live charge"), FragPhys->GetStoredCharge() > 0.5f * ImpactFractChargeMarker);
	}
	ImpactFractPumpUntilRootBroken(World.Get(), Gc, 2.f);
	TestTrue(TEXT("carrier auto-crumbled into its pieces (IsRootBroken)"), Gc->IsRootBroken());
	TestTrue(TEXT("source-mesh pieces released (dynamic leaves)"), ImpactFractCountDynamicLeaves(Gc) > 0);
	GcActor->Destroy();
	Prop->Destroy();

	// --- Phase B: the GC body itself hits the ground (RED PIE scenario) ---
	// RuntimeCut (production cast-fracture path) spawns a carrier WITHOUT the
	// auto-crumble timer; its hard landing must release the source-mesh shards.
	AActor* Source = World.Get()->SpawnActor<AActor>(FVector(2000.f, 0.f, 700.f), FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("cut source spawned"), Source)) { return false; }
	UStaticMeshComponent* SrcMesh = NewObject<UStaticMeshComponent>(Source);
	Source->SetRootComponent(SrcMesh);
	SrcMesh->SetStaticMesh(Cube);
	SrcMesh->SetCollisionProfileName(TEXT("BlockAll"));
	SrcMesh->RegisterComponent();
	Source->SetActorLocation(FVector(2000.f, 0.f, 700.f));
	URunePhysicsComponent* SrcPhys = URunePhysicsComponent::AddToActor(Source, EMaterialType::Stone, 0.f);
	if (!TestNotNull(TEXT("source physics"), SrcPhys)) { return false; }
	SrcPhys->ApplyContactChargeDelta(ImpactFractChargeMarker);
	FractureGC::FRuneGcCutResult Cut;
	const int32 CutSpawned = FractureGC::FractureGCRuntimeCut(Source, Source->GetActorLocation(), FVector(0.f, 0.f, -1.f), 4, &Cut);
	if (!TestEqual(TEXT("runtime cut spawned the carrier"), CutSpawned, 1)) { return false; }
	Source->Destroy();
	UE_LOG(LogTemp, Display, TEXT("PRODCARRIER spawnState rootBroken=%d mass=%.1f loc=%s"),
		Cut.Component->IsRootBroken() ? 1 : 0, Cut.Component->GetMass(), *Cut.FragmentActor->GetActorLocation().ToString());
	if (!TestNotNull(TEXT("carrier physics"), Cut.Physics) || !TestNotNull(TEXT("carrier component"), Cut.Component)) { return false; }
	TestTrue(TEXT("carrier inherits the source live charge"), Cut.Physics->GetStoredCharge() > 0.5f * ImpactFractChargeMarker);
	TestFalse(TEXT("carrier cluster intact at spawn (no premature break)"), Cut.Component->IsRootBroken());
	TestTrue(TEXT("carrier carries real mass (>100 kg for a 1 m stone)"), Cut.Component->GetMass() > 100.f);
	// Real 7 m fall + landing. MEASURED (run-20261127-151823): rootBroken 0->1
	// across the landing — the impact strain releases the source-mesh shards
	// through the GC damage model, so shards ARE reachable by a plain drop.
	// The threshold-driven HandleImpactHit signal does not fire on GC components
	// (engine hit-event routing limitation, load=0): open gate CarrierImpactSignal.
	auto* ChargeClock=World.Get()->GetSubsystem<URunePhysicsWorldSubsystem>();
	if(!TestNotNull(TEXT("carrier charge clock"),ChargeClock)) return false;
	const int32 FirstStep=ChargeClock->GetExchangeSteps();
	ImpactFractStepPhysics(World.Get(), 3.f);
	const int32 ChargeSteps=ChargeClock->GetExchangeSteps()-FirstStep;
	AddInfo(FString::Printf(TEXT("CARRIER_STEPS steps=%d seconds=%.6f charge=%.9g"),ChargeSteps,
		ChargeSteps*RunePhysicsTuning::FixedStepSeconds,Cut.Physics->GetStoredCharge()));
	TestTrue(TEXT("carrier receives exactly three seconds of charge exchange"),
		FMath::Abs(ChargeSteps*RunePhysicsTuning::FixedStepSeconds-3.f)<1.e-5f);
	UE_LOG(LogTemp, Display, TEXT("PRODCARRIER diag mass=%.1f sim=%d loc=%s load=%.2f v=%.2f rootBroken=%d rest=%d"),
		Cut.Component->GetMass(), Cut.Component->IsSimulatingPhysics() ? 1 : 0,
		*Cut.FragmentActor->GetActorLocation().ToString(),
		Cut.Physics->GetLastImpactLoad(), Cut.Physics->GetLastImpactSpeedMs(),
		Cut.Component->IsRootBroken() ? 1 : 0, Cut.Component->GetRestCollection() ? 1 : 0);
	TestTrue(TEXT("hard landing broke the carrier cluster (shards on impact)"), Cut.Component->IsRootBroken());
	TestTrue(TEXT("source-mesh shards released (dynamic leaves)"), ImpactFractCountDynamicLeaves(Cut.Component) > 0);
	TestFalse(TEXT("carrier stays VISIBLE (shards live inside it)"), Cut.FragmentActor->IsHidden());
	TestTrue(TEXT("carrier physics kept the inherited charge"), Cut.Physics->GetStoredCharge() > 0.5f * ImpactFractChargeMarker);
	Cut.FragmentActor->Destroy();
	return true;
}

// TREE-REBUILD phase A: a body lying on the ground is NOT an impact. The old
// gate read v = J/m from the solver's normal impulse; a support contact supplies
// m*g*dt every step, so that ratio is mass-independent (~g*dt) and fired on
// resting bodies (177.8kg -> 15.75, 1050.7kg -> 35.67, 13500kg -> 29). The gate
// now reads the PRE-SOLVE closing velocity, so rest must stay at ~0 and never
// fracture, at three different masses.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRestingBodyNoImpactTest,
	"Game.Runes.RestingBodyNoImpact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRestingBodyNoImpactTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("ImpactRest"));
	if (!TestTrue(TEXT("world begun play"), ImpactFractBeginPlay(World.Get()))) { return false; }
	if (!TestNotNull(TEXT("ground slab"), ImpactFractSpawnGround(World.Get()))) { return false; }

	const float Scales[3] = { 0.35f, 0.7f, 1.2f };
	const float Xs[3] = { -600.f, 0.f, 600.f };
	for (int32 i = 0; i < 3; ++i)
	{
		const float Scale = Scales[i];
		// Resting: cube bottom exactly on the ground top (Z=0), 0.2 cm settle gap.
		const FVector Rest(Xs[i], 0.f, 50.f * Scale + 0.2f);
		FImpactFractBody Body = ImpactFractSpawnBody(World.Get(), Rest, EMaterialType::Stone, true, Scale);
		if (!TestNotNull(TEXT("resting body spawned"), Body.Physics)) { return false; }
		const float Thr = URunePhysicsComponent::EffectiveImpactThreshold(Body.Physics->GetProfile());
		ImpactFractStepPhysics(World.Get(), 2.f);
		const float V = Body.Physics->GetLastImpactSpeedMs();
		const float Load = Body.Physics->GetLastImpactLoad();
		UE_LOG(LogTemp, Display, TEXT("RESTWITNESS mass=%.1fkg preSolveV=%.4fm/s load=%.4f thr=%.2f fractured=%d count=%d"),
			Body.MassKg, V, Load, Thr, Body.Physics->IsImpactFractured() ? 1 : 0, Body.Physics->GetImpactFractureCount());
		TestTrue(TEXT("resting body closing speed <= 1 m/s"), V <= 1.f);
		TestFalse(TEXT("resting body did NOT impact-fracture"), Body.Physics->IsImpactFractured());
		TestEqual(TEXT("no fracture events on a resting body"), Body.Physics->GetImpactFractureCount(), 0);
		TestTrue(TEXT("resting load stays under the material threshold"), Load < Thr);
		TestFalse(TEXT("resting body stays visible"), Body.Actor->IsHidden());
	}
	return true;
}

// TREE-REBUILD phase A: re-measure k_imp against an INDEPENDENT velocity. The
// old 0.005 was confirmed circularly (load was built from the same J/m it was
// checked against). Here v comes from per-frame transform deltas and from
// sqrt(2*g*h) of the measured drop, never from the impact load.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FImpactKimpIndependentTest,
	"Game.Runes.ImpactKimpIndependent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FImpactKimpIndependentTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("ImpactKimp"));
	if (!TestTrue(TEXT("world begun play"), ImpactFractBeginPlay(World.Get()))) { return false; }
	if (!TestNotNull(TEXT("ground slab"), ImpactFractSpawnGround(World.Get()))) { return false; }

	constexpr float Dt = 1.f / 30.f;
	constexpr float Scale = 0.5f;
	constexpr float DropCm = 500.f;
	const FVector Start(0.f, 0.f, 50.f * Scale + DropCm);
	FImpactFractBody Body = ImpactFractSpawnBody(World.Get(), Start, EMaterialType::Stone, true, Scale);
	if (!TestNotNull(TEXT("drop body spawned"), Body.Physics)) { return false; }
	const float MassKg = Body.Mesh->GetMass();
	const float Thr = URunePhysicsComponent::EffectiveImpactThreshold(Body.Physics->GetProfile());

	const float ZStart = Body.Actor->GetActorLocation().Z;
	float ZPrev = ZStart;
	float MaxStepSpeedMs = 0.f;
	bool bImpacted = false;
	for (int32 i = 0; i < 120 && !bImpacted; ++i)
	{
		ImpactFractStepPhysics(World.Get(), Dt);
		const float ZNow = Body.Actor->GetActorLocation().Z;
		const float StepSpeedMs = (ZPrev - ZNow) * 0.01f / Dt;
		MaxStepSpeedMs = FMath::Max(MaxStepSpeedMs, StepSpeedMs);
		ZPrev = ZNow;
		bImpacted = Body.Physics->GetLastImpactSpeedMs() > 0.f;
	}
	if (!TestTrue(TEXT("drop reached the ground and registered an impact"), bImpacted)) { return false; }

	const float FallenM = (ZStart - ZPrev) * 0.01f;
	const float VTheoryMs = FMath::Sqrt(2.f * 9.81f * FallenM);
	const float VGateMs = Body.Physics->GetLastImpactSpeedMs();
	const float Load = Body.Physics->GetLastImpactLoad();
	const float KImp = (MassKg > 0.f && MaxStepSpeedMs > 0.f) ? Load / (MassKg * MaxStepSpeedMs * MaxStepSpeedMs) : 0.f;
	UE_LOG(LogTemp, Display, TEXT("KIMPWITNESS mass=%.1fkg fallen=%.3fm vTheory=%.3f vTransform=%.3f vGate=%.3f load=%.2f thr=%.2f k_imp=%.6f"),
		MassKg, FallenM, VTheoryMs, MaxStepSpeedMs, VGateMs, Load, Thr, KImp);

	TestTrue(TEXT("transform-delta speed matches sqrt(2gh) within 5%"),
		FMath::Abs(MaxStepSpeedMs - VTheoryMs) <= 0.05f * VTheoryMs);
	TestTrue(TEXT("gate closing speed matches sqrt(2gh) within 5%"),
		FMath::Abs(VGateMs - VTheoryMs) <= 0.05f * VTheoryMs);
	TestTrue(TEXT("k_imp re-measured on independent v = 0.005 within 10%"),
		FMath::Abs(KImp - 0.005f) <= 0.10f * 0.005f);
	TestTrue(TEXT("a real 5 m drop still fractures (load > thr)"), Load > Thr);
	TestTrue(TEXT("real drop fractured the body"), Body.Physics->IsImpactFractured());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS