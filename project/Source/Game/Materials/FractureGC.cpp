#include "FractureGC.h"
#include "AM/Convergence/ConservativeTransfer.h"

#include "Runes/RunePhysicsTypes.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/GeometryCollectionSimulationTypes.h"
#include "GeometryCollection/GeometryCollectionSimulationCoreTypes.h"
#include "GeometryCollection/Facades/CollectionConnectionGraphFacade.h"
#include "PhysicsProxy/GeometryCollectionPhysicsProxy.h"
#include "Chaos/ErrorReporter.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"
#include "Physics/EMNetworkSubsystem.h"
#include "FractureEngineFracturing.h"
#include "FractureEngineSelection.h"
#include "FractureEngineClustering.h"
#include "GeometryCollection/GeometryCollectionConvexUtility.h"
#include "GeometryCollection/GeometryCollectionClusteringUtility.h"
#include "GeometryCollection/Facades/CollectionHierarchyFacade.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Materials/MaterialInterface.h"
#include "Runes/RunePhysicsComponent.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Components/StaticMeshComponent.h"
#include "UObject/StrongObjectPtr.h"
#include "TimerManager.h"

float FractureGC::FractureGCTemperatureRatio(const FMaterialProfile& Profile, float TemperatureK)
{
	return Profile.MeltingPoint_K > SMALL_NUMBER
		? FMath::Clamp(TemperatureK / Profile.MeltingPoint_K, 0.f, 1.f)
		: 0.f;
}

float FractureGC::FractureGCEffectiveThreshold(const FMaterialProfile& Profile, float TemperatureK)
{
	const float Base = FMath::Max(Profile.FractureThreshold, 0.f);
	const float Ratio = FractureGCTemperatureRatio(Profile, TemperatureK);
	switch (Profile.BrittlenessResponse)
	{
	case EBrittlenessResponse::IncreasesWhenHeated:
		return Base * (1.f - 0.5f * Ratio);
	case EBrittlenessResponse::DecreasesWhenHeated:
		return Base * (1.f + 0.5f * Ratio);
	default:
		return Base;
	}
}

bool FractureGC::FractureGCShouldFracture(bool bCastFractured, float ThermalShockLoad,
	const FMaterialProfile& Profile, float TemperatureK)
{
	return bCastFractured
		&& ThermalShockLoad > FractureGCEffectiveThreshold(Profile, TemperatureK) + KINDA_SMALL_NUMBER;
}

bool FractureGC::FractureGCShouldFracture(const FRuneEffectPackage& Package,
	const FMaterialProfile& Profile, float TemperatureK)
{
	return FractureGCShouldFracture(Package.bFractured, Package.ThermalShock, Profile, TemperatureK);
}

void FractureGC::FractureGCEnsureBreakableCollection(UGeometryCollection* RestCollection)
{
	if (!RestCollection)
	{
		return;
	}
	const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Shared = RestCollection->GetGeometryCollection();
	if (!Shared.IsValid())
	{
		return;
	}
	FGeometryCollection* Collection = Shared.Get();

	// 0) D-fix3 (RESEARCH solver-path): тип коллизии листов. Дефолт ассета —
	// Chaos_Implicit_Convex (GeometryCollectionObject.cpp:186), а CreateImplicitGeometry
	// для Convex строит implicit ТОЛЬКО при наличии ConvexHullAttribute +
	// TransformToConvexIndices (GeometryCollectionPhysicsProxy.cpp:5239-5254).
	// AppendStaticMesh их не создаёт → leaf Implicits=null → EffectiveParticles=false
	// (CalculateEffectiveParticles :3207) → leaf particles не создаются (:1170) →
	// facade-рёбра не грузятся (:1714-1725) → cluster union=0 → broken=0 (GCFRAG run-215412).
	// Box строится из bounding box без convex-атрибутов (:5219-5226) — минимальный шаг,
	// создающий leaf particles. Идемпотентно; cooked-ассет с ConvexHull не трогаем.
	for (FGeometryCollectionSizeSpecificData& SizeData : RestCollection->SizeSpecificData)
	{
		for (FGeometryCollectionCollisionTypeData& Shape : SizeData.CollisionShapes)
		{
			if (Shape.ImplicitType == EImplicitTypeEnum::Chaos_Implicit_Convex
				&& !Collection->HasAttribute(FGeometryCollection::ConvexHullAttribute, FGeometryCollection::ConvexGroup))
			{
				Shape.ImplicitType = EImplicitTypeEnum::Chaos_Implicit_Box;
			}
		}
	}

	// 1) Simulation-атрибуты (Mass/Implicits/Simplicials/SimulatableParticles/Level).
	// Тот же cook-шаг, что редактор делает в EnsureSimulationDataIsCooked
	// (GeometryCollectionObject.cpp:2088-2094). Без него листья не опознаются как
	// симулируемые (InitializeDynamicCollection, GeometryCollectionPhysicsProxy.cpp:1102),
	// кластер-частица не строится и transient-коллекция падает на HasAttribute при proxy init.
	if (FGeometryCollectionPhysicsProxy::NeedToInitializeSharedCollisionStructures(*Collection))
	{
		FSharedSimulationParameters SharedParams;
		RestCollection->GetSharedSimulationParams(SharedParams);
		Chaos::FErrorReporter ErrorReporter(RestCollection->GetName());
		BuildSimulationData(ErrorReporter, *Collection, SharedParams);
	}

	// 2) Явные рёбра ConnectionGraph между кусками одного родителя (звезда).
	// InitializeBodiesPT загружает их напрямую в ConnectivityEdges частиц
	// (GeometryCollectionPhysicsProxy.cpp:1691-1730), минуя генерацию по близости
	// (GenerateConnectionGraph, PBDRigidClustering.cpp:2131/2178): cluster union
	// создаётся, кластер ломаем strain/crumble. Пустая схема = 0 рёбер = не ломается
	// (замер run-20261122-203209). Готовые валидные связи cooked-ассета не трогаем.
	GeometryCollection::Facades::FCollectionConnectionGraphFacade ConnectionFacade(*Collection);
	if (!ConnectionFacade.IsValid())
	{
		ConnectionFacade.DefineSchema();
	}
	else if (!ConnectionFacade.HasValidConnections())
	{
		ConnectionFacade.ResetConnections();
	}
	if (ConnectionFacade.NumConnections() == 0)
	{
		const int32 NumTransforms = Collection->Parent.Num();
		for (int32 ParentIndex = 0; ParentIndex < NumTransforms; ++ParentIndex)
		{
			const TSet<int32>& Children = Collection->Children[ParentIndex];
			if (Children.Num() < 2)
			{
				continue;
			}
			int32 FirstChild = INDEX_NONE;
			for (int32 ChildIndex : Children)
			{
				if (FirstChild == INDEX_NONE)
				{
					FirstChild = ChildIndex;
					continue;
				}
				ConnectionFacade.Connect(FirstChild, ChildIndex);
			}
		}
	}

	// 3) D-fix2: классификация симуляции. Кластерный корень строится только если
	// листья опознаны как симулируемые rigid (CreateNonClusteredParticles,
	// GeometryCollectionPhysicsProxy.cpp:1170: EffectiveParticles &&
	// SimulatableParticles && !IsClustered). Замер run-20261122-203209: root-handle
	// существует, но GetChildrenMap()=0 — leaf-handles не созданы, корень стал
	// одиночным rigid (BuildNonClusters_Internal при RigidChildren.Num()==0,
	// GeometryCollectionPhysicsProxy.cpp:1601-1608) — ломать нечего, IsRootBroken=0.
	// Cook может оставить SimulatableParticles=false (IdentifySimulatableElements,
	// GeometryCollectionPhysicsProxy.cpp:6077-6089). Явно утверждаем классификацию:
	// лист с геометрией = Rigid + simulatable, родитель с детьми = Clustered.
	// Идемпотентно: корректная классификация не меняется.
	{
		const int32 NumTransforms = Collection->Parent.Num();
		TManagedArray<bool>* Simulatable = Collection->FindAttribute<bool>(
			FGeometryCollection::SimulatableParticlesAttribute, FTransformCollection::TransformGroup);
		for (int32 Index = 0; Index < NumTransforms; ++Index)
		{
			if (Collection->Children[Index].Num() > 0)
			{
				Collection->SimulationType[Index] = FGeometryCollection::FST_Clustered;
			}
			else if (Collection->TransformToGeometryIndex[Index] != INDEX_NONE)
			{
				Collection->SimulationType[Index] = FGeometryCollection::FST_Rigid;
				if (Simulatable && Simulatable->IsValidIndex(Index))
				{
					(*Simulatable)[Index] = true;
				}
			}
		}
	}
}

int32 FractureGC::FractureGCSpawnFragments(AActor* Target, UGeometryCollection* RestCollection,
	int32 RequestedFragments)
{
	if (!Target || !RestCollection || RequestedFragments <= 0)
	{
		return 0;
	}

	// D-fix: коллекция должна быть ломаемой (simulation-атрибуты + рёбра ConnectionGraph).
	FractureGCEnsureBreakableCollection(RestCollection);

	// D-fix: per-piece порог разрушения. Массив индексируется уровнем иерархии
	// (ComputeUserDefinedDamageThreshold_Internal, GeometryCollectionPhysicsProxy.cpp:1946);
	// размер = глубина дерева + 1, последний элемент — fallback для более глубоких уровней.
	TArray<float> Thresholds;
	{
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = RestCollection->GetGeometryCollection();
		int32 MaxDepth = 0;
		if (Coll.IsValid())
		{
			const FGeometryCollection* Collection = Coll.Get();
			const int32 NumTransforms = Collection->Parent.Num();
			for (int32 Index = 0; Index < NumTransforms; ++Index)
			{
				int32 Depth = 0;
				int32 Cursor = Collection->Parent[Index];
				while (Cursor != INDEX_NONE && Depth < 64)
				{
					++Depth;
					Cursor = Collection->Parent[Cursor];
				}
				MaxDepth = FMath::Max(MaxDepth, Depth);
			}
		}
		Thresholds.Init(FractureGCFragmentDamageThreshold, MaxDepth + 1);
	}

	// Cap накопительный на объект: уже висящие обломки занимают место.
	TArray<UGeometryCollectionComponent*> Existing;
	Target->GetComponents<UGeometryCollectionComponent>(Existing);
	const int32 Room = FMath::Max(0, MaxFragmentsPerObject - Existing.Num());
	const int32 ToSpawn = FMath::Min(RequestedFragments, Room);

	int32 Spawned = 0;
	for (int32 Index = 0; Index < ToSpawn; ++Index)
	{
		UGeometryCollectionComponent* Fragment = NewObject<UGeometryCollectionComponent>(Target);
		if (!Fragment)
		{
			break;
		}
		Fragment->SetRestCollection(RestCollection);
		// D-fix: конфигурация разрушения ПОСЛЕ SetRestCollection — ApplyAssetDefaults
		// (GeometryCollectionComponent.cpp:5126) перезаписывает DamageModel/DamageThreshold
		// дефолтами ассета. EnableClustering + UserDefined + per-piece порог — обязательны,
		// но недостаточны без шага связности выше (замеры run-20261122-162225/162559).
		Fragment->EnableClustering = true;
		Fragment->SetDamageModel(EDamageModelTypeEnum::Chaos_Damage_Model_UserDefined_Damage_Threshold);
		Fragment->SetDamageThreshold(Thresholds);
		Fragment->SetupAttachment(Target->GetRootComponent());
		Fragment->RegisterComponent();
		++Spawned;
	}
	return Spawned;
}

// D6: лист видим, если хотя бы одна его грань Visible. PlaneCutter скрывает
// исходную геометрию replaced-куска (GeometryMeshConversion.cpp:2934-2950),
// поэтому скрытые листья не должны попадать ни в объём, ни в половины.
static bool FractureGCGeometryVisible(const FGeometryCollection& Collection, int32 GeometryIndex)
{
	const int32 FaceStart = Collection.FaceStart[GeometryIndex];
	const int32 FaceEnd = FaceStart + Collection.FaceCount[GeometryIndex];
	for (int32 Face = FaceStart; Face < FaceEnd; ++Face)
	{
		if (Collection.Visible[Face])
		{
			return true;
		}
	}
	return false;
}

// D6: объём замкнутого листа (см^3) и взвешенный центроид (знак скорректирован,
// делить на OutVolumeCm3). Signed tetrahedra от начала координат: сумма по граням
// замкнутой поверхности = объём (идиом RuneHybridPlaneCut.Test.cpp:8-18).
// Вершины берутся в пространстве коллекции: Transform листа × Vertex.
static void FractureGCGeometryVolumeCentroid(const FGeometryCollection& Collection, int32 GeometryIndex,
	double& OutVolumeCm3, FVector& OutWeightedCentroid)
{
	OutVolumeCm3 = 0.0;
	OutWeightedCentroid = FVector::ZeroVector;
	const int32 TransformIndex = Collection.TransformIndex[GeometryIndex];
	const FTransform3f& Transform = Collection.Transform[TransformIndex];
	const int32 FaceStart = Collection.FaceStart[GeometryIndex];
	const int32 FaceEnd = FaceStart + Collection.FaceCount[GeometryIndex];
	double SignedVolume = 0.0;
	FVector Weighted = FVector::ZeroVector;
	for (int32 Face = FaceStart; Face < FaceEnd; ++Face)
	{
		if (!Collection.Visible[Face])
		{
			continue;
		}
		const FIntVector& Tri = Collection.Indices[Face];
		const FVector A(Transform.TransformPosition(Collection.Vertex[Tri.X]));
		const FVector B(Transform.TransformPosition(Collection.Vertex[Tri.Y]));
		const FVector C(Transform.TransformPosition(Collection.Vertex[Tri.Z]));
		const double Tetra = FVector::DotProduct(A, FVector::CrossProduct(B, C)) / 6.0;
		SignedVolume += Tetra;
		Weighted += Tetra * (A + B + C) / 4.0;
	}
	const double Sign = SignedVolume >= 0.0 ? 1.0 : -1.0;
	OutVolumeCm3 = FMath::Abs(SignedVolume);
	OutWeightedCentroid = Sign * Weighted;
}

float FractureGC::FractureGCCollectionVolume(const UGeometryCollection* RestCollection)
{
	if (!RestCollection)
	{
		return 0.f;
	}
	const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Shared = RestCollection->GetGeometryCollection();
	if (!Shared.IsValid())
	{
		return 0.f;
	}
	const FGeometryCollection* Collection = Shared.Get();
	double Total = 0.0;
	const int32 NumGeometry = Collection->FaceStart.Num();
	for (int32 GeometryIndex = 0; GeometryIndex < NumGeometry; ++GeometryIndex)
	{
		double Volume = 0.0;
		FVector Weighted = FVector::ZeroVector;
		FractureGCGeometryVolumeCentroid(*Collection, GeometryIndex, Volume, Weighted);
		Total += Volume;
	}
	return static_cast<float>(Total);
}

int32 FractureGC::FractureGCPlanarCut(AActor* Target, UGeometryCollection* RestCollection,
	const FVector& HitPoint, const FVector& AimDirection, FFractureGCPlanarCutResult* OutResult)
{
	if (OutResult)
	{
		*OutResult = FFractureGCPlanarCutResult();
	}
	if (!Target || !RestCollection || !Target->GetRootComponent())
	{
		return 0;
	}
	const FVector Aim = AimDirection.GetSafeNormal();
	if (Aim.IsNearlyZero())
	{
		return 0;
	}
	const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Source = RestCollection->GetGeometryCollection();
	if (!Source.IsValid())
	{
		return 0;
	}
	const float SourceVolume = FractureGCCollectionVolume(RestCollection);
	if (SourceVolume <= KINDA_SMALL_NUMBER)
	{
		return 0;
	}

	// Cap накопительный: две половины занимают два места (идиом SpawnFragments).
	TArray<UGeometryCollectionComponent*> Existing;
	Target->GetComponents<UGeometryCollectionComponent>(Existing);
	if (MaxFragmentsPerObject - Existing.Num() < 2)
	{
		return 0;
	}

	// Мир → локальное пространство коллекции: GC-компоненты крепятся к root без
	// относительного смещения (SpawnFragments), поэтому трансформ актёра = трансформ
	// компонента. Плоскость строится в локальных координатах.
	const FTransform ActorToWorld = Target->GetActorTransform();
	const FVector LocalHit = ActorToWorld.InverseTransformPosition(HitPoint);
	const FVector LocalAim = ActorToWorld.InverseTransformVectorNoScale(Aim).GetSafeNormal();
	if (LocalAim.IsNearlyZero())
	{
		return 0;
	}

	// Режем КОПИЮ: исходный ассет (общий для объекта) не меняется.
	TUniquePtr<FGeometryCollection> Cut(Source->NewCopy<FGeometryCollection>());
	if (!Cut.IsValid())
	{
		return 0;
	}
	FDataflowTransformSelection Selection;
	// D6-fix (run-20261123-004608): GetRootBones пишет биты через SetSelected(Idx)
	// без resize маски (FractureEngineSelection.cpp:67 -> DataflowSelection.h:40 ->
	// BitArray.h:1481 check(Index<NumBits)); дефолтная маска пуста (NumBits=0) ->
	// fatal assert на первом корне. Сайзим по Transform-группе ДО GetRootBones —
	// идиом движка InitializeFromCollection (GeometryCollectionFracturingNodes.cpp:670).
	Selection.InitializeFromCollection(*Cut, false);
	FFractureEngineSelection::GetRootBones(*Cut, Selection);
	const FBox Bounds = Cut->GetBoundingBox().GetBox();
	// PlaneCutter: нормаль плоскости = Z-ось трансформa, точка = его location
	// (FractureEngineFracturing.cpp:531-534). MakeFromZ ставит Z вдоль прицела.
	// NumPlanes=0 — случайных плоскостей нет, ровно одна явная → две половины.
	TArray<FTransform> PlaneTransforms;
	PlaneTransforms.Emplace(FRotationMatrix::MakeFromZ(LocalAim).Rotator(), LocalHit);
	const int32 CutIndex = FFractureEngineFracturing::PlaneCutter(*Cut, Selection, Bounds,
		FTransform::Identity, /*NumPlanes*/0, /*RandomSeed*/0, /*ChanceToFracture*/1.f,
		FIslandSplitSettings(), /*Grout*/0.f, /*Amplitude*/0.f, /*Frequency*/0.f,
		/*Persistence*/0.f, /*Lacunarity*/0.f, /*OctaveNumber*/0, /*PointSpacing*/0.f,
		/*bAddSamplesForCollision*/false, /*CollisionSampleSpacing*/0.f, PlaneTransforms);
	if (CutIndex == INDEX_NONE)
	{
		return 0;
	}

	// Видимые листья группируем по стороне плоскости (знак проекции центроида).
	TArray<int32> SideGeometry[2];
	const int32 NumGeometry = Cut->FaceStart.Num();
	for (int32 GeometryIndex = 0; GeometryIndex < NumGeometry; ++GeometryIndex)
	{
		if (!FractureGCGeometryVisible(*Cut, GeometryIndex))
		{
			continue;
		}
		double Volume = 0.0;
		FVector Weighted = FVector::ZeroVector;
		FractureGCGeometryVolumeCentroid(*Cut, GeometryIndex, Volume, Weighted);
		if (Volume <= 0.0)
		{
			continue;
		}
		const FVector Centroid = Weighted / Volume;
		const double Side = FVector::DotProduct(Centroid - LocalHit, LocalAim);
		SideGeometry[Side >= 0.0 ? 1 : 0].Add(GeometryIndex);
	}
	if (SideGeometry[0].Num() == 0 || SideGeometry[1].Num() == 0)
	{
		return 0;
	}

	// Наследованное состояние исходного тела (публичные getter'ы, чужие зоны не правим).
	float BodyTemperatureK = RunePhysicsTuning::DefaultAmbientTemperatureK;
	EMaterialPhase BodyPhase = EMaterialPhase::Solid;
	float BodyCharge = 0.f;
	const UMaterialStateComponent* State = Target->FindComponentByClass<UMaterialStateComponent>();
	if (State)
	{
		BodyTemperatureK = State->Profile.Temperature_K;
		BodyPhase = State->GetPhase();
	}
	const URunePhysicsComponent* Physics = Target->FindComponentByClass<URunePhysicsComponent>();
	if (Physics)
	{
		BodyCharge = Physics->GetStoredCharge();
		if (!State)
		{
			BodyTemperatureK = Physics->GetTemperature();
		}
	}

	// Каждая половина — отдельный ассет из сырых вершин/граней своей стороны
	// (NewGeometryCollection: один трансформ Identity, вершины как есть).
	UGeometryCollection* HalfAssets[2] = { nullptr, nullptr };
	float HalfVolumes[2] = { 0.f, 0.f };
	FVector HalfCentroids[2] = { FVector::ZeroVector, FVector::ZeroVector };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		TArray<float> Verts;
		TArray<int32> Indices;
		double SideVolume = 0.0;
		FVector SideWeighted = FVector::ZeroVector;
		for (int32 GeometryIndex : SideGeometry[Side])
		{
			const int32 VertexStart = Cut->VertexStart[GeometryIndex];
			const int32 VertexCount = Cut->VertexCount[GeometryIndex];
			const FTransform3f& Transform = Cut->Transform[Cut->TransformIndex[GeometryIndex]];
			const int32 Base = Verts.Num() / 3;
			for (int32 Vertex = 0; Vertex < VertexCount; ++Vertex)
			{
				const FVector Position(Transform.TransformPosition(Cut->Vertex[VertexStart + Vertex]));
				Verts.Add(Position.X);
				Verts.Add(Position.Y);
				Verts.Add(Position.Z);
			}
			const int32 FaceStart = Cut->FaceStart[GeometryIndex];
			const int32 FaceEnd = FaceStart + Cut->FaceCount[GeometryIndex];
			for (int32 Face = FaceStart; Face < FaceEnd; ++Face)
			{
				if (!Cut->Visible[Face])
				{
					continue;
				}
				const FIntVector& Tri = Cut->Indices[Face];
				Indices.Add(Base + Tri.X - VertexStart);
				Indices.Add(Base + Tri.Y - VertexStart);
				Indices.Add(Base + Tri.Z - VertexStart);
			}
			double Volume = 0.0;
			FVector Weighted = FVector::ZeroVector;
			FractureGCGeometryVolumeCentroid(*Cut, GeometryIndex, Volume, Weighted);
			SideVolume += Volume;
			SideWeighted += Weighted;
		}
		if (Indices.Num() == 0 || SideVolume <= 0.0)
		{
			return 0;
		}
		// ReverseVertexOrder=false: сохраняем winding исходных граней как есть.
		FGeometryCollection* HalfRaw = FGeometryCollection::NewGeometryCollection(Verts, Indices, false);
		if (!HalfRaw)
		{
			return 0;
		}
		UGeometryCollection* HalfAsset = NewObject<UGeometryCollection>(Target, NAME_None, RF_Transient);
		HalfAsset->SetGeometryCollection(TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe>(HalfRaw));
		HalfAsset->InitializeMaterials(false);
		// Production-путь ломаемости (cook + Convex→Box + классификация) — тот же,
		// что у обломков SpawnFragments. Terrain не трогает.
		FractureGCEnsureBreakableCollection(HalfAsset);
		HalfAssets[Side] = HalfAsset;
		HalfVolumes[Side] = static_cast<float>(SideVolume);
		HalfCentroids[Side] = SideWeighted / SideVolume;
	}

	float Shares[2];
	if (!TerraTransfer::SplitCharge(BodyCharge, HalfVolumes[0], HalfVolumes[1], Shares[0], Shares[1])) return 0;
	UGeometryCollectionComponent* Created[2] = {};
	int32 Spawned = 0;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		UGeometryCollectionComponent* Half = NewObject<UGeometryCollectionComponent>(Target);
		if (!Half)
		{
			break;
		}
		Half->SetRestCollection(HalfAssets[Side]);
		// Конфигурация ПОСЛЕ SetRestCollection (ApplyAssetDefaults перезаписывает).
		Half->EnableClustering = true;
		Half->SetDamageModel(EDamageModelTypeEnum::Chaos_Damage_Model_UserDefined_Damage_Threshold);
		TArray<float> Thresholds;
		Thresholds.Init(FractureGCFragmentDamageThreshold, 1);
		Half->SetDamageThreshold(Thresholds);
		Half->SetupAttachment(Target->GetRootComponent());
		Created[Side] = Half;
		Half->RegisterComponent();
		if (!Half->IsRegistered()) break;
		++Spawned;
		if (OutResult)
		{
			FFractureGCHalfState HalfState;
			HalfState.Component = Half;
			HalfState.TemperatureK = BodyTemperatureK;
			HalfState.Phase = BodyPhase;
			HalfState.Charge = Shares[Side];
			HalfState.VolumeCm3 = HalfVolumes[Side];
			HalfState.Centroid = HalfCentroids[Side];
			OutResult->Halves.Add(HalfState);
		}
	}
	if (Spawned != 2)
	{
		for (auto* Part : Created) if (Part) Part->DestroyComponent();
		if (OutResult) OutResult->Halves.Reset();
		return 0;
	}
	if (OutResult)
	{
		OutResult->PlanePoint = HitPoint;
		OutResult->PlaneNormal = Aim;
		OutResult->SourceVolumeCm3 = SourceVolume;
		OutResult->HalvesVolumeCm3 = HalfVolumes[0] + HalfVolumes[1];
	}
	return Spawned;
}

// ============================================================================
// Variant 2 (owner-approved): RUNTIME GC fracture with code-built clustering.
// RuneGc* prefixes keep these helpers unique inside the unity blob. The box-path
// above stays as fallback/D6. All builders used here are RUNTIME CHAOS_API /
// FractureEngine (NOT editor-only): NewGeometryCollection, PlaneCutter,
// AutoCluster, GenerateLevelAttribute, CreateNonOverlappingConvexHullData.
// ============================================================================

// Signed volume of a raw closed triangle soup; outward winding => positive.
// Used to auto-correct winding of extracted render buffers (source convention
// independent). Bounds-guarded; degenerate input yields 0.
static double RuneGcRawSignedVolume(const TArray<float>& Verts, const TArray<int32>& Indices)
{
	const int32 NumVerts = Verts.Num() / 3;
	const int32 NumTris = Indices.Num() / 3;
	double Signed = 0.0;
	for (int32 Tri = 0; Tri < NumTris; ++Tri)
	{
		const int32 I0 = Indices[3 * Tri];
		const int32 I1 = Indices[3 * Tri + 1];
		const int32 I2 = Indices[3 * Tri + 2];
		if (I0 < 0 || I1 < 0 || I2 < 0 || I0 >= NumVerts || I1 >= NumVerts || I2 >= NumVerts)
		{
			return 0.0;
		}
		const FVector A(Verts[3 * I0], Verts[3 * I0 + 1], Verts[3 * I0 + 2]);
		const FVector B(Verts[3 * I1], Verts[3 * I1 + 1], Verts[3 * I1 + 2]);
		const FVector C(Verts[3 * I2], Verts[3 * I2 + 1], Verts[3 * I2 + 2]);
		Signed += FVector::DotProduct(A, FVector::CrossProduct(B, C)) / 6.0;
	}
	return Signed;
}

// Simulation classification: parent with children = Clustered, leaf with
// geometry = Rigid (+ simulatable). Idempotent. Run BEFORE convex hull compute
// (ComputeLeafHulls selects FST_Rigid leaves) and again inside EnsureBreakable.
static void RuneGcClassifySimulation(FGeometryCollection& Collection)
{
	const int32 NumTransforms = Collection.Parent.Num();
	TManagedArray<bool>* Simulatable = Collection.FindAttribute<bool>(
		FGeometryCollection::SimulatableParticlesAttribute, FTransformCollection::TransformGroup);
	for (int32 Index = 0; Index < NumTransforms; ++Index)
	{
		if (Collection.Children[Index].Num() > 0)
		{
			Collection.SimulationType[Index] = FGeometryCollection::FST_Clustered;
		}
		else if (Collection.TransformToGeometryIndex[Index] != INDEX_NONE)
		{
			Collection.SimulationType[Index] = FGeometryCollection::FST_Rigid;
			if (Simulatable && Simulatable->IsValidIndex(Index))
			{
				(*Simulatable)[Index] = true;
			}
		}
	}
}

// Per-level damage threshold array (depth + 1), same recipe as SpawnFragments.
static TArray<float> RuneGcDamageThresholds(const UGeometryCollection* Asset)
{
	int32 MaxDepth = 0;
	const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = Asset ? Asset->GetGeometryCollection() : nullptr;
	if (Coll.IsValid())
	{
		const FGeometryCollection* Collection = Coll.Get();
		const int32 NumTransforms = Collection->Parent.Num();
		for (int32 Index = 0; Index < NumTransforms; ++Index)
		{
			int32 Depth = 0;
			int32 Cursor = Collection->Parent[Index];
			while (Cursor != INDEX_NONE && Depth < 64)
			{
				++Depth;
				Cursor = Collection->Parent[Cursor];
			}
			MaxDepth = FMath::Max(MaxDepth, Depth);
		}
	}
	TArray<float> Thresholds;
	Thresholds.Init(FractureGC::FractureGCFragmentDamageThreshold, MaxDepth + 1);
	return Thresholds;
}

