#include "ChainBuilderWidget.h"
#include "Playable/PlayableLabMapGate.h"
#include "Engine/World.h"
#include "ChainBuilderSlot.h"
#include "RuneTestWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/SizeBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneTypes.h"
#include "Runes/FieldState.h"
#include "Data/RuneDataRegistry.h"
#include "UObject/UObjectGlobals.h"

// FEATURE-21 UI: compact-menu helpers; unique prefix for unity blobs.
static void ChainUiSetFontSize(UTextBlock* Text, int32 Size)
{
    if (!Text)
    {
        return;
    }
    FSlateFontInfo Font = Text->GetFont();
    Font.Size = Size;
    Text->SetFont(Font);
}

static void ChainUiStyleCellLabel(UTextBlock* Label, float WrapWidth)
{
    if (!Label)
    {
        return;
    }
    ChainUiSetFontSize(Label, 7);
    Label->SetJustification(ETextJustify::Center);
    Label->SetAutoWrapText(true);
    Label->SetWrapTextAt(WrapWidth);
}

// Same presentation path as the HUD sockets; school-colored placeholder when
// the table has no icon so every cell stays readable.
static void ChainUiApplyRuneIcon(UImage* Icon, UTexture2D* Texture, ERuneId Rune)
{
    if (!Icon)
    {
        return;
    }
    if (Texture)
    {
        Icon->SetBrushFromTexture(Texture);
        Icon->SetColorAndOpacity(FLinearColor::White);
        return;
    }
    Icon->SetBrushFromTexture(LoadObject<UTexture2D>(nullptr,
        TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture")));
    const URuneData* Data = URuneDataRegistry::GetRuneData(Rune);
    Icon->SetColorAndOpacity(Data
        ? URuneTestWidget::SchoolColorForElement(Data->Element)
        : FLinearColor::White);
}

void UChainBuilderWidget::BindComponents(URuneLoadoutComponent* InLoadout, UResonanceComponent* InResonance)
{
    if (Loadout) Loadout->OnChainChanged.RemoveDynamic(this, &UChainBuilderWidget::OnChainChanged);
    Loadout = InLoadout;
    Resonance = InResonance;
    if (Loadout) Loadout->OnChainChanged.AddUniqueDynamic(this, &UChainBuilderWidget::OnChainChanged);
    Refresh();
}

void UChainBuilderWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (APawn* Pawn = GetOwningPlayerPawn())
    {
        if (!Loadout) Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
        if (!Resonance) Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
    }
    if (Loadout) Loadout->OnChainChanged.AddUniqueDynamic(this, &UChainBuilderWidget::OnChainChanged);
    EnsurePresentationCaster();
    if (PresentationCaster)
    {
        PresentationCaster->OnPresentationReady.AddUniqueDynamic(this, &UChainBuilderWidget::OnPresentationReady);
    }
    SetIsFocusable(true);
    SetVisibility(ESlateVisibility::Collapsed);
    RefreshPickerIcons();
    Refresh();
}

void UChainBuilderWidget::NativeDestruct()
{
    if (Loadout) Loadout->OnChainChanged.RemoveDynamic(this, &UChainBuilderWidget::OnChainChanged);
    if (PresentationCaster)
    {
        PresentationCaster->OnPresentationReady.RemoveDynamic(this, &UChainBuilderWidget::OnPresentationReady);
        PresentationCaster = nullptr;
    }
    Super::NativeDestruct();
}

void UChainBuilderWidget::EnsurePresentationCaster()
{
    if (PresentationCaster)
    {
        return;
    }
    if (APawn* Pawn = GetOwningPlayerPawn())
    {
        PresentationCaster = Pawn->FindComponentByClass<URuneCasterComponent>();
    }
}

void UChainBuilderWidget::OnPresentationReady()
{
    RefreshPickerIcons();
}

void UChainBuilderWidget::RefreshPickerIcons()
{
    const int32 RuneCount = static_cast<int32>(StaticEnum<ERuneId>()->GetMaxEnumValue()) + 1;
    for (int32 Index = 0; Index < PickerIcons.Num(); ++Index)
    {
        if (!PickerIcons[Index] || Index >= RuneCount)
        {
            continue;
        }
        UTexture2D* Texture = PresentationCaster
            ? PresentationCaster->GetRuneIcon(static_cast<ERuneId>(Index))
            : nullptr;
        ChainUiApplyRuneIcon(PickerIcons[Index], Texture, static_cast<ERuneId>(Index));
    }
}

TSharedRef<SWidget> UChainBuilderWidget::RebuildWidget()
{
    if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
    if (WidgetTree && !WidgetTree->RootWidget) BuildTree();
    return Super::RebuildWidget();
}

void UChainBuilderWidget::BuildTree()
{
    // FEATURE-21 UI: compact centered overlay, not a full-screen sheet — 5x3
    // chain grid, 5 socket selectors, 7x7 icon picker, preview, actions. The
    // corner HUD blocks (sockets top-left, state top-right) stay clear of it.
    UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
    WidgetTree->RootWidget = Canvas;

    UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MenuBox"));

    UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("MenuTitle"));
    Title->SetText(FText::FromString(TEXT("Rune Chain")));
    ChainUiSetFontSize(Title, 11);
    Title->SetJustification(ETextJustify::Center);
    Root->AddChildToVerticalBox(Title)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));

    Grid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass(), TEXT("ChainGrid"));
    Slots.Reset();
    for (int32 Index = 0; Index < SlotCount; ++Index)
    {
        UChainBuilderSlot* Cell = WidgetTree->ConstructWidget<UChainBuilderSlot>(UChainBuilderSlot::StaticClass(), *FString::Printf(TEXT("Slot%d"), Index));
        Cell->SetChainIndex(Index);
        UTextBlock* CellLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("CellLabel%d"), Index));
        ChainUiStyleCellLabel(CellLabel, 32.0f);
        CellLabel->SetMinDesiredWidth(32.0f);
        Cell->AddChild(CellLabel);
        BindCellButton(Cell, Index);
        // Compact cells keep the 5x3 grid a visible grid without filling the screen.
        USizeBox* CellBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), *FString::Printf(TEXT("SlotBox%d"), Index));
        CellBox->SetMinDesiredWidth(36.0f);
        CellBox->SetMinDesiredHeight(36.0f);
        CellBox->AddChild(Cell);
        Grid->AddChildToUniformGrid(CellBox, Index / 5, Index % 5);
        Slots.Add(Cell);
    }
    Root->AddChildToVerticalBox(Grid)->SetHorizontalAlignment(HAlign_Center);

    // Socket row: click selects which socket the picker installs into.
    UHorizontalBox* SocketRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("SocketRow"));
    SocketButtons.Reset();
    SocketLabels.Reset();
    for (int32 Index = 0; Index < SocketCount; ++Index)
    {
        UButton* SocketButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), *FString::Printf(TEXT("Socket%d"), Index));
        UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("SocketLabel%d"), Index));
        ChainUiStyleCellLabel(Label, 44.0f);
        SocketButton->AddChild(Label);
        BindSocketButton(SocketButton, Index);
        USizeBox* SocketBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), *FString::Printf(TEXT("SocketBox%d"), Index));
        SocketBox->SetMinDesiredWidth(48.0f);
        SocketBox->SetMinDesiredHeight(28.0f);
        SocketBox->AddChild(SocketButton);
        SocketRow->AddChildToHorizontalBox(SocketBox)->SetPadding(FMargin(1.0f, 0.0f));
        SocketButtons.Add(SocketButton);
        SocketLabels.Add(Label);
    }
    UVerticalBoxSlot* SocketRowSlot = Root->AddChildToVerticalBox(SocketRow);
    SocketRowSlot->SetHorizontalAlignment(HAlign_Center);
    SocketRowSlot->SetPadding(FMargin(0.0f, 4.0f));

    // 7x7 picker: all runes (TheOne/Cosmos included); trailing cells disabled.
    // FEATURE-21 UI: every cell shows the rune icon with its name below.
    PickerGrid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass(), TEXT("PickerGrid"));
    PickerButtons.Reset();
    PickerLabels.Reset();
    PickerIcons.Reset();
    const int32 RuneCount = static_cast<int32>(StaticEnum<ERuneId>()->GetMaxEnumValue()) + 1;
    for (int32 Index = 0; Index < PickerCellCount; ++Index)
    {
        UButton* PickButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), *FString::Printf(TEXT("Pick%d"), Index));
        UImage* Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *FString::Printf(TEXT("PickIcon%d"), Index));
        Icon->SetDesiredSizeOverride(FVector2D(16.0f, 16.0f));
        UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("PickLabel%d"), Index));
        ChainUiStyleCellLabel(Label, 36.0f);
        Label->SetMinDesiredWidth(36.0f);

        UVerticalBox* PickCell = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), *FString::Printf(TEXT("PickCell%d"), Index));
        PickCell->AddChildToVerticalBox(Icon)->SetHorizontalAlignment(HAlign_Center);
        PickCell->AddChildToVerticalBox(Label)->SetHorizontalAlignment(HAlign_Center);

        if (Index < RuneCount)
        {
            Label->SetText(FText::FromString(StaticEnum<ERuneId>()->GetNameStringByValue((int64)Index)));
            BindPickButton(PickButton, Index);
        }
        else
        {
            PickButton->SetIsEnabled(false);
            Icon->SetVisibility(ESlateVisibility::Collapsed);
        }
        PickButton->AddChild(PickCell);
        USizeBox* PickBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), *FString::Printf(TEXT("PickBox%d"), Index));
        PickBox->SetMinDesiredWidth(40.0f);
        PickBox->SetMinDesiredHeight(40.0f);
        PickBox->AddChild(PickButton);
        PickerGrid->AddChildToUniformGrid(PickBox, Index / 7, Index % 7);
        PickerButtons.Add(PickButton);
        PickerLabels.Add(Label);
        PickerIcons.Add(Icon);
    }
    Root->AddChildToVerticalBox(PickerGrid)->SetHorizontalAlignment(HAlign_Center);

    PreviewText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PreviewText"));
    ChainUiSetFontSize(PreviewText, 8);
    PreviewText->SetJustification(ETextJustify::Center);
    UVerticalBoxSlot* PreviewSlot = Root->AddChildToVerticalBox(PreviewText);
    PreviewSlot->SetHorizontalAlignment(HAlign_Center);
    PreviewSlot->SetPadding(FMargin(0.0f, 6.0f, 0.0f, 2.0f));

    UHorizontalBox* ActionRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ActionRow"));
    ApplyButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("Apply"));
    UTextBlock* ApplyLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
    ApplyLabel->SetText(FText::FromString(TEXT("Apply")));
    ChainUiSetFontSize(ApplyLabel, 9);
    ApplyButton->AddChild(ApplyLabel);
    ApplyButton->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnApplyClicked);
    ActionRow->AddChildToHorizontalBox(ApplyButton)->SetPadding(FMargin(4.0f, 2.0f));
    UButton* Clear = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("Clear"));
    UTextBlock* ClearLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
    ClearLabel->SetText(FText::FromString(TEXT("Clear")));
    ChainUiSetFontSize(ClearLabel, 9);
    Clear->AddChild(ClearLabel);
    Clear->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnClearClicked);
    ActionRow->AddChildToHorizontalBox(Clear)->SetPadding(FMargin(4.0f, 2.0f));
    Root->AddChildToVerticalBox(ActionRow)->SetHorizontalAlignment(HAlign_Center);

    UBorder* MenuFrame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MenuFrame"));
    MenuFrame->SetBrushColor(FLinearColor(0.015f, 0.02f, 0.035f, 0.88f));
    MenuFrame->SetPadding(FMargin(12.0f, 10.0f));
    MenuFrame->SetContent(Root);

    UCanvasPanelSlot* MenuSlot = Canvas->AddChildToCanvas(MenuFrame);
    MenuSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
    MenuSlot->SetAlignment(FVector2D(0.5f, 0.5f));
    MenuSlot->SetPosition(FVector2D(0.0f, 0.0f));
    MenuSlot->SetAutoSize(true);

    EnsurePresentationCaster();
    RefreshPickerIcons();
    Refresh();
}

