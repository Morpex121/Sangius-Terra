#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Runes/SliceGeometry.h"
#include "Runes/SliceField.h"
#include "Runes/CompoundGeometry.h"
#include "MaterialLabSliceBody.generated.h"

// SLICE-2: cut pieces are real ProceduralMesh bodies (no runtime GC).
UCLASS()
class GAME_API USlicePieceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPROPERTY()
	double EnergyJ = 0.0;
};

namespace MaterialLabSliceBody
{
GAME_API AActor* SpawnPiece(UWorld* World, const SliceGeometry::FConvexPoly& Poly,
	FName MaterialId, double MassKg, double EnergyJ, const FTransform& Transform);

GAME_API int32 CutAndSpawn(UWorld* World, const SliceGeometry::FConvexPoly& Src,
	FVector P, FVector N, float KerfCm, FName MaterialId, double SrcMassKg, double SrcEnergyJ);

// SLICE-3: heterogeneous field path. Mass/COM/inertia from SliceField integrals,
// cap sections sampled through the SAME field sampler, kerf chips + ledger dust.
struct FSliceCutLedger
{
	bool bImpact=false;
	double KineticBeforeJ=0., KineticAfterJ=0., CutLimitJ=-1.;
	double MSrcKg = 0.0, MPiecesKg = 0.0, MKerfKg = 0.0, MChipsKg = 0.0, MDustKg = 0.0, MSumKg = 0.0;
	double ESrcJ = 0.0, EPiecesJ = 0.0, EKerfJ = 0.0;
	int32 ChipCount = 0;
	FVector CSrc = FVector::ZeroVector;
	FVector DeltaCSrc = FVector::ZeroVector;
	double KerfCm = 0.0, CellCm = 0.0;
};

GAME_API AActor* SpawnPieceEx(UWorld* World, const SliceGeometry::FConvexPoly& Poly,
	FName MaterialId, const SliceField::FMaterialField& Field, double EnergyJ,
	const FTransform& Transform, float CapCellCm);

GAME_API int32 CutAndSpawnEx(UWorld* World, const SliceGeometry::FConvexPoly& Src,
	FVector P, FVector N, float R, FName MaterialId, const SliceField::FMaterialField& Field,
	double SrcEnergyJ, FSliceCutLedger* OutLedger, int32 BodyChipLimit = MAX_int32);

// COMPOUND-1: one actor per side, one mesh section + one convex elem per part,
// the part material on its section. Actor origin = mass centroid of the side.
GAME_API AActor* SpawnCompoundPiece(UWorld* World, const CompoundGeometry::FCompound& Side,
	double EnergyJ);
// TREE-REBUILD: a standing tree is ONE procedural compound - the same parts are its
// collision hulls, its render sections and its cut ledger. BottomAnchor is the world
// position of the trunk bottom; the actor origin is the mass centroid. Registered in
// SliceRouter as a compound, tagged MaterialLabTree (+ TreeTag when given).
GAME_API AActor* SpawnProceduralTree(UWorld* World, FVector BottomAnchor, float HeightCm,
	FName WoodId, FName TreeTag);
// Compound diagnostic: 1 routes chips to dust. Both 0 and 2 (default) eject outside the cut.
GAME_API int32& ChipPlacementMode();

GAME_API int32 CutCompoundAndSpawn(UWorld* World, const CompoundGeometry::FCompound& Src,
	FVector P, FVector N, float R, FName ChipMaterialId, double SrcEnergyJ, FSliceCutLedger* OutLedger, int32 BodyChipLimit = MAX_int32);
}