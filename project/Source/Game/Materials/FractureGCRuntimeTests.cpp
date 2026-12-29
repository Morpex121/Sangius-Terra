// Variant 2 (owner-approved): RUNTIME Geometry Collection fracture with a
// CODE-BUILT ConnectionGraph. PoC proves a transient GC actually breaks
// (IsRootBroken=1, NumClusters>0); production proves cut->GC fragments along the
// aim line with material + live thermal inheritance. The box-path stays D6.
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PBDRigidsSolver.h"
#include "Chaos/PBDRigidsEvolutionGBF.h"
#include "Chaos/PBDRigidClustering.h"
#include "Chaos/ClusterUnionManager.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "GeometryCollection/GeometryCollection.h"
#include "PhysicsProxy/GeometryCollectionPhysicsProxy.h"
#include "Materials/FractureGC.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialInterface.h"
#include "Runes/RunePhysicsComponent.h"
#include "Creature/CreatureFightTestFixtures.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RuneGcTest
{
	void StepPhysics(UWorld* World, float Seconds)
	{
		constexpr float Dt = 1.f / 30.f;
		const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
		FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
		const FVector Gravity(0.f, 0.f, -981.f);
		for (int32 i = 0; i < Steps; ++i)
		{
			World->Tick(ELevelTick::LEVELTICK_All, Dt);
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

	// Cluster-union count via the public debug accessor (the component has no
	// public cluster-count API). >0 proves code-built clustering reached the solver.
	int32 CountClusterUnions(UWorld* World)
	{
		FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
		Chaos::FPhysicsSolver* Solver = Scene ? Scene->GetSolver() : nullptr;
		if (!Solver || !Solver->GetEvolution()) { return 0; }
		return Solver->GetEvolution()->GetRigidClustering().GetClusterUnionManager().GetAllClusterUnions().Num();
	}

	// Broken-piece count: leaf transforms whose particle became dynamic (released
	// from the cluster on crumble). Read after the solver is idle (post-pump).
	int32 CountDynamicLeaves(UGeometryCollectionComponent* Comp)
	{
		FGeometryCollectionPhysicsProxy* Proxy = Comp ? Comp->GetPhysicsProxy() : nullptr;
		const UGeometryCollection* Rest = Comp ? Comp->GetRestCollection() : nullptr;
		if (!Proxy || !Rest) { return 0; }
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = Rest->GetGeometryCollection();
		if (!Coll.IsValid()) { return 0; }
		const FGeometryCollection* C = Coll.Get();
		int32 Count = 0;
		const int32 NumTransforms = C->Parent.Num();
		for (int32 Index = 0; Index < NumTransforms; ++Index)
		{
			if (C->Children[Index].Num() == 0 && C->TransformToGeometryIndex[Index] != INDEX_NONE)
			{
				FGeometryCollectionPhysicsProxy::FClusterHandle* Handle = Proxy->GetParticle_Internal(Index);
				if (Handle && Handle->IsDynamic()) { ++Count; }
			}
		}
		return Count;
	}

	// Closed outward-wound 100cm cube centered at origin (volume 1e6 cm^3).
	void BuildCube(TArray<float>& Verts, TArray<int32>& Indices)
	{
		const float V[8][3] = {
			{-50,-50,-50},{50,-50,-50},{50,50,-50},{-50,50,-50},
			{-50,-50,50},{50,-50,50},{50,50,50},{-50,50,50} };
		Verts.Reset();
		for (int32 i = 0; i < 8; ++i) { Verts.Add(V[i][0]); Verts.Add(V[i][1]); Verts.Add(V[i][2]); }
		const int32 T[12][3] = {
			{0,2,1},{0,3,2}, {4,5,6},{4,6,7}, {0,1,5},{0,5,4},
			{2,3,7},{2,7,6}, {0,4,7},{0,7,3}, {1,2,6},{1,6,5} };
		Indices.Reset();
		for (int32 i = 0; i < 12; ++i) { Indices.Add(T[i][0]); Indices.Add(T[i][1]); Indices.Add(T[i][2]); }
	}

	UGeometryCollectionComponent* SpawnBreakableComponent(AActor* Actor, UGeometryCollection* Asset)
	{
		UGeometryCollectionComponent* Comp = NewObject<UGeometryCollectionComponent>(Actor);
		Actor->AddInstanceComponent(Comp);
		Comp->SetRestCollection(Asset);
		Comp->EnableClustering = true;
		// Cluster unions (the ClusterUnionManager map the NumClusters probe reads)
		// exist ONLY for cluster-group GCs: CreateClusterParticle queues an
		// explicit-index union op only when ClusterGroupIndex>0
		// (PBDRigidClustering.cpp:315-327), flushed by UnionClusterGroups every
		// solver frame (PBDRigidsSolver.cpp:545 -> ClusterUnionManager.cpp:427).
		// Default 0 => classic MChildren clustering works but GetAllClusterUnions()
		// stays empty (run-20261124-154316: IsRootBroken=1 dynamicLeaves=4 yet
		// NumClusters=0). Crumble of a GC inside a union is explicitly supported
		// (BreakClustersByProxy, PBDRigidClustering.cpp:2600-2625). The root is
		// absorbed into the union on the first frame (documented cluster-group
		// behavior, proxy CalcParticleToWorld root-in-union comment).
		Comp->ClusterGroupIndex = 1;
		Comp->SetDamageModel(EDamageModelTypeEnum::Chaos_Damage_Model_UserDefined_Damage_Threshold);
		TArray<float> Thresholds; Thresholds.Init(FractureGC::FractureGCFragmentDamageThreshold, 8);
		Comp->SetDamageThreshold(Thresholds);
		Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Comp->SetCollisionObjectType(ECC_PhysicsBody);
		Comp->SetCollisionResponseToAllChannels(ECR_Block);
		Comp->SetSimulatePhysics(true);
		Comp->SetupAttachment(Actor->GetRootComponent());
		Comp->RegisterComponent();
		return Comp;
	}
}

// STAGE 1 PoC: cube -> 4 pieces (PlaneCutter) -> AutoCluster(2) + Level +
// CreateNonOverlappingConvexHullData + EnsureBreakable -> component -> crumble.
// MUST show NumClusters>0 (clustering built) AND IsRootBroken=1 (actually breaks).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGCRuntimeClusterBreaksTest, "Game.Materials.GCRuntimeClusterBreaks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGCRuntimeClusterBreaksTest::RunTest(const FString& Parameters)
{
	using namespace RuneGcTest;
	CreatureFightFixture::FWorld World(TEXT("GCRuntimeCluster"));
	if (!TestNotNull(TEXT("world"), World.Get())) { return false; }

	TArray<float> Verts; TArray<int32> Indices;
	BuildCube(Verts, Indices);
	// 3 planes perpendicular to Z at -25/0/25 -> 4 slabs.
	TArray<FTransform> Planes;
	Planes.Emplace(FVector(0.f, 0.f, -25.f));
	Planes.Emplace(FVector(0.f, 0.f, 0.f));
	Planes.Emplace(FVector(0.f, 0.f, 25.f));
	UGeometryCollection* Asset = FractureGC::RuneGcBuildClusteredCollection(World.Get(), Verts, Indices, Planes, 2);
	if (!TestNotNull(TEXT("clustered GC asset built"), Asset)) { return false; }

	const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = Asset->GetGeometryCollection();
	if (!TestTrue(TEXT("collection valid"), Coll.IsValid())) { return false; }
	const FGeometryCollection* C = Coll.Get();
	TestTrue(TEXT("real ConvexHull attribute present"),
		C->HasAttribute(FGeometryCollection::ConvexHullAttribute, FGeometryCollection::ConvexGroup));
	TestTrue(TEXT("TransformToConvexIndices present"),
		C->HasAttribute(TEXT("TransformToConvexIndices"), FTransformCollection::TransformGroup));
	int32 LeafPieces = 0; int32 MaxDepth = 0;
	for (int32 Index = 0; Index < C->Parent.Num(); ++Index)
	{
		if (C->Children[Index].Num() == 0 && C->TransformToGeometryIndex[Index] != INDEX_NONE) { ++LeafPieces; }
		int32 Depth = 0; int32 Cursor = C->Parent[Index];
		while (Cursor != INDEX_NONE && Depth < 64) { ++Depth; Cursor = C->Parent[Cursor]; }
		MaxDepth = FMath::Max(MaxDepth, Depth);
	}
	UE_LOG(LogTemp, Display, TEXT("GCRuntime PoC: transforms=%d leafPieces=%d levels=%d"),
		C->Parent.Num(), LeafPieces, MaxDepth + 1);
	// Localization diagnostics: simulation classification (0=None 1=Rigid 2=Clustered).
	int32 RootSimType = -1; int32 LeafSimType = -1; int32 NumClustered = 0; int32 NumRigid = 0;
	for (int32 Index = 0; Index < C->Parent.Num(); ++Index)
	{
		const int32 SimType = C->SimulationType[Index];
		if (SimType == FGeometryCollection::FST_Clustered) { ++NumClustered; }
		if (SimType == FGeometryCollection::FST_Rigid) { ++NumRigid; }
		if (C->Parent[Index] == INDEX_NONE) { RootSimType = SimType; }
		else if (LeafSimType < 0 && C->Children[Index].Num() == 0 && C->TransformToGeometryIndex[Index] != INDEX_NONE) { LeafSimType = SimType; }
	}
	UE_LOG(LogTemp, Display, TEXT("GCRuntime PoC: convexHull=%d transformToConvex=%d rootSimType=%d leafSimType=%d clustered=%d rigid=%d"),
		C->HasAttribute(FGeometryCollection::ConvexHullAttribute, FGeometryCollection::ConvexGroup) ? 1 : 0,
		C->HasAttribute(TEXT("TransformToConvexIndices"), FTransformCollection::TransformGroup) ? 1 : 0,
		RootSimType, LeafSimType, NumClustered, NumRigid);
	TestTrue(TEXT(">=4 leaf pieces"), LeafPieces >= 4);
	TestTrue(TEXT(">=2 hierarchy levels"), MaxDepth + 1 >= 2);

	AActor* Actor = World.Get()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("actor"), Actor)) { return false; }
	USceneComponent* Root = NewObject<USceneComponent>(Actor);
	Actor->SetRootComponent(Root);
	Root->RegisterComponent();
	UGeometryCollectionComponent* Comp = SpawnBreakableComponent(Actor, Asset);
	if (!TestNotNull(TEXT("component"), Comp)) { return false; }
	// Proxy init is deferred to the physics thread, so 0 here is expected; the
	// post-pump count below is the load-bearing one.
	UE_LOG(LogTemp, Display, TEXT("GCRuntime PoC: NumClusters(after RegisterComponent)=%d"), CountClusterUnions(World.Get()));

	StepPhysics(World.Get(), 0.5f);
	const int32 NumClustersBefore = CountClusterUnions(World.Get());
	UE_LOG(LogTemp, Display, TEXT("GCRuntime PoC: NumClusters(before crumble)=%d rootBrokenBefore=%d dynamicLeavesBefore=%d"),
		NumClustersBefore, Comp->IsRootBroken() ? 1 : 0, CountDynamicLeaves(Comp));
	TestTrue(TEXT("NumClusters>0 (code-built clustering reached solver)"), NumClustersBefore > 0);

	Comp->CrumbleActiveClusters();
	StepPhysics(World.Get(), 1.0f);
	const int32 NumClustersAfter = CountClusterUnions(World.Get());
	const int32 DynamicLeaves = CountDynamicLeaves(Comp);
	UE_LOG(LogTemp, Display, TEXT("GCRuntime PoC: IsRootBroken=%d NumClusters(after)=%d dynamicLeaves=%d"),
		Comp->IsRootBroken() ? 1 : 0, NumClustersAfter, DynamicLeaves);
	TestTrue(TEXT("IsRootBroken=1 after crumble"), Comp->IsRootBroken());
	TestTrue(TEXT("broken pieces released (dynamic leaves>0)"), DynamicLeaves > 0);
	return true;
}

