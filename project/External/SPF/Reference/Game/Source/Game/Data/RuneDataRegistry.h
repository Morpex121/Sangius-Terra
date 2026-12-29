#pragma once

#include "CoreMinimal.h"
#include "RuneData.h"
#include "RuneDataRegistry.generated.h"

/** Parallel asset-backed reader for rune data. RuneEffects.cpp remains the legacy source. */
UCLASS(BlueprintType)
class GAME_API URuneDataRegistry : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Runes|Data")
	static URuneData* GetRuneData(ERuneId RuneId);

	UFUNCTION(BlueprintPure, Category = "Runes|Data")
	static bool HasRuneData(ERuneId RuneId);
};