// Component breakability config AFTER SetRestCollection (ApplyAssetDefaults
// overwrites DamageModel/threshold). Mirrors the proven SpawnFragments recipe.
static void RuneGcConfigureComponent(UGeometryCollectionComponent* Comp,
	UGeometryCollection* Asset, AActor* AttachTo)
{
	Comp->SetRestCollection(Asset);
	Comp->EnableClustering = true;
	// Solver cluster unions (ClusterUnionManager) are created ONLY when
	// ClusterGroupIndex>0: CreateClusterParticle queues an explicit-index union op
	// (PBDRigidClustering.cpp:315-327) flushed by UnionClusterGroups each solver
	// frame (PBDRigidsSolver.cpp:545). Default 0 leaves GetAllClusterUnions() empty
	// even though classic clustering breaks fine (run-20261124-154316). Unique
	// index per component: a shared index would union separate props into one
	// cluster ("Geometry Collections using the same index simulate as one single
	// cluster", GeometryCollectionComponent.h:1004). Game-thread only. Crumble of
	// a GC inside a union is engine-supported (BreakClustersByProxy).
	static int32 RuneGcNextClusterGroupIndex = 1;
	Comp->ClusterGroupIndex = RuneGcNextClusterGroupIndex++;
	Comp->SetDamageModel(EDamageModelTypeEnum::Chaos_Damage_Model_UserDefined_Damage_Threshold);
	Comp->SetDamageThreshold(RuneGcDamageThresholds(Asset));
	Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	// Collision events must be armed BEFORE the proxy registers: the GC
	// SetNotifyRigidBodyCollision override only re-registers dispatcher interest,
	// it never re-runs RegisterChaosEvents/SetGenerateCollisionData, so a hook
	// bound after creation receives no hits (RED PIE carrier).
	Comp->bNotifyCollisions = true;
	Comp->SetCollisionObjectType(ECC_PhysicsBody);
	Comp->SetCollisionResponseToAllChannels(ECR_Block);
	Comp->SetSimulatePhysics(true);
	if (AttachTo && AttachTo->GetRootComponent())
	{
		Comp->SetupAttachment(AttachTo->GetRootComponent());
	}
	Comp->RegisterComponent();
}