bool UChainBuilderWidget::ToggleMenu()
{
    // LOG-44 UI: picker always accessible; the bChainMenuUnlocked gate was removed
    // by owner decision (the economy flag itself stays, LOG-43).
    if (bMenuOpen) CloseMenu(); else OpenMenu();
    return bMenuOpen;
}

void UChainBuilderWidget::OpenMenu()
{
    bMenuOpen = true;
    SetVisibility(ESlateVisibility::Visible);
    Refresh();
    // GameAndUI + keyboard focus so the widget itself receives Tab to close.
    // Otherwise Slate consumes Tab for focus navigation among the visible buttons
    // and the character BindKey never sees the second press (menu opens once).
    if (APlayerController* PC = GetOwningPlayer())
    {
        // TERRALAB-PLAYABLE-EXPERIENCE-1: the picker is click-driven; without a
        // visible cursor the menu opened but sockets/runes could not be chosen.
        if (PC->GetWorld() && PlayableLabMapGate::IsTerraLabMap(PC->GetWorld()->GetMapName()))
        {
            PC->bShowMouseCursor = true;
        }
        PC->SetInputMode(FInputModeGameAndUI());
    }
    SetKeyboardFocus();
}
void UChainBuilderWidget::CloseMenu()
{
    bMenuOpen = false;
    SetVisibility(ESlateVisibility::Collapsed);
    if (APlayerController* PC = GetOwningPlayer())
    {
        if (PC->GetWorld() && PlayableLabMapGate::IsTerraLabMap(PC->GetWorld()->GetMapName()))
        {
            PC->bShowMouseCursor = false;
        }
        PC->SetInputMode(FInputModeGameOnly());
    }
}

