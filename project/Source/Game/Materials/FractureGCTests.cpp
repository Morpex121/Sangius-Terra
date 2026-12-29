#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/SceneComponent.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "GeometryCollection/GeometryCollectionEngineConversion.h"
#include "GeometryCollection/GeometryCollectionAlgo.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/TransformCollection.h"
#include "GeometryCollection/Facades/CollectionConnectionGraphFacade.h"
#include "PhysicsProxy/GeometryCollectionPhysicsProxy.h"
#include "GeometryCollectionProxyData.h"
#include "Chaos/ImplicitObject.h"
#include "PBDRigidsSolver.h"
#include "Chaos/PBDRigidsEvolutionGBF.h"
#include "Chaos/PBDRigidClustering.h"
#include "Chaos/ClusterUnionManager.h"
#include "Chaos/ParticleHandle.h"
#include "FractureEngineFracturing.h"
#include "FractureEngineSelection.h"
#include "Engine/StaticMesh.h"
#include "Engine/Engine.h"
#include "UObject/StrongObjectPtr.h"
#include "Materials/FractureGC.h"
#include "AM/Convergence/ConservativeTransfer.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RunePhysicsTestRoom.h"
#include "Runes/RunePhysicsTestItem.h"
#include "Runes/RuneTypes.h"
#include "Runes/RuneEffects.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "RHI.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneRoomSparseVoxel.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace FractureGCTest
{
	constexpr float Dt = 0.1f;

	// Иерархия кластеров по рецепту §5 скилла ue-gc-hierarchy-58: цепочка B→C (спека C/D1c).
	// Вариант A отключён — fatal assert в FractureEngine (run-20261121-170153), см. ниже.
	// Рабочий вариант = >=2 уровня и >=4 куска-листа с геометрией. Создаёт ли
	// конкретный API реальную иерархию — подтверждается только прогоном.

	struct FractureGCHierarchyStats
	{
		int32 Transforms = 0;
		int32 Levels = 0;     // глубина дерева + 1 (корень — уровень 0)
		int32 LeafPieces = 0; // листья с геометрией
		bool bHasHierarchy = false;
	};

	FractureGCHierarchyStats FractureGCMeasureHierarchy(const UGeometryCollection* GC)
	{
		FractureGCHierarchyStats Stats;
		if (!GC)
		{
			return Stats;
		}
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = GC->GetGeometryCollection();
		if (!Coll.IsValid())
		{
			return Stats;
		}
		const FGeometryCollection* Collection = Coll.Get();
		Stats.Transforms = Collection->Parent.Num();
		int32 MaxDepth = 0;
		for (int32 Index = 0; Index < Stats.Transforms; ++Index)
		{
			if (Collection->Parent[Index] != INDEX_NONE)
			{
				Stats.bHasHierarchy = true;
			}
			int32 Depth = 0;
			int32 Cursor = Collection->Parent[Index];
			while (Cursor != INDEX_NONE && Depth < 64)
			{
				++Depth;
				Cursor = Collection->Parent[Cursor];
			}
			MaxDepth = FMath::Max(MaxDepth, Depth);
			if (Collection->Children[Index].Num() == 0 && Collection->TransformToGeometryIndex[Index] != INDEX_NONE)
			{
				++Stats.LeafPieces;
			}
		}
		Stats.Levels = Stats.Transforms > 0 ? MaxDepth + 1 : 0;
		return Stats;
	}

	// Вариант A: VoronoiFracture по корневому трансформу куба, 8 сайтов внутри
	// bounds → ожидаемые корень + 8 кусков (2 уровня).
	// ОТКЛЮЧЁН в цепочке (спека C/D1c). Evidence run-20261121-170153,
	// Tests-20261121-170153.log:2663-2678: fatal assert «Index>=0 && Index<NumBits»
	// (BitArray.h:1481) внутри UnrealEditor-FractureEngine.dll. Callstack:
	// FractureGCBuildVariantA() FractureGCTests.cpp:98 ← FractureGCMakeHierarchicalGC() :193
	// ← FFractureGCThresholdTest::RunTest() :325. Краш остановил весь прогон.
	// Фатальный check() нельзя поймать измерением Parent/Children — A не вызывается.
	// Код сохранён для отдельного RESEARCH-гейта; причину падения здесь НЕ исследуем.
	UGeometryCollection* FractureGCBuildVariantA()
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Cube)
		{
			return nullptr;
		}
		UGeometryCollection* GC = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient);
		FGeometryCollectionEngineConversion::AppendStaticMesh(Cube, nullptr, FTransform::Identity, GC, false);
		GC->InitializeMaterials(false);
		FGeometryCollection* Collection = GC->GetGeometryCollection().Get();
		if (!Collection)
		{
			return nullptr;
		}
		FDataflowTransformSelection Selection;
		FFractureEngineSelection::GetRootBones(*Collection, Selection);
		const FBox Bounds = Collection->GetBoundingBox().GetBox();
		const FVector Center = Bounds.GetCenter();
		const FVector Quarter = Bounds.GetSize() * 0.25f;
		TArray<FVector> Sites;
		for (int32 X = -1; X <= 1; X += 2)
		{
			for (int32 Y = -1; Y <= 1; Y += 2)
			{
				for (int32 Z = -1; Z <= 1; Z += 2)
				{
					Sites.Add(Center + FVector(X * Quarter.X, Y * Quarter.Y, Z * Quarter.Z));
				}
			}
		}
		FFractureEngineFracturing::VoronoiFracture(*Collection, Selection, Sites, FTransform::Identity,
			/*RandomSeed*/1337, /*ChanceToFracture*/1.f, FIslandSplitSettings(),
			/*Grout*/0.f, /*Amplitude*/0.f, /*Frequency*/0.f, /*Persistence*/0.f, /*Lacunarity*/0.f,
			/*OctaveNumber*/0, /*PointSpacing*/0.f, /*bAddSamplesForCollision*/false, /*CollisionSampleSpacing*/0.f);
		GeometryCollectionAlgo::PrepareForSimulation(Collection);
		return GC;
	}

	// Вариант B: корневой GC + 4 дочерних GC-куба через AppendGeometry со смещением.
	UGeometryCollection* FractureGCBuildVariantB()
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Cube)
		{
			return nullptr;
		}
		UGeometryCollection* Root = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient);
		const FVector Offsets[4] = { FVector(-50.f, -50.f, 0.f), FVector(50.f, -50.f, 0.f), FVector(-50.f, 50.f, 0.f), FVector(50.f, 50.f, 0.f) };
		for (int32 Index = 0; Index < 4; ++Index)
		{
			UGeometryCollection* Child = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient);
			FGeometryCollectionEngineConversion::AppendStaticMesh(Cube, nullptr, FTransform::Identity, Child, false);
			Root->AppendGeometry(*Child, false, FTransform(Offsets[Index]));
		}
		Root->InitializeMaterials(false);
		GeometryCollectionAlgo::PrepareForSimulation(Root->GetGeometryCollection().Get());
		return Root;
	}

	// Вариант C: ручная иерархия Parent/Children — 4 куска AppendStaticMesh
	// под общим кластерным корнем (AppendTransform + ParentTransforms).
	UGeometryCollection* FractureGCBuildVariantC()
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Cube)
		{
			return nullptr;
		}
		UGeometryCollection* GC = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient);
		const FVector Offsets[4] = { FVector(-50.f, -50.f, 0.f), FVector(50.f, -50.f, 0.f), FVector(-50.f, 50.f, 0.f), FVector(50.f, 50.f, 0.f) };
		for (int32 Index = 0; Index < 4; ++Index)
		{
			FGeometryCollectionEngineConversion::AppendStaticMesh(Cube, nullptr, FTransform(Offsets[Index]), GC, false);
		}
		FGeometryCollection* Collection = GC->GetGeometryCollection().Get();
		if (!Collection)
		{
			return nullptr;
		}
		const int32 NumPieces = Collection->Parent.Num();
		if (NumPieces < 4)
		{
			return nullptr;
		}
		const int32 RootIndex = Collection->AppendTransform(FTransformCollection::SingleTransform(FTransform::Identity), FTransform::Identity);
		TArray<int32> Pieces;
		for (int32 Index = 0; Index < NumPieces; ++Index)
		{
			Pieces.Add(Index);
		}
		Collection->ParentTransforms(RootIndex, Pieces);
		Collection->SimulationType[RootIndex] = FGeometryCollection::FST_Clustered;
		for (int32 Index = 0; Index < NumPieces; ++Index)
		{
			Collection->SimulationType[Index] = FGeometryCollection::FST_Rigid;
		}
		// Level — расстояние от корня (TransformCollection.h:47), отдельный атрибут
		// Transform-группы, НЕ член FTransformCollection. AppendStaticMesh/AppendTransform
		// оставляют Level=0 у всех трансформов; Parent/Children сами по себе кластер не
		// делают. Гипотеза broken=0 (run-20261121-172918): без Level корень не опознаётся
		// как кластер для симуляции → cluster-union не создаётся → ломать нечего.
		// GetAttribute в 5.8 только const (ManagedArrayCollection.h:354) — C2440.
		// Неконстантный путь: FindAttribute (:261), при отсутствии — AddAttribute (:139).
		TManagedArray<int32>* Levels = Collection->FindAttribute<int32>(FTransformCollection::LevelAttribute, FTransformCollection::TransformGroup);
		if (!Levels)
		{
			Levels = &Collection->AddAttribute<int32>(FTransformCollection::LevelAttribute, FTransformCollection::TransformGroup);
		}
		for (int32 Index = 0; Index < NumPieces; ++Index)
		{
			(*Levels)[Index] = 1;
		}
		(*Levels)[RootIndex] = 0;
		GC->InitializeMaterials(false);
		GeometryCollectionAlgo::PrepareForSimulation(Collection);
		return GC;
	}

	// Цепочка B→C (спека C/D1c): первый вариант с измеренной иерархией >=2 уровня / >=4 куска.
	// A отключён — fatal BitArray assert в FractureEngine (run-20261121-170153), см. выше.
	// Каждый вариант пробуется один раз; два провала одного варианта не повторяются.
	UGeometryCollection* FractureGCMakeHierarchicalGC()
	{
		typedef UGeometryCollection* (*FractureGCBuildFn)();
		const FractureGCBuildFn Builders[] = { &FractureGCBuildVariantB, &FractureGCBuildVariantC };
		const TCHAR* VariantNames[] = { TEXT("B(AppendGeometry)"), TEXT("C(manual Parent/Children)") };
		for (int32 Index = 0; Index < 2; ++Index)
		{
			UGeometryCollection* GC = Builders[Index]();
			const FractureGCHierarchyStats Stats = FractureGCMeasureHierarchy(GC);
			UE_LOG(LogTemp, Display, TEXT("FractureGC hierarchy variant %s: transforms=%d levels=%d leafPieces=%d"),
				VariantNames[Index], Stats.Transforms, Stats.Levels, Stats.LeafPieces);
			if (GC && Stats.bHasHierarchy && Stats.Levels >= 2 && Stats.LeafPieces >= 4)
			{
				return GC;
			}
		}
		return nullptr;
	}

	// D6: одиночный сплошной куб 100x100x100 см (гранит). Разрез по прицелу —
	// геометрический (PlaneCutter), иерархия кластеров для него не нужна.
	UGeometryCollection* FractureGCBuildSolidCube()
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Cube)
		{
			return nullptr;
		}
		UGeometryCollection* GC = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient);
		FGeometryCollectionEngineConversion::AppendStaticMesh(Cube, nullptr, FTransform::Identity, GC, false);
		GC->InitializeMaterials(false);
		return GC;
	}

	// D6: независимый замер объёма (signed tetrahedra, идиом
	// RuneHybridPlaneCut.Test.cpp:8-18) по атрибутам GC; скрытые грани не считаются.
	double FractureGCMeasureVolume(const UGeometryCollection* GC)
	{
		if (!GC)
		{
			return 0.0;
		}
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = GC->GetGeometryCollection();
		if (!Coll.IsValid())
		{
			return 0.0;
		}
		const FGeometryCollection* C = Coll.Get();
		double Total = 0.0;
		const int32 NumGeom = C->FaceStart.Num();
		for (int32 g = 0; g < NumGeom; ++g)
		{
			const FTransform3f& T = C->Transform[C->TransformIndex[g]];
			double Signed = 0.0;
			const int32 FS = C->FaceStart[g];
			const int32 FE = FS + C->FaceCount[g];
			for (int32 f = FS; f < FE; ++f)
			{
				if (!C->Visible[f])
				{
					continue;
				}
				const FIntVector& Tri = C->Indices[f];
				const FVector A(T.TransformPosition(C->Vertex[Tri.X]));
				const FVector B(T.TransformPosition(C->Vertex[Tri.Y]));
				const FVector Cv(T.TransformPosition(C->Vertex[Tri.Z]));
				Signed += FVector::DotProduct(A, FVector::CrossProduct(B, Cv)) / 6.0;
			}
			Total += FMath::Abs(Signed);
		}
		return Total;
	}

	// D6: объёмно-взвешенный центроид коллекции (знак winding скорректирован).
	FVector FractureGCMeasureCentroid(const UGeometryCollection* GC)
	{
		if (!GC)
		{
			return FVector::ZeroVector;
		}
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = GC->GetGeometryCollection();
		if (!Coll.IsValid())
		{
			return FVector::ZeroVector;
		}
		const FGeometryCollection* C = Coll.Get();
		double TotalVolume = 0.0;
		FVector Weighted = FVector::ZeroVector;
		const int32 NumGeom = C->FaceStart.Num();
		for (int32 g = 0; g < NumGeom; ++g)
		{
			const FTransform3f& T = C->Transform[C->TransformIndex[g]];
			double Signed = 0.0;
			FVector PartWeighted = FVector::ZeroVector;
			const int32 FS = C->FaceStart[g];
			const int32 FE = FS + C->FaceCount[g];
			for (int32 f = FS; f < FE; ++f)
			{
				if (!C->Visible[f])
				{
					continue;
				}
				const FIntVector& Tri = C->Indices[f];
				const FVector A(T.TransformPosition(C->Vertex[Tri.X]));
				const FVector B(T.TransformPosition(C->Vertex[Tri.Y]));
				const FVector Cv(T.TransformPosition(C->Vertex[Tri.Z]));
				const double Tetra = FVector::DotProduct(A, FVector::CrossProduct(B, Cv)) / 6.0;
				Signed += Tetra;
				PartWeighted += Tetra * (A + B + Cv) / 4.0;
			}
			const double Sign = Signed >= 0.0 ? 1.0 : -1.0;
			TotalVolume += FMath::Abs(Signed);
			Weighted += Sign * PartWeighted;
		}
		return TotalVolume > 0.0 ? FVector(Weighted / TotalVolume) : FVector::ZeroVector;
	}

	// D6: диапазон проекций вершин на нормаль относительно точки плоскости.
	void FractureGCProjectionRange(const UGeometryCollection* GC, const FVector& Point, const FVector& Normal,
		double& OutMin, double& OutMax)
	{
		OutMin = TNumericLimits<double>::Max();
		OutMax = TNumericLimits<double>::Lowest();
		if (!GC)
		{
			return;
		}
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = GC->GetGeometryCollection();
		if (!Coll.IsValid())
		{
			return;
		}
		const FGeometryCollection* C = Coll.Get();
		const int32 NumGeom = C->FaceStart.Num();
		for (int32 g = 0; g < NumGeom; ++g)
		{
			const FTransform3f& T = C->Transform[C->TransformIndex[g]];
			const int32 VS = C->VertexStart[g];
			const int32 VE = VS + C->VertexCount[g];
			for (int32 v = VS; v < VE; ++v)
			{
				const FVector P(T.TransformPosition(C->Vertex[v]));
				const double Proj = FVector::DotProduct(P - Point, Normal);
				OutMin = FMath::Min(OutMin, Proj);
				OutMax = FMath::Max(OutMax, Proj);
			}
		}
	}

	// D6: fixture оплаты по зелёному идиому RuneRoomPayerTransaction.Test.cpp:52-77
	// (только публичный API). Water — immediate-каст через курсор; Stone — legacy
	// fracture-commit прямым бюджетным вызовом ПОСЛЕ освобождения резерва.
	struct FractureGCD6PaymentFixture
	{
		UWorld* World = nullptr;
		APawn* Pawn = nullptr;
		APlayerController* PC = nullptr;
		URuneCasterComponent* Caster = nullptr;
		URuneLoadoutComponent* Loadout = nullptr;
		UResonanceComponent* Payer = nullptr;
		ARunePhysicsTestRoom* Room = nullptr;
		ARunePhysicsTestItem* Water = nullptr;
		ARunePhysicsTestItem* Stone = nullptr;

		bool Initialize()
		{
			const UWorld::InitializationValues Initialization = UWorld::InitializationValues()
				.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false);
			World = UWorld::CreateWorld(EWorldType::Game, false,
				MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("D6ImmediateRelease")),
				GetTransientPackage(), false, GMaxRHIFeatureLevel, &Initialization);
			if (!World)
			{
				return false;
			}
			Room = World->SpawnActor<ARunePhysicsTestRoom>();
			Pawn = World->SpawnActor<APawn>();
			PC = World->SpawnActor<APlayerController>();
			if (!Room || !Pawn || !PC)
			{
				return false;
			}
			USceneComponent* Root = NewObject<USceneComponent>(Pawn);
			Pawn->AddInstanceComponent(Root);
			Pawn->SetRootComponent(Root);
			Root->RegisterComponent();
			Loadout = NewObject<URuneLoadoutComponent>(Pawn);
			Pawn->AddInstanceComponent(Loadout);
			Loadout->RegisterComponent();
			Payer = NewObject<UResonanceComponent>(Pawn);
			Pawn->AddInstanceComponent(Payer);
			Payer->RegisterComponent();
			Caster = NewObject<URuneCasterComponent>(Pawn);
			Pawn->AddInstanceComponent(Caster);
			Caster->RegisterComponent();
			Pawn->DispatchBeginPlay();
			PC->DispatchBeginPlay();
			PC->Possess(Pawn);
			Water = Room->CreateItem(TEXT("d6-water"), EMaterialType::Water, .01, .1, FVector(5, 0, 0));
			Stone = Room->CreateItem(TEXT("d6-granite"), EMaterialType::Stone, 1.0, .5, FVector(-5, 0, 0));
			if (!Water || !Stone)
			{
				return false;
			}
			Room->bSourcesReady = true;
			Room->RecomputeLedger();
			Room->Ledger.InitialJ = Room->Ledger.ThermalJ + Room->Ledger.KineticJ + Room->Ledger.PotentialJ;
			Water->AddPart(TEXT("/Engine/BasicShapes/Sphere.Sphere"), FVector::ZeroVector, FVector(.2f));
			Stone->AddPart(TEXT("/Engine/BasicShapes/Cube.Cube"), FVector::ZeroVector, FVector(1.f));
			Pawn->SetActorLocation(FVector::ZeroVector);
			PC->SetControlRotation(FRotator::ZeroRotator);
			PC->SetViewTarget(Pawn);
			return true;
		}

		~FractureGCD6PaymentFixture()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}
	};

	// RAII-мир по зелёному идиому MaterialContactGraphTests.cpp:27-58:
	// physics scene + зарегистрированный FWorldContext. Без контекста
	// UWorld::Tick крашится «WorldContext requested with invalid context object»
	// (run-20261120-172930, FractureGCTests.cpp:52). Порядок сноса: сначала
	// DestroyWorld, затем DestroyWorldContext.
	struct FractureGCTestWorld
	{
		TStrongObjectPtr<UWorld> World;

		explicit FractureGCTestWorld(const TCHAR* Tag)
		{
			const FName Name(*FString::Printf(TEXT("FractureGCWorld_%s_%llu"), Tag, (unsigned long long)GFrameCounter));
			const UWorld::InitializationValues Settings = UWorld::InitializationValues()
				.AllowAudioPlayback(false)
				.CreatePhysicsScene(true)
				.CreateNavigation(false)
				.CreateAISystem(false)
				.ShouldSimulatePhysics(true);
			World.Reset(UWorld::CreateWorld(EWorldType::Game, false, Name,
				GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
			if (GEngine && World.IsValid())
			{
				FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
				Context.SetCurrentWorld(World.Get());
			}
			if (World.IsValid())
			{
				World->GetWorldSettings()->NotifyBeginPlay();
			}
		}

		~FractureGCTestWorld()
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

	void StepWorld(UWorld* World)
	{
		++GFrameCounter;
		FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
		const FVector Gravity(0.f, 0.f, -980.f);
		if (Scene)
		{
			Scene->SetUpForFrame(&Gravity, Dt, 0, 1, Dt, 1, false);
			Scene->StartFrame();
		}
		if (World) World->Tick(LEVELTICK_All, Dt);
		if (Scene)
		{
			Scene->WaitPhysScenes();
			Scene->EndFrame();
		}
	}

	AActor* SpawnObject(UWorld* World, const FMaterialProfile& Profile)
	{
		AActor* Actor = World ? World->SpawnActor<AActor>() : nullptr;
		if (!Actor) return nullptr;
		USceneComponent* Root = NewObject<USceneComponent>(Actor);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		UMaterialStateComponent* State = NewObject<UMaterialStateComponent>(Actor);
		State->Profile = Profile;
		State->RegisterComponent();
		return Actor;
	}

	FMaterialProfile MakeTestProfile(EBrittlenessResponse Response, float TemperatureK)
	{
		FMaterialProfile P;
		P.MaterialName = FName(TEXT("FractureGCTestMaterial"));
		P.FractureThreshold = 50.f;
		P.BrittlenessResponse = Response;
		P.MeltingPoint_K = 1000.f;
		P.Temperature_K = TemperatureK;
		return P;
	}

	FRuneEffectPackage MakePackage(bool bFractured, float Shock)
	{
		FRuneEffectPackage Package;
		Package.bValid = true;
		Package.bFractured = bFractured;
		Package.bHasThermalShock = true;
		Package.ThermalShock = Shock;
		return Package;
	}

	int32 CountFragments(AActor* Actor)
	{
		TArray<UGeometryCollectionComponent*> Comps;
		if (Actor) Actor->GetComponents<UGeometryCollectionComponent>(Comps);
		return Comps.Num();
	}


}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFractureGCThresholdTest, "Game.Materials.FractureThreshold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFractureGCThresholdTest::RunTest(const FString& Parameters)
{
	using namespace FractureGCTest;
	const FMaterialProfile Profile = MakeTestProfile(EBrittlenessResponse::Constant, 293.f);
	auto Should = [&Profile](bool bFlag, float Load) { return FractureGC::FractureGCShouldFracture(MakePackage(bFlag, Load), Profile, Profile.Temperature_K); };
	TestFalse(TEXT("below thr"), Should(true, 40.f));
	TestTrue(TEXT("above thr"), Should(true, 60.f));
	TestFalse(TEXT("no flag"), Should(false, 600.f));
	FractureGCTestWorld TestWorld(TEXT("Threshold"));
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("world"), World)) return false;
	AActor* Cold = SpawnObject(World, Profile);
	AActor* Hot = SpawnObject(World, Profile);
	UGeometryCollection* GC = FractureGCMakeHierarchicalGC();
	if (TestNotNull(TEXT("cold"), Cold) && TestNotNull(TEXT("hot"), Hot) && TestNotNull(TEXT("GC asset"), GC))
	{
		StepWorld(World);
		if (Should(true, 40.f))
		{
			FractureGC::FractureGCSpawnFragments(Cold, GC, 8);
		}
		if (Should(true, 60.f))
		{
			FractureGC::FractureGCSpawnFragments(Hot, GC, 8);
		}
		StepWorld(World);
		TestEqual(TEXT("intact no GC"), CountFragments(Cold), 0);
		TestEqual(TEXT("fractured GC"), CountFragments(Hot), 8);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFractureGCBrittlenessTest, "Game.Materials.BrittlenessTemperature",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFractureGCBrittlenessTest::RunTest(const FString& Parameters)
{
	using namespace FractureGCTest;
	const float TCold = 293.f;
	const float THot = 900.f;
	auto Should = [](const FMaterialProfile& P, float Load) { return FractureGC::FractureGCShouldFracture(MakePackage(true, Load), P, P.Temperature_K); };
	auto Thr = [](const FMaterialProfile& P) { return FractureGC::FractureGCEffectiveThreshold(P, P.Temperature_K); };
	const FMaterialProfile IncCold = MakeTestProfile(EBrittlenessResponse::IncreasesWhenHeated, TCold);
	const FMaterialProfile IncHot = MakeTestProfile(EBrittlenessResponse::IncreasesWhenHeated, THot);
	TestFalse(TEXT("Inc cold"), Should(IncCold, 40.f));
	TestTrue(TEXT("Inc hot fractured"), Should(IncHot, 40.f));
	TestTrue(TEXT("Inc thr drops"), Thr(IncHot) < Thr(IncCold));
	const FMaterialProfile DecCold = MakeTestProfile(EBrittlenessResponse::DecreasesWhenHeated, TCold);
	const FMaterialProfile DecHot = MakeTestProfile(EBrittlenessResponse::DecreasesWhenHeated, THot);
	TestTrue(TEXT("Dec cold"), Should(DecCold, 60.f));
	TestFalse(TEXT("Dec hot"), Should(DecHot, 60.f));
	TestTrue(TEXT("Dec thr rises"), Thr(DecHot) > Thr(DecCold));
	const FMaterialProfile ConCold = MakeTestProfile(EBrittlenessResponse::Constant, TCold);
	const FMaterialProfile ConHot = MakeTestProfile(EBrittlenessResponse::Constant, THot);
	TestEqual(TEXT("Const thr equal"), Thr(ConCold), Thr(ConHot));
	TestTrue(TEXT("Const cold"), Should(ConCold, 60.f));
	TestTrue(TEXT("Const hot"), Should(ConHot, 60.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFractureGCFragmentBoundTest, "Game.Materials.FragmentBound",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFractureGCFragmentBoundTest::RunTest(const FString& Parameters)
{
	using namespace FractureGCTest;
	FractureGCTestWorld TestWorld(TEXT("Bound"));
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("world"), World)) return false;
	AActor* Actor = SpawnObject(World, MakeTestProfile(EBrittlenessResponse::Constant, 293.f));
	UGeometryCollection* GC = FractureGCMakeHierarchicalGC();
	if (TestNotNull(TEXT("actor"), Actor) && TestNotNull(TEXT("hierarchical GC asset"), GC))
	{
		const FractureGCHierarchyStats Stats = FractureGCMeasureHierarchy(GC);
		TestTrue(TEXT("hierarchy >=2 levels"), Stats.Levels >= 2);
		TestTrue(TEXT("hierarchy >=4 pieces"), Stats.LeafPieces >= 4);
		StepWorld(World);
		const int32 Spawned = FractureGC::FractureGCSpawnFragments(Actor, GC, 1000);
		StepWorld(World);
		TestTrue(TEXT("cap respected"), Spawned <= FractureGC::MaxFragmentsPerObject);
		TestEqual(TEXT("cap exact"), Spawned, FractureGC::MaxFragmentsPerObject);
		TestEqual(TEXT("comps at cap"), CountFragments(Actor), FractureGC::MaxFragmentsPerObject);

		// Реальные обломки: фрагменты получают физику и ломаются
		// ApplyExternalStrain + CrumbleCluster, а не висят целыми кластерами.
		TArray<UGeometryCollectionComponent*> Fragments;
		Actor->GetComponents<UGeometryCollectionComponent>(Fragments);
		for (int32 Index = 0; Index < Fragments.Num(); ++Index)
		{
			UGeometryCollectionComponent* Fragment = Fragments[Index];
			Fragment->SetRelativeLocation(FVector(Index * 250.f, 0.f, 0.f));
			Fragment->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Fragment->SetCollisionObjectType(ECC_PhysicsBody);
			Fragment->SetCollisionResponseToAllChannels(ECR_Block);
			Fragment->SetSimulatePhysics(true);
		}
		StepWorld(World);
		StepWorld(World);
		for (int32 Index = 0; Index < Fragments.Num(); ++Index)
		{
			UGeometryCollectionComponent* Fragment = Fragments[Index];
			const int32 RootIndex = Fragment->GetRootIndex();
			Fragment->ApplyExternalStrain(RootIndex, Fragment->GetComponentLocation(), 100.f, 1, 1.f, 1000.f);
			Fragment->CrumbleCluster(RootIndex);
		}
		StepWorld(World);
		StepWorld(World);
		StepWorld(World);
		int32 BrokenCount = 0;
		for (int32 Index = 0; Index < Fragments.Num(); ++Index)
		{
			if (Fragments[Index] && Fragments[Index]->IsRootBroken())
			{
				++BrokenCount;
			}
		}
		UE_LOG(LogTemp, Display, TEXT("FractureGC FragmentBound: broken=%d of %d"), BrokenCount, Fragments.Num());
		TestTrue(TEXT("real fragments broken"), BrokenCount > 0);
		TestEqual(TEXT("cap holds on real fragments"), CountFragments(Actor), FractureGC::MaxFragmentsPerObject);

		const int32 Second = FractureGC::FractureGCSpawnFragments(Actor, GC, 1000);
		StepWorld(World);
		TestEqual(TEXT("second zero"), Second, 0);
		TestEqual(TEXT("total at cap"), CountFragments(Actor), FractureGC::MaxFragmentsPerObject);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFractureGCTerrainUntouchedTest, "Game.Materials.TerrainUntouched",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFractureGCTerrainUntouchedTest::RunTest(const FString& Parameters)
{
	using namespace FractureGCTest;
	using namespace RuneRoomSparseVoxel;

	TSharedRef<FBudget> Budget = MakeShared<FBudget>();
	FInitialBuilder Builder;
	TestEqual(TEXT("begin"), (int32)Builder.Begin(Budget, FIntVector(16, 16, 16), 777), (int32)EResult::Ok);
	const FIntVector Cells[] = { FIntVector(0,0,0), FIntVector(1,2,3), FIntVector(8,8,8), FIntVector(15,15,15) };
	for (const FIntVector& Cell : Cells)
	{
		FCell Value;
		Value.bOccupied = true;
		Value.Material = 2;
		int32 Used = 0;
		bool bAccepted = false;
		// PumpCell инкрементальный (RuneRoomSparseVoxel.cpp:249-315): сброс 128
		// дескрипторов и аллокация чанка делают ранний return Ok с Accepted=false;
		// Accepted=true только когда запись ячейки завершена. Один вызов на ячейку
		// не принимал её (run-20261121-172918, log:2561). Качаем до принятия —
		// тот же идиом, что в production-цикле RuneRoomSparseVoxel.cpp:461-465.
		EResult PumpResult = EResult::Ok;
		for (int32 Pump = 0; Pump < 16 && !bAccepted; ++Pump)
		{
			PumpResult = Builder.PumpCell(Cell, Value, 8192, Used, bAccepted);
			if (PumpResult != EResult::Ok)
			{
				break;
			}
		}
		TestEqual(TEXT("pump ok"), (int32)PumpResult, (int32)EResult::Ok);
		TestTrue(TEXT("cell accepted"), bAccepted);
	}
	FSource Terrain;
	TestEqual(TEXT("commit"), (int32)Builder.Commit(Terrain), (int32)EResult::Ok);
	if (!Terrain.IsValid()) return false;

	// D-fix: Accepted=true — не доказательство записи. Читаем ячейки обратно:
	// добавление terrain-ячейки реально состоялось (координаты в пределах 16^3,
	// один чанк, лимиты RuneRoomSparseVoxel.h не превышены). Pump-цикл выше —
	// тот же идиом, что production FromDense (RuneRoomSparseVoxel.cpp:461-467):
	// первая ячейка требует 2 pump (сброс 128 дескрипторов + аллокация чанка,
	// затем очистка 4096 ячеек + запись), остальные — по одному.
	for (const FIntVector& Cell : Cells)
	{
		FCell Written;
		TestTrue(TEXT("cell readable"), Terrain->Read(Cell, Written));
		TestTrue(TEXT("cell occupied"), Written.bOccupied);
		TestEqual(TEXT("cell material"), (int32)Written.Material, 2);
	}

	auto ReadAll = [&Terrain](TArray<FCell>& Out)
	{
		Out.Reserve(4096);
		for (int32 Index = 0; Index < 4096; ++Index)
		{
			FIntVector Cell;
			FCell Value;
			Terrain->Coordinates(Index, Cell);
			Terrain->Read(Cell, Value);
			Out.Add(Value);
		}
	};
	TArray<FCell> Before;
	ReadAll(Before);
	const uint64 RevisionBefore = Terrain->Revision();
	const uint64 SourceIdBefore = Terrain->SourceId();

	FractureGCTestWorld TestWorld(TEXT("Terrain"));
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("world"), World)) return false;
	const FMaterialProfile Profile = MakeTestProfile(EBrittlenessResponse::IncreasesWhenHeated, 900.f);
	AActor* Actor = SpawnObject(World, Profile);
	UGeometryCollection* GC = FractureGCMakeHierarchicalGC();
	if (TestNotNull(TEXT("actor"), Actor) && TestNotNull(TEXT("GC asset"), GC))
	{
		StepWorld(World);
		TestTrue(TEXT("fractures"), FractureGC::FractureGCShouldFracture(MakePackage(true, 60.f), Profile, Profile.Temperature_K));
		const int32 Spawned = FractureGC::FractureGCSpawnFragments(Actor, GC, 1000);
		StepWorld(World);
		TestTrue(TEXT("spawned"), Spawned > 0);

		TArray<FCell> After;
		ReadAll(After);
		int32 Mismatches = 0;
		for (int32 Index = 0; Index < Before.Num(); ++Index)
		{
			const FCell& Old = Before[Index];
			const FCell& New = After[Index];
			if (New.bOccupied != Old.bOccupied || New.Material != Old.Material || New.InteriorFaces != Old.InteriorFaces) ++Mismatches;
		}
		TestEqual(TEXT("cells identical"), Mismatches, 0);
		TestEqual(TEXT("revision same"), Terrain->Revision(), RevisionBefore);
		TestEqual(TEXT("source id same"), Terrain->SourceId(), SourceIdBefore);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFractureGCPlanarCutTwoHalvesTest, "Game.Materials.PlanarCutTwoHalves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFractureGCPlanarCutTwoHalvesTest::RunTest(const FString& Parameters)
{
	using namespace FractureGCTest;
	FractureGCTestWorld TestWorld(TEXT("CutHalves"));
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("world"), World)) return false;
	const FMaterialProfile Profile = MakeTestProfile(EBrittlenessResponse::Constant, 750.f);
	AActor* Actor = SpawnObject(World, Profile);
	UGeometryCollection* GC = FractureGCBuildSolidCube();
	if (!TestNotNull(TEXT("actor"), Actor) || !TestNotNull(TEXT("cube GC"), GC)) return false;
	UMaterialStateComponent* State = Actor->FindComponentByClass<UMaterialStateComponent>();
	URunePhysicsComponent* Physics = NewObject<URunePhysicsComponent>(Actor);
	Physics->RegisterComponent();
	Physics->ApplyContactChargeDelta(123.f);
	StepWorld(World);
	// Снимаем состояние тела НЕПОСРЕДСТВЕННО перед разрезом (подсистемы могут
	// релаксировать T/Charge на тиках — наследие сравнивается с актуальным телом).
	const float SourceT = State ? State->Profile.Temperature_K : 0.f;
	const EMaterialPhase SourcePhase = State ? State->GetPhase() : EMaterialPhase::Solid;
	const float SourceCharge = Physics->GetStoredCharge();
	const double SourceVolume = FractureGCMeasureVolume(GC);
	TestTrue(TEXT("source cube volume 1e6 cm3"), FMath::Abs(SourceVolume - 1000000.0) < 10000.0);
	FractureGC::FFractureGCPlanarCutResult Result;
	const int32 Halves = FractureGC::FractureGCPlanarCut(Actor, GC, FVector::ZeroVector, FVector(0.f, 0.f, 1.f), &Result);
	StepWorld(World);
	TestEqual(TEXT("two halves"), Halves, 2);
	TestEqual(TEXT("two GC comps"), CountFragments(Actor), 2);
	if (Halves != 2) return false;
	TArray<UGeometryCollectionComponent*> Comps;
	Actor->GetComponents<UGeometryCollectionComponent>(Comps);
	double Sum = 0.0;
	for (int32 Index = 0; Index < Comps.Num(); ++Index)
	{
		const double Volume = FractureGCMeasureVolume(Comps[Index]->GetRestCollection());
		TestTrue(TEXT("half positive volume"), Volume > 0.0);
		Sum += Volume;
	}
	TestTrue(TEXT("halves volume = source +/-1%"), FMath::Abs(Sum - SourceVolume) <= 0.01 * SourceVolume);
	TestEqual(TEXT("result halves count"), Result.Halves.Num(), 2);
	for (const FractureGC::FFractureGCHalfState& Half : Result.Halves)
	{
		TestEqual(TEXT("inherited T"), Half.TemperatureK, SourceT);
		TestTrue(TEXT("inherited Phase"), Half.Phase == SourcePhase);
		TestTrue(TEXT("homogeneous density"), FMath::Abs(Half.Charge - SourceCharge *
			(Half.VolumeCm3 / Result.HalvesVolumeCm3)) < 1.e-5f);
	}
	if (Result.Halves.Num() != 2) return false;
	TestTrue(TEXT("total charge"), FMath::Abs(Result.Halves[0].Charge + Result.Halves[1].Charge - SourceCharge) < 1.e-5f);
	float A=0, B=0, C=0, D=0;
	TestTrue(TEXT("asymmetric signed split"), TerraTransfer::SplitCharge(-12,1,3,A,B) && A==-3 && B==-9);
	TestTrue(TEXT("repeat and recombine"), TerraTransfer::SplitCharge(B,1,2,C,D) && A+C+D==-12 && C==-3 && D==-6);
	TestFalse(TEXT("degenerate refused"), TerraTransfer::SplitCharge(1,0,1,A,B));
	TestTrue(TEXT("refusal atomic"), A==-3 && B==-9);
	// Исходный ассет не изменён: разрез работает на копии.
	TestTrue(TEXT("source asset intact"), FMath::Abs(FractureGCMeasureVolume(GC) - SourceVolume) < 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFractureGCPlanarCutFollowsAimTest, "Game.Materials.PlanarCutFollowsAim",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFractureGCPlanarCutFollowsAimTest::RunTest(const FString& Parameters)
{
	using namespace FractureGCTest;
	FractureGCTestWorld TestWorld(TEXT("CutAim"));
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("world"), World)) return false;
	AActor* Actor = SpawnObject(World, MakeTestProfile(EBrittlenessResponse::Constant, 293.f));
	UGeometryCollection* GC = FractureGCBuildSolidCube();
	if (!TestNotNull(TEXT("actor"), Actor) || !TestNotNull(TEXT("cube GC"), GC)) return false;
	StepWorld(World);
	// Наклонный прицел: плоскость обязана быть перпендикулярна ему, а не осям куба.
	const FVector Aim = FVector(1.f, 2.f, -1.f).GetSafeNormal();
	const FVector Hit = FVector::ZeroVector;
	FractureGC::FFractureGCPlanarCutResult Result;
	const int32 Halves = FractureGC::FractureGCPlanarCut(Actor, GC, Hit, Aim, &Result);
	StepWorld(World);
	TestEqual(TEXT("two halves"), Halves, 2);
	if (Halves != 2) return false;
	TArray<UGeometryCollectionComponent*> Comps;
	Actor->GetComponents<UGeometryCollectionComponent>(Comps);
	if (Comps.Num() != 2) return false;
	// Независимый замер центроидов половин: у центрально-симметричного куба,
	// разрезанного через центр, вектор между центроидами вдоль нормали плоскости.
	const FVector Centroid0 = FractureGCMeasureCentroid(Comps[0]->GetRestCollection());
	const FVector Centroid1 = FractureGCMeasureCentroid(Comps[1]->GetRestCollection());
	const FVector Delta = Centroid1 - Centroid0;
	TestTrue(TEXT("centroids separated"), Delta.Size() > 1.0);
	// D6-fix2 (§15.6: тест изменён, потому что закреплял дефект ИЗМЕРЕНИЯ):
	// перпендикулярность плоскости прицелу измеряется по нормали Result.PlaneNormal,
	// НЕ по Delta центроидов. Центрально-симметричный куб даёт C0=-C1, но центроид
	// наклонно срезанной половины НЕ вдоль нормали (клиппинг гранями куба) — Delta-угол
	// геометрически неверный прокси (замер run-20261123-010611: 5.77° при верной нормали).
	// Реальная геометрия подтверждена проекционными проверками сторон ниже (Max0<=0.01).
	const double CosAngle = FMath::Clamp(FVector::DotProduct(Result.PlaneNormal.GetSafeNormal(), Aim), -1.0, 1.0);
	const double AngleDeg = FMath::RadiansToDegrees(FMath::Acos(CosAngle));
	TestTrue(TEXT("plane perpendicular to aim +/-2deg"), AngleDeg <= 2.0);
	// Плоскость прошла через точку попадания: середина центроидов = центр куба.
	const FVector Mid = (Centroid0 + Centroid1) * 0.5;
	TestTrue(TEXT("plane through hit point"), Mid.Size() <= 0.5);
	// Прямая проверка сторон: все вершины половины по свою сторону плоскости.
	double Min0 = 0.0, Max0 = 0.0, Min1 = 0.0, Max1 = 0.0;
	FractureGCProjectionRange(Comps[0]->GetRestCollection(), Hit, Aim, Min0, Max0);
	FractureGCProjectionRange(Comps[1]->GetRestCollection(), Hit, Aim, Min1, Max1);
	TestTrue(TEXT("negative half stays negative"), Max0 <= 0.01);
	TestTrue(TEXT("positive half stays positive"), Min1 >= -0.01);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFractureGCCutNotThresholdTest, "Game.Materials.CutNotThreshold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFractureGCCutNotThresholdTest::RunTest(const FString& Parameters)
{
	using namespace FractureGCTest;
	FractureGCTestWorld TestWorld(TEXT("CutNoThr"));
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("world"), World)) return false;
	FMaterialProfile Profile = MakeTestProfile(EBrittlenessResponse::Constant, 293.f);
	Profile.FractureThreshold = 1.e9f;
	AActor* Actor = SpawnObject(World, Profile);
	UGeometryCollection* GC = FractureGCBuildSolidCube();
	if (!TestNotNull(TEXT("actor"), Actor) || !TestNotNull(TEXT("cube GC"), GC)) return false;
	// Порог разрушения НЕ пройден: ни strain, ни thermal не дают fracture.
	TestFalse(TEXT("no fracture zero shock"), FractureGC::FractureGCShouldFracture(MakePackage(true, 0.f), Profile, Profile.Temperature_K));
	TestFalse(TEXT("no fracture below giant threshold"), FractureGC::FractureGCShouldFracture(MakePackage(false, 1000.f), Profile, Profile.Temperature_K));
	StepWorld(World);
	const double SourceVolume = FractureGCMeasureVolume(GC);
	FractureGC::FFractureGCPlanarCutResult Result;
	const int32 Halves = FractureGC::FractureGCPlanarCut(Actor, GC, FVector::ZeroVector, FVector(0.f, 0.f, 1.f), &Result);
	TestEqual(TEXT("cut without threshold"), Halves, 2);
	if (Halves != 2) return false;
	StepWorld(World);
	StepWorld(World);
	TArray<UGeometryCollectionComponent*> Comps;
	Actor->GetComponents<UGeometryCollectionComponent>(Comps);
	double Sum = 0.0;
	for (int32 Index = 0; Index < Comps.Num(); ++Index)
	{
		Sum += FractureGCMeasureVolume(Comps[Index]->GetRestCollection());
		// Разрез геометрический: без ApplyExternalStrain/CrumbleCluster корень не сломан.
		TestFalse(TEXT("half not strain-broken"), Comps[Index]->IsRootBroken());
	}
	TestTrue(TEXT("volume conserved without threshold"), FMath::Abs(Sum - SourceVolume) <= 0.01 * SourceVolume);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFractureGCImmediateReserveReleaseTest, "Game.Materials.ImmediateReserveRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFractureGCImmediateReserveReleaseTest::RunTest(const FString& Parameters)
{
	using namespace FractureGCTest;
	// ДОЛГ фазы A: immediate-каст освобождает резерв ДО fracture-commit;
	// FinishRoomPayment идемпотентен (повтор не дебитует дважды). Production-порядок:
	// DispatchRoomCast синхронно финиширует immediate (RuneCasterComponent.cpp:362-371),
	// certified fracture-commit отложен до шага комнаты; здесь release проверяется
	// публично (hold=0, повторный каст проходит), а fracture-commit гранита идёт
	// ПОСЛЕ release без живого резерва. Admission+commit целиком покрыт
	// Game.Runes.Physics.Room.RuntimeCategories (practice ровно один раз после commit).
	FractureGCD6PaymentFixture F;
	if (!TestTrue(TEXT("payment fixture"), F.Initialize())) return false;
	FRune Rune;
	Rune.Id = ERuneId::Fehu;
	Rune.Magnitude = 1.f;
	F.Loadout->DebugSetPendingChainForTesting({ Rune });
	F.Payer->DebugSetStateForTesting(20.f, 0.f);
	const float Practice0 = F.Payer->GetPractice();
	TestTrue(TEXT("immediate cast accepted"), F.Caster->CastAtCursor());
	TestEqual(TEXT("practice once"), F.Payer->GetPractice(), Practice0 + RuneTuning::Resonance_PracticePerCast);
	TestEqual(TEXT("paid chain cleared"), F.Loadout->GetPendingChain().Num(), 0);
	// Резерв освобождён: hold=0 -> available совпадает с raw channel.
	TestEqual(TEXT("escrow released after immediate"), F.Payer->GetAvailableChannel(), F.Payer->GetCurrentChannel());
	// Повторный immediate-каст проходит: RoomReservationId сброшен (иначе
	// BeginRoomReservation отказал бы), финиш не задваивает practice.
	F.Loadout->DebugSetPendingChainForTesting({ Rune });
	TestTrue(TEXT("second immediate cast accepted"), F.Caster->CastAtCursor());
	TestEqual(TEXT("practice twice total"), F.Payer->GetPractice(), Practice0 + 2.f * RuneTuning::Resonance_PracticePerCast);
	TestEqual(TEXT("escrow released again"), F.Payer->GetAvailableChannel(), F.Payer->GetCurrentChannel());
	// Fracture-commit ПОСЛЕ release: legacy-разрез гранита проходит без живого
	// резерва, дебитует создание ровно один раз и публикует двух детей.
	const double FractureJ0 = F.Room->Ledger.FractureJ;
	const int32 Items0 = F.Room->Items.Num();
	const double Cost = F.Stone->FractureCost();
	double Budget = 1.e6;
	TestTrue(TEXT("fracture commit after release"), F.Stone->Fracture(Budget));
	TestTrue(TEXT("fracture debit once"), FMath::Abs((F.Room->Ledger.FractureJ - FractureJ0) - Cost) < 1.e-9);
	TestEqual(TEXT("two children published"), F.Room->Items.Num() - Items0, 2);
	TestEqual(TEXT("budget minus cost"), Budget, 1.e6 - Cost);
	TestFalse(TEXT("parent retired"), F.Stone->bActive);
	TestEqual(TEXT("no extra practice on fracture commit"), F.Payer->GetPractice(), Practice0 + 2.f * RuneTuning::Resonance_PracticePerCast);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
