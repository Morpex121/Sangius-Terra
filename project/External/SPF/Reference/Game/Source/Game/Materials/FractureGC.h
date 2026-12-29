#pragma once

#include "CoreMinimal.h"
#include "Materials/MaterialProfile.h"
#include "World/WorldRulesData.h"

class AActor;
class UGeometryCollection;
class UGeometryCollectionComponent;
class UStaticMesh;
class URunePhysicsComponent;
struct FRuneEffectPackage;

// D1/PH3a (гибрид F1): разрушение объектов — Geometry Collections; terrain — воксели.
// RuneRoomSparseVoxel здесь не трогается вообще: ни записи, ни удаления.
// Все числа в C++; Blueprint только отображает. strength — как есть (сжатие/растяжение — D5).
namespace FractureGC
{
	// Жёсткий cap обломков на объект (накопительно): один UGeometryCollectionComponent = один обломок.
	constexpr int32 MaxFragmentsPerObject = WorldRules::FragmentCap;

	// D-fix: порог разрушения обломка (единицы strain ApplyExternalStrain), один на все
	// уровни иерархии. Обломок — уже разрушенный материал, крошится от малой нагрузки;
	// значение из замера RESEARCH run-20261122-203209 (Thr=1.0, strain=1000 ломает).
	constexpr float FractureGCFragmentDamageThreshold = 1.f;

	// T/Tmelt в [0,1] — тот же температурный паттерн, что в FMaterialProfile::GetEffectiveBrittleness.
	float FractureGCTemperatureRatio(const FMaterialProfile& Profile, float TemperatureK);

	// Эффективный порог разрушения при текущей T (данные профиля, не имя материала):
	// Constant — не зависит от T; IncreasesWhenHeated — с ростом T ниже (хрупче);
	// DecreasesWhenHeated — с ростом T выше.
	float FractureGCEffectiveThreshold(const FMaterialProfile& Profile, float TemperatureK);

	// Решение: bFractured из результата каста И нагрузка выше эффективного порога.
	// Сравнение строгое > + KINDA_SMALL_NUMBER — семантика URunePhysicsComponent.
	bool FractureGCShouldFracture(bool bCastFractured, float ThermalShockLoad,
		const FMaterialProfile& Profile, float TemperatureK);
	bool FractureGCShouldFracture(const FRuneEffectPackage& Package,
		const FMaterialProfile& Profile, float TemperatureK);

	// D-fix: делает коллекцию ломаемой ДО RegisterComponent: simulation-атрибуты
	// (cook-шаг BuildSimulationData: Mass/Implicits/SimulatableParticles) + явные рёбра
	// ConnectionGraph между кусками одного родителя. Без рёбер cluster union не
	// создаётся и ломать нечего (RESEARCH run-20261122-203209, H2). Идемпотентно:
	// готовую cooked-коллекцию со связями не трогает. Terrain не трогает.
	void FractureGCEnsureBreakableCollection(UGeometryCollection* RestCollection);

	// Спавн обломков: min(RequestedFragments, остаток до cap) GC-компонентов
	// с RestCollection из ассета. Объект обязан иметь root-компонент.
	// Возвращает число заспавненных обломков. Terrain не трогает.
	int32 FractureGCSpawnFragments(AActor* Target, UGeometryCollection* RestCollection,
		int32 RequestedFragments);

	// D6 (PLAY1 п.6): наследованное состояние половины. T/Phase снимаются с
	// UMaterialStateComponent исходного тела, Charge — с URunePhysicsComponent
	// (публичные getter'ы); половины остаются GC-компонентами того же актёра и
	// разделяют его живое состояние. Centroid — в локальном пространстве коллекции.
	struct FFractureGCHalfState
	{
		UGeometryCollectionComponent* Component = nullptr;
		float TemperatureK = 0.f;
		EMaterialPhase Phase = EMaterialPhase::Solid;
		float Charge = 0.f;
		float VolumeCm3 = 0.f;
		FVector Centroid = FVector::ZeroVector;
	};

	struct FFractureGCPlanarCutResult
	{
		FVector PlanePoint = FVector::ZeroVector;   // мир: точка попадания
		FVector PlaneNormal = FVector::ZeroVector;  // мир: нормаль = прицел
		float SourceVolumeCm3 = 0.f;
		float HalvesVolumeCm3 = 0.f;
		TArray<FFractureGCHalfState> Halves;
	};

	// D6: объём замкнутой геометрии коллекции (см^3), сумма по листьям; скрытые
	// (Visible=false) грани не считаются — после PlaneCutter исходная геометрия
	// скрыта, а не удалена (GeometryMeshConversion.cpp:2934-2950).
	float FractureGCCollectionVolume(const UGeometryCollection* RestCollection);

	// D6 (PLAY1 п.6): плоский разрез по прицелу. Плоскость проходит через ТОЧКУ
	// ПОПАДАНИЯ перпендикулярно ПРИЦЕЛУ (мировые координаты; переводятся в локальные
	// через трансформ актёра). FractureEngine PlaneCutter режет КОПИЮ коллекции,
	// куски группируются по сторонам плоскости в ДВЕ половины = два GC-компонента
	// на Target с наследованными T/Phase/Charge. Исходный ассет не меняется.
	// Terrain не трогает. Возвращает число половин (0 при отказе: нет цели/ассета,
	// нулевой прицел, плоскость не дала двух сторон, нет места до cap).
	int32 FractureGCPlanarCut(AActor* Target, UGeometryCollection* RestCollection,
		const FVector& HitPoint, const FVector& AimDirection,
		FFractureGCPlanarCutResult* OutResult = nullptr);