UGeometryCollection* FractureGC::RuneGcBuildClusteredCollection(UObject* Outer,
	const TArray<float>& Verts, const TArray<int32>& Indices,
	const TArray<FTransform>& CutPlanes, int32 ClusterCount)
{
	if (!Outer || Verts.Num() < 9 || Indices.Num() < 3 || CutPlanes.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("RuneGcBuild: invalid input outer=%d verts=%d indices=%d planes=%d"),
			Outer ? 1 : 0, Verts.Num(), Indices.Num(), CutPlanes.Num());
		return nullptr;
	}
	// Outward winding guaranteed regardless of source convention.
	const bool bReverse = RuneGcRawSignedVolume(Verts, Indices) < 0.0;
	FGeometryCollection* Raw = FGeometryCollection::NewGeometryCollection(Verts, Indices, bReverse);
	if (!Raw)
	{
		UE_LOG(LogTemp, Warning, TEXT("RuneGcBuild: NewGeometryCollection returned null"));
		return nullptr;
	}
	TUniquePtr<FGeometryCollection> Collection(Raw);

	// Raw NewGeometryCollection/Init (GeometryCollection.cpp:1669) builds all mesh
	// attributes (mesh facade, geometry group, UV0, sections) but leaves the
	// transform at AddElements defaults: Parent[0]=0 AND SimulationType[0]=FST_None.
	// AppendStaticMesh's AppendMeshDescription sets BOTH hierarchy attributes
	// (GeometryCollectionEngineConversion.cpp:355-356): Parent=Invalid + FST_Rigid.
	// FST_Rigid is the load-bearing one: PlaneCutter's ConvertToLeafSelection ->
	// SelectLeavesHelper (FractureEngineFracturing.cpp:172) DESELECTS any transform
	// whose SimulationType != FST_Rigid, so an FST_None source yields an EMPTY
	// selection -> CutWithMultiplePlanes cuts nothing -> INDEX_NONE. Parent alone
	// does not help (verified: Parent-only fix still INDEX_NONE). Replicating these
	// two attributes is the full AppendStaticMesh delta the cut needs; cooked-safe
	// (runtime attribute writes, no WITH_EDITORONLY_DATA). The cut itself tags the
	// source Clustered and the new pieces Rigid (GeometryMeshConversion.cpp:3445-3448).
	if (Collection->Parent.Num() > 0)
	{
		Collection->Parent[0] = FGeometryCollection::Invalid;
		Collection->SimulationType[0] = FGeometryCollection::FST_Rigid;
	}

	// 1) Fracture: explicit planes (normal = transform Z, point = location).
	// Selection sized BEFORE GetRootBones (BitArray assert fix, D6).
	FDataflowTransformSelection Selection;
	Selection.InitializeFromCollection(*Collection, false);
	FFractureEngineSelection::GetRootBones(*Collection, Selection);
	const FBox Bounds = Collection->GetBoundingBox().GetBox();
	const int32 CutIndex = FFractureEngineFracturing::PlaneCutter(*Collection, Selection, Bounds,
		FTransform::Identity, /*NumPlanes*/0, /*RandomSeed*/0, /*ChanceToFracture*/1.f,
		FIslandSplitSettings(), /*Grout*/0.f, /*Amplitude*/0.f, /*Frequency*/0.f,
		/*Persistence*/0.f, /*Lacunarity*/0.f, /*OctaveNumber*/0, /*PointSpacing*/0.f,
		/*bAddSamplesForCollision*/false, /*CollisionSampleSpacing*/0.f, CutPlanes);
	if (CutIndex == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("RuneGcBuild: PlaneCutter returned INDEX_NONE (transforms=%d)"),
			Collection->Parent.Num());
		return nullptr;
	}

	// Root = the original transform (now Clustered, geometry hidden by PlaneCutter).
	int32 RootIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Collection->Parent.Num(); ++Index)
	{
		if (Collection->Parent[Index] == INDEX_NONE)
		{
			RootIndex = Index;
			break;
		}
	}
	if (RootIndex == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("RuneGcBuild: no root transform found"));
		return nullptr;
	}

	// 2) Cluster leaves under intermediate nodes (ByNumber). >1 leaves and
	// ClusterCount>1 required, else AutoCluster early-outs (root+leaves is already
	// a valid 2-level breakable hierarchy).
	const int32 NumLeaves = Collection->Children[RootIndex].Num();
	if (ClusterCount > 1 && NumLeaves > 1)
	{
		FFractureEngineClustering::AutoCluster(*Collection, RootIndex,
			EFractureEngineClusterSizeMethod::ByNumber, static_cast<uint32>(ClusterCount),
			/*SiteCountFraction*/0.f, /*SiteSize*/0.f,
			/*bEnforceConnectivity*/false, /*bAvoidIsolated*/false, /*bEnforceSiteParameters*/false);
	}
	Chaos::Facades::FCollectionHierarchyFacade HierarchyFacade(*Collection);
	HierarchyFacade.GenerateLevelAttribute();
	RuneGcClassifySimulation(*Collection);

	// 3) Real convex data: ONE call creates ConvexHullAttribute +
	// TransformToConvexIndices + Volume + Proximity. With these present the cook
	// builds convex leaf Implicits (proxy:5239-5254) -> leaf particles exist ->
	// cluster unions form. This replaces the old Convex->Box workaround.
	FGeometryCollectionConvexUtility::CreateNonOverlappingConvexHullData(Collection.Get());

	// 4) Transient asset + cook (BuildSimulationData) + facade star edges +
	// classification. Convex attribute now present, so EnsureBreakable keeps Convex.
	UGeometryCollection* Asset = NewObject<UGeometryCollection>(Outer, NAME_None, RF_Transient);
	Asset->SetGeometryCollection(TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe>(Collection.Release()));
	Asset->InitializeMaterials(false);
	FractureGCEnsureBreakableCollection(Asset);

	// The engine cook assigns Mass only to simulatable leaves; the cluster root
	// keeps 0, so UGeometryCollectionComponent::GetMass() reads 0 and the impact
	// mass guard refuses every carrier (RED PIE: GC body hit ground, no break).
	// Aggregate leaf mass into the root so GetMass() reports the real total —
	// the impact closing speed (J/m) and the production burst both use it.
	{
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Built = Asset->GetGeometryCollection();
		if (Built.IsValid())
		{
			FGeometryCollection* C = Built.Get();
			if (C->HasAttribute(TEXT("Mass"), FTransformCollection::TransformGroup))
			{
				TManagedArray<float>& Mass = const_cast<TManagedArray<float>&>(C->GetAttribute<float>(TEXT("Mass"), FTransformCollection::TransformGroup));
				float TotalMassKg = 0.f;
				for (int32 Index = 0; Index < C->Parent.Num(); ++Index)
				{
					if (C->Children[Index].Num() == 0 && C->TransformToGeometryIndex[Index] != INDEX_NONE)
					{
						TotalMassKg += Mass[Index];
					}
				}
				// The cook clamped every leaf to MinimumMassClamp: the convex Volume
				// attribute is m^3 while the converted density is kg/cm^3, so
				// DesiredDensity*Volume fell below 0.1 kg and a 1 m^3 stone read
				// 0.4 kg total (impact energy ~1000x too small). Rescale leaf masses
				// to the cook-intended 2500 kg/m^3 density times the REAL source-mesh
				// volume (signed tetrahedra on the extracted arrays, cm^3).
				float SourceVolumeCm3 = 0.f;
				for (int32 Tri = 0; Tri + 2 < Indices.Num(); Tri += 3)
				{
					const int32 I0 = Indices[Tri], I1 = Indices[Tri + 1], I2 = Indices[Tri + 2];
					const FVector A(Verts[3 * I0], Verts[3 * I0 + 1], Verts[3 * I0 + 2]);
					const FVector B(Verts[3 * I1], Verts[3 * I1 + 1], Verts[3 * I1 + 2]);
					const FVector Cv(Verts[3 * I2], Verts[3 * I2 + 1], Verts[3 * I2 + 2]);
					SourceVolumeCm3 += FVector::DotProduct(A, FVector::CrossProduct(B, Cv)) / 6.f;
				}
				const float IntendedTotalKg = 2500.f * FMath::Abs(SourceVolumeCm3) * 1e-6f;
				if (TotalMassKg > SMALL_NUMBER && IntendedTotalKg > SMALL_NUMBER)
				{
					const float MassScale = IntendedTotalKg / TotalMassKg;
					for (int32 Index = 0; Index < C->Parent.Num(); ++Index)
					{
						if (C->Children[Index].Num() == 0 && C->TransformToGeometryIndex[Index] != INDEX_NONE)
						{
							Mass[Index] *= MassScale;
						}
					}
					TotalMassKg = IntendedTotalKg;
				}
				const int32 AggRootIndex = Asset->GetRootIndex();
				if (Mass.IsValidIndex(AggRootIndex)) { Mass[AggRootIndex] = TotalMassKg; }
				UE_LOG(LogTemp, Display, TEXT("RuneGcBuild: rootMassAggregated=%.1fkg leaves=%d"), TotalMassKg, C->Parent.Num());
			}
		}
	}

	// Localization diagnostics (RuneGc prefix, unity-blob safe): prove the convex
	// attributes survived the cook and the classification is clustered-root/rigid-
	// leaves. SimulationType legend: 0=None 1=Rigid 2=Clustered.
	{
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Built = Asset->GetGeometryCollection();
		if (Built.IsValid())
		{
			const FGeometryCollection* C = Built.Get();
			int32 RootSimType = -1; int32 LeafSimType = -1; int32 NumClustered = 0; int32 NumRigid = 0;
			for (int32 Index = 0; Index < C->Parent.Num(); ++Index)
			{
				const int32 SimType = C->SimulationType[Index];
				if (SimType == FGeometryCollection::FST_Clustered) { ++NumClustered; }
				if (SimType == FGeometryCollection::FST_Rigid) { ++NumRigid; }
				if (C->Parent[Index] == INDEX_NONE) { RootSimType = SimType; }
				else if (LeafSimType < 0 && C->Children[Index].Num() == 0 && C->TransformToGeometryIndex[Index] != INDEX_NONE) { LeafSimType = SimType; }
			}
			UE_LOG(LogTemp, Display, TEXT("RuneGcBuild: convexHull=%d transformToConvex=%d rootSimType=%d leafSimType=%d clustered=%d rigid=%d"),
				C->HasAttribute(FGeometryCollection::ConvexHullAttribute, FGeometryCollection::ConvexGroup) ? 1 : 0,
				C->HasAttribute(TEXT("TransformToConvexIndices"), FTransformCollection::TransformGroup) ? 1 : 0,
				RootSimType, LeafSimType, NumClustered, NumRigid);
		}
	}
	return Asset;
}

bool FractureGC::RuneGcExtractMeshArrays(const UStaticMesh* Mesh,
	TArray<float>& OutVerts, TArray<int32>& OutIndices, FString& OutError)
{
	OutVerts.Reset();
	OutIndices.Reset();
	OutError.Empty();
	// Cooked-safe: LOD0 render buffers, NOT AppendStaticMesh/GetMeshDescription
	// (WITH_EDITORONLY_DATA -> no-op in shipping). Same CPU gate as
	// RuneRoomSourceAdapter::Begin: resident buffers + bAllowCPUAccess in cooked.
	const FStaticMeshRenderData* Render = Mesh ? Mesh->GetRenderData() : nullptr;
	const FStaticMeshLODResources* LOD = (Render && !Render->LODResources.IsEmpty()) ? &Render->LODResources[0] : nullptr;
	bool bCPU = LOD && LOD->VertexBuffers.PositionVertexBuffer.GetVertexData() && LOD->IndexBuffer.GetIndexDataSize() > 0;
#if !WITH_EDITOR
	bCPU = bCPU && Mesh->bAllowCPUAccess;
#endif
	if (!bCPU)
	{
		OutError = TEXT("no resident CPU-readable LOD0 render data (cooked assets need bAllowCPUAccess=true)");
		return false;
	}
	const uint32 NumVerts = LOD->VertexBuffers.PositionVertexBuffer.GetNumVertices();
	const uint32 NumIndices = LOD->IndexBuffer.GetNumIndices();
	if (NumVerts == 0 || NumIndices < 3 || NumIndices % 3 != 0)
	{
		OutError = TEXT("degenerate LOD0 render buffers");
		return false;
	}
	OutVerts.Reserve(NumVerts * 3);
	for (uint32 Vertex = 0; Vertex < NumVerts; ++Vertex)
	{
		const FVector3f P = LOD->VertexBuffers.PositionVertexBuffer.VertexPosition(Vertex);
		OutVerts.Add(P.X);
		OutVerts.Add(P.Y);
		OutVerts.Add(P.Z);
	}
	OutIndices.Reserve(NumIndices);
	for (uint32 Index = 0; Index < NumIndices; ++Index)
	{
		OutIndices.Add(static_cast<int32>(LOD->IndexBuffer.GetIndex(Index)));
	}
	return true;
}

