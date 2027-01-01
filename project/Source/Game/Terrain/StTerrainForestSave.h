#pragma once
#include "CoreMinimal.h"
#include "World/ZoneSaveGame.h"
#include "StTerrainForestSave.generated.h"

// A separate manual checkpoint. Never stored in the TT5 zone or journal.
UCLASS()
class GAME_API UStTerrainForestSave : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY() int32 Version = 0;
    UPROPERTY() int32 Seed = 0;
    UPROPERTY() TArray<FString> Removed;
    UPROPERTY() TArray<FZoneBodyRecord> Bodies;
    UPROPERTY() TArray<FString> Origins;
    // Absent on prior v1 saves. Serialized inside the common world commit.
    UPROPERTY() TArray<uint8> FirebreakV1;
};

