#pragma once

#include "CoreMinimal.h"
#include "DynamicMesh/DynamicMesh3.h"

class AActor;
class UDynamicMeshComponent;
class UMaterialInterface;
class URunePhysicsComponent;
class UWorld;

// D6 Variant A (owner-approved): real fragments ALONG the aim cut line.
// SliceAlongLine partitions a CLOSED source mesh into N strips with sequential
// plane cuts perpendicular to CutLineDir (plane normal = CutLineDir), reusing
// RuneHybridPlaneCut::Stage unchanged for every cut. CutNormal is the aim-plane
// normal; the cut line must lie in that plane (CutLineDir perpendicular to it).
//
// Production source geometry is the D6 procedural box region (FGridBoxMeshGenerator,
// closed by construction). Arbitrary target UStaticMesh sources are BLOCKED:
//  1) cooked LOD0 render buffers are CPU-readable only when the asset opts in via
//     bAllowCPUAccess (same gate as RuneRoomSourceAdapter::Begin);
//  2) LOD0 render vertices are duplicated along UV/normal seams, so the raw
//     FDynamicMesh3 has boundary loops and fails IsClosed() -> Stage OpenInput;
//     welding only closes geometrically watertight assets, genuinely open props
//     (cards/shells) cannot be closed without inventing geometry.
//
// Fragments render through UDynamicMeshComponent (GeometryFramework, already a
// Game module dependency and the proven D6 body path). UProceduralMeshComponent
// is NOT used: its plugin is not enabled in Game.uproject and the module is not
// a Game dependency.
namespace RuneHybridSliceCut
{
constexpr int32 MaxFragments = 32;
// Budget for the convex collision proxy hull (D6 box-region fragments are far below).
constexpr int32 MaxHullVertices = 1024;

enum class EFailure : uint8
{
    None, InvalidInput, Capacity, OpenInput, NoSplit, CutFailed, OpenOutput, BodyNotReady
};

// N >= 2 closed strips ordered along CutLineDir (use >= 3 for multi-fragment cuts;
// a plain two-half split is RuneHybridPlaneCut::Stage). On failure OutFragments is
// untouched and Failure carries the typed reason.
GAME_API bool SliceAlongLine(const UE::Geometry::FDynamicMesh3& Source, const FVector3d& CutOrigin,
    const FVector3d& CutNormal, const FVector3d& CutLineDir, int32 NumFragments, double Tolerance,
    TArray<UE::Geometry::FDynamicMesh3>& OutFragments, EFailure& Failure);

struct GAME_API FFragment
{
    AActor* Actor = nullptr;
    UDynamicMeshComponent* Body = nullptr;
    URunePhysicsComponent* Physics = nullptr;
};

// Spawns one fragment actor: UDynamicMeshComponent root carrying Surface + Material,
// native convex-hull collision (exact for convex strips, proxy otherwise), simulating
// Chaos body, and a URunePhysicsComponent that inherits the source's LIVE
// temperature/charge/profile via InheritThermalState when ThermalSource is set.
GAME_API bool SpawnFragment(UWorld* World, const UE::Geometry::FDynamicMesh3& Surface,
    const FTransform& Transform, UMaterialInterface* Material, double MassKg,
    const URunePhysicsComponent* ThermalSource, FFragment& Out, EFailure& Failure);
}
