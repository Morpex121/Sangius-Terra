#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Data/RuneData.h"
#include "CreatureData.generated.h"

UENUM(BlueprintType)
enum class ECreatureOrigin : uint8
{
    Natural,
    Magical,
    Artificial,
    Distorted,
    Symbiotic
};

USTRUCT(BlueprintType)
struct GAME_API FCreatureDrop
{
    GENERATED_BODY()

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
    FName MaterialId;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
    float Chance = 1.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
    int32 MinCount = 1;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
    int32 MaxCount = 1;
};

UCLASS(BlueprintType)
class GAME_API UCreatureDefinition : public UPrimaryDataAsset
{
    GENERATED_BODY()

public:
    /** Returns the canonical built-in definitions when content assets are not loaded. */
    static const TArray<UCreatureDefinition*>& GetCanonicalDefinitions();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Creature")
    FName CreatureId;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Creature")
    FText DisplayName;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Creature")
    ECreatureOrigin Origin = ECreatureOrigin::Natural;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Drops")
    TArray<FCreatureDrop> Drops;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
    TMap<EElement, float> Resistance;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
    bool bUnkillable = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
    bool bDialogueInCombat = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ecology")
    bool bEcologicalKeystone = false;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ecology")
    FName EcologicalEffectOnDeath;
};
