#pragma once
#include "CoreMinimal.h"

// Actor-local centimetres; no UObject or SI state mutation in this kernel.
namespace RuneConvexFracture
{
constexpr double ToleranceCm = 1.e-4;
struct FVertex { FVector Position; FVector Normal; FVector2D UV; };
struct FTriangle { FVertex V[3]; int32 Material = 0; };
struct FSolid { TArray<FTriangle> Faces; double VolumeCm3 = 0; FVector CentroidCm = FVector::ZeroVector; };
bool Validate(FSolid& Solid, FString& Reason);
bool Split(const FSolid& Source, const FVector& Normal, double DistanceCm, int32 InteriorSlot,
           FSolid& Negative, FSolid& Positive, FString& Reason);
}
