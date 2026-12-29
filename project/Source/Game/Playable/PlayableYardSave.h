#pragma once
#include "CoreMinimal.h"
#include "World/ZoneSaveGame.h"
#include "PlayableYardSave.generated.h"

UCLASS()
class GAME_API UPlayableYardSave : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY() int32 Version = 0;
    UPROPERTY() int32 Links = 0;
    UPROPERTY() TArray<int32> Partition;
    UPROPERTY() TArray<FZoneBodyRecord> Parts;
};
