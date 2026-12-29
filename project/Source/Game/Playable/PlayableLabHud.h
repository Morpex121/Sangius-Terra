#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PlayableLabHud.generated.h"

class UTextBlock;

// TERRALAB-PLAYABLE-EXPERIENCE-1: diegetic guide + experiment journal panel.
// Pure display widget: the director feeds real MaterialState / cast feedback
// strings. It never writes gameplay state.
UCLASS()
class GAME_API UPlayableLabHud : public UUserWidget
{
    GENERATED_BODY()

public:
    void SetPanels(const FString& InObjectives, const FString& InTelemetry, const FString& InHint,
        const FString& InJournal, const FString& InFeedback, const FLinearColor& InFeedbackColor,
        const FString& InStatus, const FString& InControls);

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    void BuildTree();

    UPROPERTY() TObjectPtr<UTextBlock> ObjectivesText;
    UPROPERTY() TObjectPtr<UTextBlock> TelemetryText;
    UPROPERTY() TObjectPtr<UTextBlock> HintText;
    UPROPERTY() TObjectPtr<UTextBlock> JournalText;
    UPROPERTY() TObjectPtr<UTextBlock> FeedbackText;
    UPROPERTY() TObjectPtr<UTextBlock> StatusText;
    UPROPERTY() TObjectPtr<UTextBlock> ControlsText;
};