FReply UChainBuilderWidget::NativeOnKeyDown(const FGeometry&, const FKeyEvent& InKeyEvent)
{
    // While open the widget has focus (OpenMenu sets GameAndUI + focus), so it
    // consumes Tab here to close. The character BindKey opens it while collapsed
    // (GameOnly). Input-mode exclusivity prevents the old double-toggle.
    if (InKeyEvent.GetKey() == EKeys::Tab)
    {
        CloseMenu();
        return FReply::Handled();
    }
    return FReply::Unhandled();
}

void UChainBuilderWidget::OnRuneClicked(int32 SlotIndex)
{
    if (!Loadout || SlotIndex < 0 || SlotIndex >= 5) return;
    const int32 Existing = Loadout->GetPendingChain().Num();
    const int32 MaxLen = FMath::Min(SlotCount, Loadout->GetMaxChainLength());
    if (Existing < MaxLen) Loadout->AddSlotToChain(SlotIndex);
}

// LOG-44 UI: socket selection and picker install (any rune, incl. TheOne/Cosmos).
void UChainBuilderWidget::OnSocketClicked(int32 SocketIndex)
{
    if (SocketIndex < 0 || SocketIndex >= SocketCount) return;
    SelectedSocket = SocketIndex;
    Refresh();
}

void UChainBuilderWidget::OnPickClicked(int32 PickerIndex)
{
    if (!Loadout) return;
    const int32 RuneCount = static_cast<int32>(StaticEnum<ERuneId>()->GetMaxEnumValue()) + 1;
    if (PickerIndex < 0 || PickerIndex >= RuneCount) return;
    Loadout->SetSlotRune(SelectedSocket, static_cast<ERuneId>(PickerIndex));
    Refresh();
}