// Cache the fractured+clustered collection per source mesh + cut config so we do
// NOT rebuild synchronously per cut per prop. Keyed by mesh path, piece count and
// the local cut planes (aim + hit). Game-thread only. (Async pre-build is a future
// optimization; 32 pieces is single-digit ms.)
static TMap<FString, TStrongObjectPtr<UGeometryCollection>> RuneGcCollectionCache;

static FString RuneGcCacheKey(const UStaticMesh* Mesh, int32 Pieces, const TArray<FTransform>& Planes)
{
	FString Key = FString::Printf(TEXT("%s|%d"), *Mesh->GetPathName(), Pieces);
	for (const FTransform& Plane : Planes)
	{
		const FVector N = Plane.GetUnitAxis(EAxis::Z);
		const FVector P = Plane.GetLocation();
		Key += FString::Printf(TEXT("|%.2f,%.2f,%.2f,%.2f,%.2f,%.2f"), N.X, N.Y, N.Z, P.X, P.Y, P.Z);
	}
	return Key;
}

int32 FractureGC::FractureGCRuntimeCut(AActor* Target, const FVector& HitPoint,
	const FVector& AimDirection, int32 RequestedPieces, FRuneGcCutResult* OutResult)
{
	if (OutResult)
	{
		*OutResult = FRuneGcCutResult();
	}
	if (!Target || !Target->GetRootComponent() || RequestedPieces < 2)
	{
		return 0;
	}
	const FVector Aim = AimDirection.GetSafeNormal();
	if (Aim.IsNearlyZero())
	{
		return 0;
	}
	UStaticMeshComponent* MeshComp = Target->FindComponentByClass<UStaticMeshComponent>();
	UStaticMesh* Mesh = MeshComp ? MeshComp->GetStaticMesh() : nullptr;
	if (!Mesh)
	{
		return 0;
	}
	TArray<float> Verts;
	TArray<int32> Indices;
	FString ExtractError;
	if (!RuneGcExtractMeshArrays(Mesh, Verts, Indices, ExtractError))
	{
		UE_LOG(LogTemp, Warning, TEXT("FractureGCRuntimeCut: %s"), *ExtractError);
		return 0;
	}

	// Mesh-local -> actor-local (GC component attaches to root with identity offset).
	const FTransform MeshToActor = MeshComp->GetRelativeTransform();
	for (int32 Vertex = 0; Vertex < Verts.Num() / 3; ++Vertex)
	{
		const FVector P(MeshToActor.TransformPosition(FVector(Verts[3 * Vertex], Verts[3 * Vertex + 1], Verts[3 * Vertex + 2])));
		Verts[3 * Vertex] = P.X;
		Verts[3 * Vertex + 1] = P.Y;
		Verts[3 * Vertex + 2] = P.Z;
	}
	const FTransform ActorToWorld = Target->GetActorTransform();
	const FVector LocalHit = ActorToWorld.InverseTransformPosition(HitPoint);
	const FVector LocalAim = ActorToWorld.InverseTransformVectorNoScale(Aim).GetSafeNormal();
	if (LocalAim.IsNearlyZero())
	{
		return 0;
	}

	// N-1 parallel planes perpendicular to the aim, spanning the mesh projection
	// onto the aim; the plane through the hit point is included so fragments lie
	// along the aim cut line. Offsets evenly spaced across [Min,Max].
	double MinProj = TNumericLimits<double>::Max();
	double MaxProj = TNumericLimits<double>::Lowest();
	for (int32 Vertex = 0; Vertex < Verts.Num() / 3; ++Vertex)
	{
		const FVector P(Verts[3 * Vertex], Verts[3 * Vertex + 1], Verts[3 * Vertex + 2]);
		const double Proj = FVector::DotProduct(P - LocalHit, LocalAim);
		MinProj = FMath::Min(MinProj, Proj);
		MaxProj = FMath::Max(MaxProj, Proj);
	}
	const double Span = MaxProj - MinProj;
	if (Span <= KINDA_SMALL_NUMBER)
	{
		return 0;
	}
	TArray<FTransform> Planes;
	Planes.Reserve(RequestedPieces - 1);
	for (int32 Cut = 1; Cut < RequestedPieces; ++Cut)
	{
		const double Offset = MinProj + Span * (static_cast<double>(Cut) / RequestedPieces);
		Planes.Emplace(FRotationMatrix::MakeFromZ(LocalAim).Rotator(), LocalHit + LocalAim * Offset);
	}

	// Cache per source mesh + cut config.
	const FString Key = RuneGcCacheKey(Mesh, RequestedPieces, Planes);
	UGeometryCollection* Asset = nullptr;
	if (TStrongObjectPtr<UGeometryCollection>* Cached = RuneGcCollectionCache.Find(Key))
	{
		Asset = Cached->Get();
	}
	if (!Asset)
	{
		const int32 ClusterCount = FMath::Max(1, RequestedPieces / 2);
		// Persistent outer: cached assets must outlive any single target actor.
		Asset = RuneGcBuildClusteredCollection(GetTransientPackage(), Verts, Indices, Planes, ClusterCount);
		if (!Asset)
		{
			return 0;
		}
		RuneGcCollectionCache.Add(Key, TStrongObjectPtr<UGeometryCollection>(Asset));
	}

	// Spawn a fragment actor carrying ONE clustered GC component (breaks into
	// pieces on crumble). Mirrors the box-path SpawnFragment actor model.
	UWorld* World = Target->GetWorld();
	if (!World)
	{
		return 0;
	}
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* FragmentActor = World->SpawnActor<AActor>(Target->GetActorLocation(), Target->GetActorRotation(), SpawnParams);
	if (!FragmentActor)
	{
		return 0;
	}
	USceneComponent* Root = NewObject<USceneComponent>(FragmentActor);
	FragmentActor->SetRootComponent(Root);
	Root->RegisterComponent();
	// A bare AActor discards the spawn transform without a native scene root
	// (PostSpawnInitialize); the late USceneComponent root lands at the WORLD
	// ORIGIN, so every carrier spawned inside/below the floor and never fell.
	// Anchor the carrier at the fracture site explicitly.
	FragmentActor->SetActorLocationAndRotation(Target->GetActorLocation(), Target->GetActorRotation());

	UGeometryCollectionComponent* Comp = NewObject<UGeometryCollectionComponent>(FragmentActor);
	FragmentActor->AddInstanceComponent(Comp);
	RuneGcConfigureComponent(Comp, Asset, FragmentActor);
		FragmentActor->SetActorLocation(HitPoint);
	// Target material on the fragments.
	if (UMaterialInterface* Material = MeshComp->GetMaterial(0))
	{
		Comp->SetMaterial(0, Material);
	}

	// Live thermal inheritance from the target (T/Phase/Charge), box-path idiom.
	// FIX-C: inherit the SOURCE material class, not a blanket Stone. A Wood shard
	// must heat as Wood (low heat capacity -> reaches WoodIgnitionTemperatureK 450K
	// and burns); hardcoded Stone heated it slower (~426K) so debris never ignited.
	URunePhysicsComponent* TargetPhysics = Target->FindComponentByClass<URunePhysicsComponent>();
	const EMaterialType FragmentMaterial = TargetPhysics ? TargetPhysics->GetProfile().Material : EMaterialType::Stone;
	const float FragmentHumidity = TargetPhysics ? TargetPhysics->GetProfile().Humidity : 0.f;
	URunePhysicsComponent* Physics = URunePhysicsComponent::AddToActor(FragmentActor, FragmentMaterial, FragmentHumidity);
	if (Physics && TargetPhysics)
	{
		Physics->InheritThermalState(TargetPhysics);
	}

	if (OutResult)
	{
		OutResult->FragmentActor = FragmentActor;
		OutResult->Component = Comp;
		OutResult->RestCollection = Asset;
		OutResult->Physics = Physics;
		OutResult->NumPieces = RequestedPieces;
		OutResult->PlanePoint = HitPoint;
		OutResult->PlaneNormal = Aim;
	}
	return 1;
}

