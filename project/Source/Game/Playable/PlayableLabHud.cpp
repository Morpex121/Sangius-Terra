#include "Playable/PlayableLabHud.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Styling/CoreStyle.h"

static void PlayableHudSetFont(UTextBlock* Text, int32 Size)
{
    if (!Text)
    {
        return;
    }
    FSlateFontInfo Font = Text->GetFont();
    Font.Size = Size;
    Text->SetFont(Font);
}

static UBorder* PlayableHudMakePanel(UWidgetTree* Tree, const TCHAR* Name, TObjectPtr<UTextBlock>& OutText,
    int32 FontSize, float WrapWidth, bool bCenter)
{
    UBorder* Border = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
    Border->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    Border->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.70f));
    Border->SetPadding(FMargin(10.f, 8.f));

    OutText = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),
        *FString::Printf(TEXT("%sText"), Name));
    OutText->SetVisibility(ESlateVisibility::HitTestInvisible);
    PlayableHudSetFont(OutText, FontSize);
    OutText->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.96f, 1.0f, 1.0f)));
    OutText->SetAutoWrapText(true);
    OutText->SetWrapTextAt(WrapWidth);
    OutText->SetJustification(bCenter ? ETextJustify::Center : ETextJustify::Left);
    Border->SetContent(OutText.Get());
    return Border;
}

void UPlayableLabHud::BuildTree()
{
    UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(),
        TEXT("PlayableRootCanvas"));
    WidgetTree->RootWidget = Canvas;

    auto AddPanel = [this, Canvas](UBorder* Panel, const FAnchors& Anchors,
        const FVector2D& Alignment, const FVector2D& Position)
    {
        UCanvasPanelSlot* Slot = Canvas->AddChildToCanvas(Panel);
        Slot->SetAnchors(Anchors);
        Slot->SetAlignment(Alignment);
        Slot->SetPosition(Position);
        Slot->SetAutoSize(true);
    };

    // Guide (history): compact checklist left column below rune sockets.
    UBorder* ObjectivesPanel = PlayableHudMakePanel(WidgetTree, TEXT("PlayableObjectives"), ObjectivesText, 9, 430.f, false);
    AddPanel(ObjectivesPanel, FAnchors(0.f, 0.f, 0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(16.f, 112.f));

    // Live telemetry: current session values with start -> now changes.
    UBorder* TelemetryPanel = PlayableHudMakePanel(WidgetTree, TEXT("PlayableTelemetry"), TelemetryText, 9, 520.f, false);
    AddPanel(TelemetryPanel, FAnchors(0.f, 0.f, 0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(16.f, 292.f));

    // Next-step hint: left column under telemetry.
    UBorder* HintPanel = PlayableHudMakePanel(WidgetTree, TEXT("PlayableHint"), HintText, 9, 520.f, false);
    AddPanel(HintPanel, FAnchors(0.f, 0.f, 0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(16.f, 470.f));

    // Journal (history): right column below existing state block, compact.
    UBorder* JournalPanel = PlayableHudMakePanel(WidgetTree, TEXT("PlayableJournal"), JournalText, 8, 430.f, false);
    AddPanel(JournalPanel, FAnchors(1.f, 0.f, 1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-16.f, 250.f));

    // Cast feedback: bottom center, prominent.
    UBorder* FeedbackPanel = PlayableHudMakePanel(WidgetTree, TEXT("PlayableFeedback"), FeedbackText, 12, 760.f, true);
    AddPanel(FeedbackPanel, FAnchors(0.5f, 1.f, 0.5f, 1.f), FVector2D(0.5f, 1.f), FVector2D(0.f, -24.f));

    // Status strip: top center, compact.
    UBorder* StatusPanel = PlayableHudMakePanel(WidgetTree, TEXT("PlayableStatus"), StatusText, 9, 720.f, true);
    AddPanel(StatusPanel, FAnchors(0.5f, 0.f, 0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 16.f));

    // Controls + save/reset model: bottom right, compact.
    UBorder* ControlsPanel = PlayableHudMakePanel(WidgetTree, TEXT("PlayableControls"), ControlsText, 8, 480.f, false);
    AddPanel(ControlsPanel, FAnchors(1.f, 1.f, 1.f, 1.f), FVector2D(1.f, 1.f), FVector2D(-16.f, -16.f));
}

TSharedRef<SWidget> UPlayableLabHud::RebuildWidget()
{
    if (!WidgetTree)
    {
        WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
    }
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        BuildTree();
    }
    return Super::RebuildWidget();
}

void UPlayableLabHud::SetPanels(const FString& InObjectives, const FString& InTelemetry, const FString& InHint,
    const FString& InJournal, const FString& InFeedback, const FLinearColor& InFeedbackColor,
    const FString& InStatus, const FString& InControls)
{
    if (ObjectivesText && ObjectivesText->GetText().ToString() != InObjectives)
    {
        ObjectivesText->SetText(FText::FromString(InObjectives));
    }
    if (TelemetryText && TelemetryText->GetText().ToString() != InTelemetry)
    {
        TelemetryText->SetText(FText::FromString(InTelemetry));
    }
    if (HintText && HintText->GetText().ToString() != InHint)
    {
        HintText->SetText(FText::FromString(InHint));
    }
    if (JournalText && JournalText->GetText().ToString() != InJournal)
    {
        JournalText->SetText(FText::FromString(InJournal));
    }
    if (FeedbackText)
    {
        if (FeedbackText->GetText().ToString() != InFeedback)
        {
            FeedbackText->SetText(FText::FromString(InFeedback));
        }
        FeedbackText->SetColorAndOpacity(FSlateColor(InFeedbackColor));
    }
    if (StatusText && StatusText->GetText().ToString() != InStatus)
    {
        StatusText->SetText(FText::FromString(InStatus));
    }
    if (ControlsText && ControlsText->GetText().ToString() != InControls)
    {
        ControlsText->SetText(FText::FromString(InControls));
    }
}