void UChainBuilderWidget::OnApplyClicked()
{
    if (!IsApplyEnabled()) return;

    if (APawn* Pawn = GetOwningPlayerPawn())
    {
        if (URuneCasterComponent* Caster = Pawn->FindComponentByClass<URuneCasterComponent>())
        {
            if (!Caster->CastAtCursor()) return;
        }
    }
    CloseMenu();
}

void UChainBuilderWidget::OnClearClicked() { if (Loadout) Loadout->ClearChain(); }
void UChainBuilderWidget::OnChainChanged() { Refresh(); }

bool UChainBuilderWidget::IsApplyEnabled() const
{
    return Loadout && Resonance && RuneCastSpeed::ResolveSpeed(Loadout->GetPendingChain().Num(), Resonance->GetCastLimits()) != ECastSpeed::None;
}

void UChainBuilderWidget::Refresh()
{
    if (!Loadout) return;
    const TArray<FRune>& Chain = Loadout->GetPendingChain();
    const FFieldState State = Loadout->PreviewFieldState();
    const float Shock = Loadout->PreviewThermalShock();
    const ECastSpeed Speed = Resonance ? RuneCastSpeed::ResolveSpeed(Chain.Num(), Resonance->GetCastLimits()) : ECastSpeed::None;
    const FString SpeedName = StaticEnum<ECastSpeed>()->GetNameStringByValue((int64)Speed);
    const float InitialTemperature = FFieldState().Temperature;
    const float Threshold = 50.0f;
    if (PreviewText)
    {
        PreviewText->SetText(FText::FromString(FString::Printf(
            TEXT("Temperature %.1f K -> %.1f K\nEntropy %.2f\nVoid +%.2f (%d runes, %s)\nThermalShock %.0f\nFracture %s (Stone, %.0f)"),
            InitialTemperature, State.Temperature, State.Entropy,
            RuneCastSpeed::MakeCost(Speed).VoidPerRune * Chain.Num(), Chain.Num(), *SpeedName,
            Shock, Shock >= Threshold ? TEXT("YES") : TEXT("NO"), Threshold)));
    }
    for (int32 Index = 0; Index < Slots.Num(); ++Index)
    {
        if (UTextBlock* Label = Cast<UTextBlock>(Slots[Index]->GetChildAt(0)))
        {
            const FString RuneName = Chain.IsValidIndex(Index)
                ? StaticEnum<ERuneId>()->GetNameStringByValue((int64)Chain[Index].Id)
                : TEXT("Empty");
            Label->SetText(FText::FromString(FString::Printf(TEXT("%02d  %s"), Index + 1, *RuneName)));
        }
    }
    // LOG-44 UI: socket labels, selected-socket highlight, picker names.
    for (int32 Index = 0; Index < SocketLabels.Num(); ++Index)
    {
        if (SocketLabels[Index])
        {
            const FString SocketRune = StaticEnum<ERuneId>()->GetNameStringByValue((int64)Loadout->GetSlotRune(Index));
            SocketLabels[Index]->SetText(FText::FromString(FString::Printf(TEXT("%d: %s"), Index + 1, *SocketRune)));
        }
        if (SocketButtons.IsValidIndex(Index) && SocketButtons[Index])
        {
            SocketButtons[Index]->SetColorAndOpacity(Index == SelectedSocket
                ? FLinearColor(1.0f, 0.85f, 0.2f, 1.0f) : FLinearColor::White);
        }
    }
    const int32 RuneCount = static_cast<int32>(StaticEnum<ERuneId>()->GetMaxEnumValue()) + 1;
    for (int32 Index = 0; Index < PickerLabels.Num(); ++Index)
    {
        if (PickerLabels[Index] && Index < RuneCount)
        {
            PickerLabels[Index]->SetText(FText::FromString(StaticEnum<ERuneId>()->GetNameStringByValue((int64)Index)));
        }
    }
    if (ApplyButton) ApplyButton->SetIsEnabled(IsApplyEnabled());
}