// Production crumble delay: the GC physics proxy initializes on the physics
// thread (deferred), and cluster unions flush on the first solver frames. An
// immediate CrumbleActiveClusters is a no-op before that (PoC evidence:
// GCRuntimeClusterBreaks pumps before crumbling). A short world timer fires
// after several solver frames in PIE AND in fixture pumps (World->Tick drives
// the timer manager), so the pieces release without a manual pump call.
static constexpr float RuneGcProductionCrumbleDelayS = 0.2f;
// Visible burst on the clustered body before it breaks, cm/s vel-change.
static constexpr float RuneGcProductionBurstCmS = 150.f;

int32 FractureGC::FractureGCProductionFracture(AActor* Target, const FVector& HitPoint,
	const FVector& AimDirection, int32 RequestedPieces, FRuneGcCutResult* OutResult)
{
	FRuneGcCutResult Result;
	const int32 Spawned = FractureGCRuntimeCut(Target, HitPoint, AimDirection, RequestedPieces, &Result);
	if (Spawned <= 0 || !Result.Component || !Result.FragmentActor)
	{
		return 0;
	}

	// Retire the fractured corpse's collision (voxel-path idiom): the hidden
	// source must not block its own fragments resting at the same spot.
	if (UPrimitiveComponent* RootPrim = Cast<UPrimitiveComponent>(Target->GetRootComponent()))
	{
		RootPrim->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	// Material-state inheritance (T/Phase/enthalpy): FractureGCRuntimeCut copies
	// the rune-physics live state; the enthalpy profile lives on
	// UMaterialStateComponent and must survive on the fragments too (parity with
	// SpawnFractureDebris, pinned by DebrisInheritsTargetState for the voxel path).
	if (UMaterialStateComponent* TargetMat = Target->FindComponentByClass<UMaterialStateComponent>())
	{
		UMaterialStateComponent* FragMat = NewObject<UMaterialStateComponent>(Result.FragmentActor);
		FragMat->Profile = TargetMat->Profile;
		Result.FragmentActor->AddInstanceComponent(FragMat);
		FragMat->RegisterComponent();
        if(auto* Grid=Result.FragmentActor->GetWorld()->GetSubsystem<UEMNetworkSubsystem>())
            Grid->RetireFracturedNode(Target,Result.FragmentActor);
	}

	UMaterialStatePresentationComponent* FragPresentation = NewObject<UMaterialStatePresentationComponent>(Result.FragmentActor);
	Result.FragmentActor->AddInstanceComponent(FragPresentation);
	FragPresentation->RegisterComponent();

	// Small upward burst so the break reads as a fracture, not a static swap.
	// Vel-change impulse on the clustered body; the released pieces inherit it.
	if (Result.Component->IsSimulatingPhysics())
	{
		const float MassKg = Result.Component->GetMass();
		if (MassKg > KINDA_SMALL_NUMBER)
		{
			Result.Component->AddImpulse(FVector(0.f, 0.f, MassKg * RuneGcProductionBurstCmS), NAME_None, true);
		}
	}

	// Deferred crumble: break the cluster into its pieces once the solver has
	// initialized the proxy. Weak guard: the fragment may be destroyed first.
	if (UWorld* World = Target->GetWorld())
	{
		TWeakObjectPtr<UGeometryCollectionComponent> WeakComp(Result.Component);
		FTimerHandle CrumbleHandle;
		World->GetTimerManager().SetTimer(CrumbleHandle,
			FTimerDelegate::CreateLambda([WeakComp]()
			{
				if (UGeometryCollectionComponent* Comp = WeakComp.Get())
				{
					Comp->CrumbleActiveClusters();
					UE_LOG(LogTemp, Display, TEXT("PRODFRACTURE GC crumble rootBroken=%d"), Comp->IsRootBroken() ? 1 : 0);
				}
			}),
			RuneGcProductionCrumbleDelayS, false);
	}

	UE_LOG(LogTemp, Display, TEXT("PRODFRACTURE GC source=%s pieces=%d fragment=%s"),
		*Target->GetName(), RequestedPieces, *Result.FragmentActor->GetName());
	if (OutResult)
	{
		*OutResult = Result;
	}
	return 1;
}

bool FractureGC::FractureGCProductionCrumble(UGeometryCollectionComponent* Comp)
{
	if (!Comp || !Comp->GetRestCollection() || !Comp->IsSimulatingPhysics() || Comp->IsRootBroken())
	{
		return false;
	}
	// Visible burst on the clustered body before it breaks (production idiom).
	const float MassKg = Comp->GetMass();
	if (MassKg > KINDA_SMALL_NUMBER)
	{
		Comp->AddImpulse(FVector(0.f, 0.f, MassKg * RuneGcProductionBurstCmS), NAME_None, true);
	}
	UWorld* World = Comp->GetWorld();
	if (!World)
	{
		return false;
	}
	TWeakObjectPtr<UGeometryCollectionComponent> WeakComp(Comp);
	FTimerHandle CrumbleHandle;
	World->GetTimerManager().SetTimer(CrumbleHandle,
		FTimerDelegate::CreateLambda([WeakComp]()
		{
			if (UGeometryCollectionComponent* C = WeakComp.Get())
			{
				C->CrumbleActiveClusters();
				UE_LOG(LogTemp, Display, TEXT("PRODFRACTURE GC crumble rootBroken=%d"), C->IsRootBroken() ? 1 : 0);
			}
		}),
		RuneGcProductionCrumbleDelayS, false);
	UE_LOG(LogTemp, Display, TEXT("PRODFRACTURE GC carrier=%s in-place crumble scheduled"), *Comp->GetName());
	return true;
}

// OWNER universal fracture: the public stress trigger shared by every fracture
// source (gravity tidal, thermal gradient, future melee weapon). The rune
// physics component owns the material threshold and the live T/Phase/Charge
// state, so the trigger delegates to URunePhysicsComponent::ApplyFractureStress
// (same production backend: GC source-mesh cut primary, voxel debris fallback).
bool FractureGC::FractureGCTriggerFracture(AActor* Target, float StressLoad,
	const FVector& HitPoint, const FVector& AimDirection)
{
	if (!Target)
	{
		return false;
	}
	URunePhysicsComponent* Physics = Target->FindComponentByClass<URunePhysicsComponent>();
	if (!Physics)
	{
		return false;
	}
	return Physics->ApplyFractureStress(StressLoad, HitPoint, AimDirection);
}
