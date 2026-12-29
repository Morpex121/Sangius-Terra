// URunePhysicalMaterial: bridges UE PhysicalMaterial with rune physics.
// Assigned to UE materials (M_Stone, M_Wood, etc.) so casts can read
// the material profile without string matching.

#pragma once

#include "CoreMinimal.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Materials/MaterialProfile.h"
#include "RunePhysicalMaterial.generated.h"

UCLASS(BlueprintType)
class GAME_API URunePhysicalMaterial : public UPhysicalMaterial
{
    GENERATED_BODY()

public:
    URunePhysicalMaterial();

    /** Maps to EMaterialType for FEnvironmentState. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rune")
    EMaterialType MaterialType = EMaterialType::Stone;

    /** Full physical-chemical profile for this material. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rune")
    FMaterialProfile Profile;
};
