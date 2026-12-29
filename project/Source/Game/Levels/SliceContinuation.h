#pragma once

#include "CoreMinimal.h"
#include "Runes/CompoundGeometry.h"

class AActor;
class UWorld;

// Only procedural bodies opt into this continuation. Each record uses the
// root's local coordinates, even after the piece has moved or rotated.
namespace SliceContinuation
{
void RegisterSide(AActor* Actor, const CompoundGeometry::FCompound& WorldShape);
void RegisterSolid(AActor* Actor, const SliceGeometry::FConvexPoly& Local, FName Id,
    const SliceField::FMaterialField& Field, FVector FieldOffset);
void Transfer(AActor* Parent, AActor* Child);
bool BalanceMotion(AActor* Parent,TConstArrayView<AActor*> Children,double DustKg,
    double* BeforeJ=nullptr,double* AfterJ=nullptr,double LimitJ=-1.);
bool BreakAtImpact(AActor* Parent, CompoundGeometry::FCompound Shape, FVector Normal);
void StripEmptyParts(CompoundGeometry::FCompound& Shape);
bool CanCook(const CompoundGeometry::FCompound& Shape);
AActor* EjectChip(UWorld* World, FName Id, const SliceField::FMaterialField& Field,
    double EnergyJ, double Cell, const TArray<FVector>& Contour, FVector Normal,
    int32 Index, FRandomStream& Random);
}
