#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Runes/RuneTypes.h"
#include "RuneData.generated.h"

UENUM(BlueprintType)
enum class EElement : uint8
{
	Fire,
	Ice,
	Motion,
	Life,
	Death,
	Gravity,
	Knowledge,
	Space,
	Chaos,
	Order,
	Time,
	Illusion,
	Blood,
	Nature,
	Memory,
	Wind,
	None
};

UCLASS(BlueprintType)
class GAME_API URuneData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rune")
	ERuneId RuneId = ERuneId::Fehu;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rune")
	FText TrueName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rune")
	FText Description;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rune")
	EElement Element = EElement::None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rune")
	float MagnitudeDefault = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rune")
	float ResonanceCost = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rune")
	TArray<ERuneId> Synergies;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rune")
	TArray<ERuneId> Opposites;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
	TSoftObjectPtr<UTexture2D> Icon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
	TSoftObjectPtr<UMaterialInterface> Decal;
};