	// Variant 2 (owner-approved): RUNTIME Geometry Collection fracture with a
	// CODE-BUILT ConnectionGraph so a transient GC actually breaks (IsRootBroken=1).
	// Primary cut->fragment path; the box-path (SpawnFragments/PlanarCut) stays as
	// fallback/D6. Pipeline (order matters): raw arrays -> NewGeometryCollection ->
	// PlaneCutter -> AutoCluster + GenerateLevelAttribute ->
	// CreateNonOverlappingConvexHullData (real ConvexHull + TransformToConvexIndices,
	// so leaf Implicits are convex, not Box) -> EnsureBreakableCollection (cook +
	// facade star edges + classification). All builders are RUNTIME CHAOS_API /
	// FractureEngine, NOT editor-only.

	struct FRuneGcCutResult
	{
		AActor* FragmentActor = nullptr;
		UGeometryCollectionComponent* Component = nullptr;
		UGeometryCollection* RestCollection = nullptr;
		URunePhysicsComponent* Physics = nullptr;
		int32 NumPieces = 0;
		FVector PlanePoint = FVector::ZeroVector;
		FVector PlaneNormal = FVector::ZeroVector;
	};

	// Build a fractured + clustered + convex + breakable transient GC from raw
	// mesh arrays (closed surface). CutPlanes: plane normal = transform Z axis,
	// point = location (PlaneCutter convention); N-1 planes -> N pieces.
	// ClusterCount groups leaves under intermediate cluster nodes (AutoCluster
	// ByNumber); <=1 keeps root+leaves. Outer owns the returned transient asset.
	// Returns nullptr on failure (empty/degenerate mesh, cut produced no pieces).
	UGeometryCollection* RuneGcBuildClusteredCollection(UObject* Outer,
		const TArray<float>& Verts, const TArray<int32>& Indices,
		const TArray<FTransform>& CutPlanes, int32 ClusterCount);

	// Cooked-safe mesh extraction: LOD0 render buffers (PositionVertexBuffer /
	// IndexBuffer), NOT AppendStaticMesh/GetMeshDescription (WITH_EDITORONLY_DATA,
	// no-op in shipping). In cooked builds the asset must opt in via bAllowCPUAccess.
	// OutVerts/OutIndices are in mesh-local space, outward winding guaranteed
	// (signed-volume auto-correct). Returns false with OutError on no CPU access.
	bool RuneGcExtractMeshArrays(const UStaticMesh* Mesh,
		TArray<float>& OutVerts, TArray<int32>& OutIndices, FString& OutError);

	// Production cut->GC: extract Target's static mesh, fracture along the aim cut
	// plane into RequestedPieces pieces, build/cache the clustered GC per source
	// mesh + cut config, spawn a fragment actor carrying ONE GC component (breaks
	// into pieces on crumble) with the target's material and a URunePhysicsComponent
	// inheriting the target's live T/Phase/Charge. Returns 1 on success, 0 on refusal
	// (no target/mesh, no CPU access, zero aim, cut gave no pieces). Caller pumps
	// physics then CrumbleActiveClusters to break. Terrain untouched.
	int32 FractureGCRuntimeCut(AActor* Target, const FVector& HitPoint,
		const FVector& AimDirection, int32 RequestedPieces,
		FRuneGcCutResult* OutResult = nullptr);

	// Production fracture entry (owner playtest: "штуки не распадаются на части
	// себя"). Wraps FractureGCRuntimeCut for the cast fracture branch: spawns the
	// source-mesh GC fragment, retires the hidden source's collision, copies the
	// target's UMaterialStateComponent (T/Phase/enthalpy — parity with the voxel
	// path), gives the clustered body a small visible burst and schedules
	// CrumbleActiveClusters once the physics proxy/cluster unions exist (the
	// proxy init is deferred to the physics thread, so an immediate crumble is a
	// no-op). Returns 1 on success, 0 on refusal — the caller falls back to
	// ARuneVoxelBlock::SpawnFractureDebris. Terrain untouched.
	int32 FractureGCProductionFracture(AActor* Target, const FVector& HitPoint,
		const FVector& AimDirection, int32 RequestedPieces,
		FRuneGcCutResult* OutResult = nullptr);

	// Production in-place crumble for a GC fragment carrier (impact on debris):
	// the pieces already exist inside the component, so the break releases the
	// clusters instead of re-cutting a source mesh the carrier does not have.
	// Small visible burst + the same deferred CrumbleActiveClusters timer as
	// ProductionFracture. Returns false without side effects when there is
	// nothing to break (no collection, not simulating, root already broken).
	// The carrier stays VISIBLE: hiding it would hide the shards.
	bool FractureGCProductionCrumble(UGeometryCollectionComponent* Comp);

	// OWNER universal fracture: stress-unit bridge for the data-driven triggers
	// (gravity tidal / thermal gradient / future melee). Material strength data
	// is MPa (tensile_strength); gameplay shock units are the impact/thermal
	// scale (FRunePhysicsProfile::FractureThreshold: Wood 30 / Stone 50 /
	// Metal 120). 1 MPa of real stress reads as 20 shock units: granite tensile
	// 15.78 MPa ~ 316 units sits far above stone's gameplay threshold, while
	// gentle warmth (a few kPa of stress) stays far below it.
	constexpr float FractureGCShockUnitsPerMPa = 20.f;

	// Universal fracture trigger (melee stub / any future stress source): finds
	// the target's URunePhysicsComponent (threshold + live-state authority) and
	// applies StressLoad (gameplay shock units) through ApplyFractureStress.
	// Refuses without a physics component. Returns true when the body fractured
	// through the production paths (GC source-mesh primary, voxel fallback).
	bool FractureGCTriggerFracture(AActor* Target, float StressLoad,
		const FVector& HitPoint, const FVector& AimDirection);
}