void UChainBuilderWidget::OnRune0Clicked() { OnRuneClicked(0); }
void UChainBuilderWidget::OnRune1Clicked() { OnRuneClicked(1); }
void UChainBuilderWidget::OnRune2Clicked() { OnRuneClicked(2); }
void UChainBuilderWidget::OnRune3Clicked() { OnRuneClicked(3); }
void UChainBuilderWidget::OnRune4Clicked() { OnRuneClicked(4); }
void UChainBuilderWidget::OnCell0Clicked() { OnRuneClicked(0); }
void UChainBuilderWidget::OnCell1Clicked() { OnRuneClicked(1); }
void UChainBuilderWidget::OnCell2Clicked() { OnRuneClicked(2); }
void UChainBuilderWidget::OnCell3Clicked() { OnRuneClicked(3); }
void UChainBuilderWidget::OnCell4Clicked() { OnRuneClicked(4); }
void UChainBuilderWidget::OnCell5Clicked() { OnRuneClicked(0); }
void UChainBuilderWidget::OnCell6Clicked() { OnRuneClicked(1); }
void UChainBuilderWidget::OnCell7Clicked() { OnRuneClicked(2); }
void UChainBuilderWidget::OnCell8Clicked() { OnRuneClicked(3); }
void UChainBuilderWidget::OnCell9Clicked() { OnRuneClicked(4); }
void UChainBuilderWidget::OnCell10Clicked() { OnRuneClicked(0); }
void UChainBuilderWidget::OnCell11Clicked() { OnRuneClicked(1); }
void UChainBuilderWidget::OnCell12Clicked() { OnRuneClicked(2); }
void UChainBuilderWidget::OnCell13Clicked() { OnRuneClicked(3); }
void UChainBuilderWidget::OnCell14Clicked() { OnRuneClicked(4); }
// LOG-44 UI: no-arg wrappers for socket selectors and the 49 picker cells.
void UChainBuilderWidget::OnSocket0Clicked() { OnSocketClicked(0); }
void UChainBuilderWidget::OnSocket1Clicked() { OnSocketClicked(1); }
void UChainBuilderWidget::OnSocket2Clicked() { OnSocketClicked(2); }
void UChainBuilderWidget::OnSocket3Clicked() { OnSocketClicked(3); }
void UChainBuilderWidget::OnSocket4Clicked() { OnSocketClicked(4); }
void UChainBuilderWidget::OnPick0Clicked() { OnPickClicked(0); }
void UChainBuilderWidget::OnPick1Clicked() { OnPickClicked(1); }
void UChainBuilderWidget::OnPick2Clicked() { OnPickClicked(2); }
void UChainBuilderWidget::OnPick3Clicked() { OnPickClicked(3); }
void UChainBuilderWidget::OnPick4Clicked() { OnPickClicked(4); }
void UChainBuilderWidget::OnPick5Clicked() { OnPickClicked(5); }
void UChainBuilderWidget::OnPick6Clicked() { OnPickClicked(6); }
void UChainBuilderWidget::OnPick7Clicked() { OnPickClicked(7); }
void UChainBuilderWidget::OnPick8Clicked() { OnPickClicked(8); }
void UChainBuilderWidget::OnPick9Clicked() { OnPickClicked(9); }
void UChainBuilderWidget::OnPick10Clicked() { OnPickClicked(10); }
void UChainBuilderWidget::OnPick11Clicked() { OnPickClicked(11); }
void UChainBuilderWidget::OnPick12Clicked() { OnPickClicked(12); }
void UChainBuilderWidget::OnPick13Clicked() { OnPickClicked(13); }
void UChainBuilderWidget::OnPick14Clicked() { OnPickClicked(14); }
void UChainBuilderWidget::OnPick15Clicked() { OnPickClicked(15); }
void UChainBuilderWidget::OnPick16Clicked() { OnPickClicked(16); }
void UChainBuilderWidget::OnPick17Clicked() { OnPickClicked(17); }
void UChainBuilderWidget::OnPick18Clicked() { OnPickClicked(18); }
void UChainBuilderWidget::OnPick19Clicked() { OnPickClicked(19); }
void UChainBuilderWidget::OnPick20Clicked() { OnPickClicked(20); }
void UChainBuilderWidget::OnPick21Clicked() { OnPickClicked(21); }
void UChainBuilderWidget::OnPick22Clicked() { OnPickClicked(22); }
void UChainBuilderWidget::OnPick23Clicked() { OnPickClicked(23); }
void UChainBuilderWidget::OnPick24Clicked() { OnPickClicked(24); }
void UChainBuilderWidget::OnPick25Clicked() { OnPickClicked(25); }
void UChainBuilderWidget::OnPick26Clicked() { OnPickClicked(26); }
void UChainBuilderWidget::OnPick27Clicked() { OnPickClicked(27); }
void UChainBuilderWidget::OnPick28Clicked() { OnPickClicked(28); }
void UChainBuilderWidget::OnPick29Clicked() { OnPickClicked(29); }
void UChainBuilderWidget::OnPick30Clicked() { OnPickClicked(30); }
void UChainBuilderWidget::OnPick31Clicked() { OnPickClicked(31); }
void UChainBuilderWidget::OnPick32Clicked() { OnPickClicked(32); }
void UChainBuilderWidget::OnPick33Clicked() { OnPickClicked(33); }
void UChainBuilderWidget::OnPick34Clicked() { OnPickClicked(34); }
void UChainBuilderWidget::OnPick35Clicked() { OnPickClicked(35); }
void UChainBuilderWidget::OnPick36Clicked() { OnPickClicked(36); }
void UChainBuilderWidget::OnPick37Clicked() { OnPickClicked(37); }
void UChainBuilderWidget::OnPick38Clicked() { OnPickClicked(38); }
void UChainBuilderWidget::OnPick39Clicked() { OnPickClicked(39); }
void UChainBuilderWidget::OnPick40Clicked() { OnPickClicked(40); }
void UChainBuilderWidget::OnPick41Clicked() { OnPickClicked(41); }
void UChainBuilderWidget::OnPick42Clicked() { OnPickClicked(42); }
void UChainBuilderWidget::OnPick43Clicked() { OnPickClicked(43); }
void UChainBuilderWidget::OnPick44Clicked() { OnPickClicked(44); }
void UChainBuilderWidget::OnPick45Clicked() { OnPickClicked(45); }
void UChainBuilderWidget::OnPick46Clicked() { OnPickClicked(46); }
void UChainBuilderWidget::OnPick47Clicked() { OnPickClicked(47); }
void UChainBuilderWidget::OnPick48Clicked() { OnPickClicked(48); }