// STAGE 2 production: real cut on a mesh prop -> GC fragments along the aim line,
// IsRootBroken after crumble, material matches target, live T inherited. Uses the
// cooked-safe LODResources extraction (editor: CPU access resident). If arbitrary
// static-mesh CPU access is blocked the helper refuses (documented) — the raw-array
// path is covered by the PoC above.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGCRuntimeCutFragmentsTest, "Game.Materials.GCRuntimeCutFragments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGCRuntimeCutFragmentsTest::RunTest(const FString& Parameters)
{
	using namespace RuneGcTest;
	CreatureFightFixture::FWorld World(TEXT("GCRuntimeCut"));
	if (!TestNotNull(TEXT("world"), World.Get())) { return false; }

	UStaticMesh* Cube = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	if (!TestNotNull(TEXT("engine cube loaded"), Cube)) { return false; }

	// Target prop: static mesh + live thermal state + a distinctive material.
	AActor* Target = World.Get()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("target prop"), Target)) { return false; }
	UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Target);
	Target->SetRootComponent(Mesh);
	Mesh->SetStaticMesh(Cube);
	Mesh->RegisterComponent();
	UMaterialInterface* TargetMaterial = Mesh->GetMaterial(0);
	URunePhysicsComponent* TargetPhysics = URunePhysicsComponent::AddToActor(Target, EMaterialType::Stone, 0.f);
	if (!TestNotNull(TEXT("target physics"), TargetPhysics)) { return false; }
	TargetPhysics->ApplyContactChargeDelta(77.f);
	const float SourceT = TargetPhysics->GetTemperature();
	const float SourceCharge = TargetPhysics->GetStoredCharge();

	// Extraction must succeed on the resident editor cube (cooked-safe path).
	TArray<float> Verts; TArray<int32> Indices; FString ExtractError;
	const bool bExtracted = FractureGC::RuneGcExtractMeshArrays(Cube, Verts, Indices, ExtractError);
	TestTrue(TEXT("LOD0 render arrays extracted (cooked-safe path)"), bExtracted);
	if (!bExtracted)
	{
		UE_LOG(LogTemp, Warning, TEXT("GCRuntimeCut CPU-access blocker: %s"), *ExtractError);
		return false;
	}

	FractureGC::FRuneGcCutResult Result;
	const int32 Spawned = FractureGC::FractureGCRuntimeCut(Target, FVector::ZeroVector, FVector(0.f, 0.f, 1.f), 4, &Result);
	TestEqual(TEXT("runtime cut spawned one GC fragment actor"), Spawned, 1);
	if (!TestNotNull(TEXT("fragment component"), Result.Component)) { return false; }
	TestEqual(TEXT("requested pieces"), Result.NumPieces, 4);

	// Material + live thermal inheritance asserted BEFORE physics ticks (the rune
	// physics component relaxes T on tick; inheritance is a spawn-time copy).
	TestTrue(TEXT("fragment material matches target"), Result.Component->GetMaterial(0) == TargetMaterial);
	if (TestNotNull(TEXT("fragment physics"), Result.Physics))
	{
		TestEqual(TEXT("inherited temperature"), Result.Physics->GetTemperature(), SourceT);
		TestEqual(TEXT("inherited charge"), Result.Physics->GetStoredCharge(), SourceCharge);
	}

	StepPhysics(World.Get(), 0.5f);
	const int32 NumClustersBefore = CountClusterUnions(World.Get());
	TestTrue(TEXT("production NumClusters>0"), NumClustersBefore > 0);
	Result.Component->CrumbleActiveClusters();
	StepPhysics(World.Get(), 1.0f);
	UE_LOG(LogTemp, Display, TEXT("GCRuntimeCut: IsRootBroken=%d NumClusters(before)=%d dynamicLeaves=%d"),
		Result.Component->IsRootBroken() ? 1 : 0, NumClustersBefore, CountDynamicLeaves(Result.Component));
	TestTrue(TEXT("production IsRootBroken=1 after crumble"), Result.Component->IsRootBroken());
	TestTrue(TEXT("production fragments released"), CountDynamicLeaves(Result.Component) > 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS