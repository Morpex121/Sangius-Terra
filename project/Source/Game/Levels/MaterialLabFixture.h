#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "MaterialLabFixture.generated.h"

namespace MaterialLab
{
	enum class EFixtureShape : uint8
	{
		Cube,
		Trunk
	};

	struct FMaterialLabFixtureDesc
	{
		FName MaterialId;
		EFixtureShape Shape = EFixtureShape::Cube;
		float SizeCm = 100.f;
		FVector Location = FVector::ZeroVector;
		int32 Seed = 0;
		FString VisualMeshPath;
		float TargetHeightCm = 0.f;
	};
}

class UMaterialData;

// LAB-F: reusable spawner of OUR physics bodies from the material catalog.
// Plain bodies are engine shapes (voxel fracture fallback). With VisualMeshPath
// the asset is visual-only (Nanite-safe) and a low-poly engine Cylinder trunk
// carries collision + runtime GC. Wiring mirrors PlayRoomWirePhysics.
UCLASS()
class GAME_API UMaterialLabFixture : public UObject
{
	GENERATED_BODY()

public:
	static AActor* SpawnBody(UWorld* World, const MaterialLab::FMaterialLabFixtureDesc& Desc);

	static TArray<AActor*> SpawnWoodRow(UWorld* World, int32 N, float SpacingCm = 1500.f,
		const FString& VisualMeshPath = FString(), float TargetHeightCm = 0.f);

	// LAB-REBUILD: the visible placed actor IS the body. Wires MaterialState +
	// Presentation + RunePhysics + budget onto it; no proxy, no spawn, no hiding.
	// bSuppressFracture raises both fracture thresholds so metals melt, not shatter.
	// bTrunkCarrier (LAB-NOHANG): authored high-poly mesh becomes a NoCollision visual
	// child; collision/fracture live on a low-poly engine Cylinder trunk (LAB-PERF rule).
	static AActor* AttachBody(AActor* Visible, FName MaterialId, bool bSuppressFracture = false, bool bTrunkCarrier = false, bool bPlayableBasin = false,
        double FixedWaterM3=0., float FixedWaterK=0.f);

	// COMPOUND-1: the trunk carrier becomes a compound body (trunk + crown + 2
	// branches, <=5 convex parts). The crown gets a hidden collision proxy so a
	// trace through the foliage hits the tree. HeightCm = world height of the carrier.
	static AActor* AttachTreeCompound(UStaticMeshComponent* Carrier, float HeightCm, FName WoodId);

	static UMaterialData* FindDataById(FName MaterialId);
	static FName FirstWoodId();
	static FName FirstStoneId();
};