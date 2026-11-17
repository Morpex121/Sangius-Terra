#pragma once

#include "CoreMinimal.h"
#include "Components/Button.h"
#include "ChainBuilderSlot.generated.h"

UCLASS()
class GAME_API UChainBuilderSlot : public UButton
{
    GENERATED_BODY()

public:
    void SetChainIndex(int32 InIndex) { ChainIndex = InIndex; }
    int32 GetChainIndex() const { return ChainIndex; }

private:
    UPROPERTY()
    int32 ChainIndex = INDEX_NONE;
};