void UChainBuilderWidget::BindRuneButton(UButton* Button, int32 Index)
{
    if (!Button) return;
    switch (Index)
    {
    case 0: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnRune0Clicked); break;
    case 1: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnRune1Clicked); break;
    case 2: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnRune2Clicked); break;
    case 3: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnRune3Clicked); break;
    case 4: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnRune4Clicked); break;
    }
}

void UChainBuilderWidget::BindCellButton(UChainBuilderSlot* Cell, int32 Index)
{
    if (!Cell) return;
    switch (Index)
    {
    case 0: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell0Clicked); break;
    case 1: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell1Clicked); break;
    case 2: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell2Clicked); break;
    case 3: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell3Clicked); break;
    case 4: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell4Clicked); break;
    case 5: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell5Clicked); break;
    case 6: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell6Clicked); break;
    case 7: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell7Clicked); break;
    case 8: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell8Clicked); break;
    case 9: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell9Clicked); break;
    case 10: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell10Clicked); break;
    case 11: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell11Clicked); break;
    case 12: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell12Clicked); break;
    case 13: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell13Clicked); break;
    case 14: Cell->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnCell14Clicked); break;
    }
}

// LOG-44 UI: bind helpers for socket selectors and picker cells.
void UChainBuilderWidget::BindSocketButton(UButton* Button, int32 Index)
{
    if (!Button) return;
    switch (Index)
    {
    case 0: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnSocket0Clicked); break;
    case 1: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnSocket1Clicked); break;
    case 2: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnSocket2Clicked); break;
    case 3: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnSocket3Clicked); break;
    case 4: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnSocket4Clicked); break;
    }
}

void UChainBuilderWidget::BindPickButton(UButton* Button, int32 Index)
{
    if (!Button) return;
    switch (Index)
    {
    case 0: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick0Clicked); break;
    case 1: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick1Clicked); break;
    case 2: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick2Clicked); break;
    case 3: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick3Clicked); break;
    case 4: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick4Clicked); break;
    case 5: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick5Clicked); break;
    case 6: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick6Clicked); break;
    case 7: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick7Clicked); break;
    case 8: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick8Clicked); break;
    case 9: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick9Clicked); break;
    case 10: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick10Clicked); break;
    case 11: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick11Clicked); break;
    case 12: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick12Clicked); break;
    case 13: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick13Clicked); break;
    case 14: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick14Clicked); break;
    case 15: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick15Clicked); break;
    case 16: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick16Clicked); break;
    case 17: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick17Clicked); break;
    case 18: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick18Clicked); break;
    case 19: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick19Clicked); break;
    case 20: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick20Clicked); break;
    case 21: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick21Clicked); break;
    case 22: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick22Clicked); break;
    case 23: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick23Clicked); break;
    case 24: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick24Clicked); break;
    case 25: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick25Clicked); break;
    case 26: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick26Clicked); break;
    case 27: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick27Clicked); break;
    case 28: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick28Clicked); break;
    case 29: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick29Clicked); break;
    case 30: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick30Clicked); break;
    case 31: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick31Clicked); break;
    case 32: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick32Clicked); break;
    case 33: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick33Clicked); break;
    case 34: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick34Clicked); break;
    case 35: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick35Clicked); break;
    case 36: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick36Clicked); break;
    case 37: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick37Clicked); break;
    case 38: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick38Clicked); break;
    case 39: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick39Clicked); break;
    case 40: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick40Clicked); break;
    case 41: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick41Clicked); break;
    case 42: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick42Clicked); break;
    case 43: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick43Clicked); break;
    case 44: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick44Clicked); break;
    case 45: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick45Clicked); break;
    case 46: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick46Clicked); break;
    case 47: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick47Clicked); break;
    case 48: Button->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnPick48Clicked); break;
    }
}
