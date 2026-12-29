#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "PlayableLabJournalSave.generated.h"

// TERRALAB-PLAYABLE-EXPERIENCE-1: journal + objective progress for the
// playable TerraLab slice. World body changes keep using the existing
// UZoneStateSubsystem zone slots; this save only carries the player-facing
// experiment log and the completed guide steps.
UCLASS()
class GAME_API UPlayableLabJournalSave : public USaveGame
{
    GENERATED_BODY()

public:
    UPROPERTY()
    int32 SchemaVersion = 1;

    UPROPERTY()
    TArray<int32> CompletedSteps;

    UPROPERTY()
    TArray<FString> JournalLines;

    UPROPERTY()
    float PlaySeconds = 0.f;

    static const TCHAR* SlotName()
    {
        return TEXT("TerraLab_Playable_Journal");
    }
};
