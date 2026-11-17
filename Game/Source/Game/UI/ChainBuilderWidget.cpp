#include "ChainBuilderWidget.h"
#include "ChainBuilderSlot.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/VerticalBox.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "GameFramework/Pawn.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneTypes.h"
#include "Runes/FieldState.h"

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
    SetIsFocusable(true);
    SetVisibility(ESlateVisibility::Collapsed);
    Refresh();
}

void UChainBuilderWidget::NativeDestruct()
{
    if (Loadout) Loadout->OnChainChanged.RemoveDynamic(this, &UChainBuilderWidget::OnChainChanged);
    Super::NativeDestruct();
}

TSharedRef<SWidget> UChainBuilderWidget::RebuildWidget()
{
    if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
    if (WidgetTree && !WidgetTree->RootWidget) BuildTree();
    return Super::RebuildWidget();
}

void UChainBuilderWidget::BuildTree()
{
    UHorizontalBox* Root = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Root"));
    WidgetTree->RootWidget = Root;
    UVerticalBox* Left = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("KnownRunes"));
    static const ERuneId KnownRunes[] = { ERuneId::Fehu, ERuneId::Isa, ERuneId::Raidho, ERuneId::Uruz, ERuneId::Gebo };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(KnownRunes); ++Index)
    {
        UButton* RuneButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), *FString::Printf(TEXT("Known%d"), Index));
        UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
        Label->SetText(FText::FromString(StaticEnum<ERuneId>()->GetNameStringByValue((int64)KnownRunes[Index])));
        RuneButton->AddChild(Label);
        BindRuneButton(RuneButton, Index);
        Left->AddChildToVerticalBox(RuneButton);
    }
    Root->AddChildToHorizontalBox(Left);
    Grid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass(), TEXT("ChainGrid"));
    for (int32 Index = 0; Index < SlotCount; ++Index)
    {
        UChainBuilderSlot* Cell = WidgetTree->ConstructWidget<UChainBuilderSlot>(UChainBuilderSlot::StaticClass(), *FString::Printf(TEXT("Slot%d"), Index));
        Cell->SetChainIndex(Index);
        Cell->AddChild(WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("CellLabel%d"), Index)));
        BindCellButton(Cell, Index);
        Grid->AddChildToUniformGrid(Cell, Index / 5, Index % 5);
        Slots.Add(Cell);
    }
    Root->AddChildToHorizontalBox(Grid);
    UVerticalBox* Right = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Preview"));
    PreviewText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PreviewText"));
    Right->AddChildToVerticalBox(PreviewText);
    ApplyButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("Apply"));
    UTextBlock* ApplyLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
    ApplyLabel->SetText(FText::FromString(TEXT("Apply")));
    ApplyButton->AddChild(ApplyLabel);
    ApplyButton->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnApplyClicked);
    Right->AddChildToVerticalBox(ApplyButton);
    UButton* Clear = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("Clear"));
    UTextBlock* ClearLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
    ClearLabel->SetText(FText::FromString(TEXT("Clear")));
    Clear->AddChild(ClearLabel);
    Clear->OnClicked.AddUniqueDynamic(this, &UChainBuilderWidget::OnClearClicked);
    Right->AddChildToVerticalBox(Clear);
    Root->AddChildToHorizontalBox(Right);
    Refresh();
}

bool UChainBuilderWidget::ToggleMenu()
{
    if (!Resonance || !Resonance->GetCastLimits().bChainMenuUnlocked) return false;
    if (bMenuOpen) CloseMenu(); else OpenMenu();
    return bMenuOpen;
}

void UChainBuilderWidget::OpenMenu() { bMenuOpen = true; SetVisibility(ESlateVisibility::Visible); Refresh(); }
void UChainBuilderWidget::CloseMenu() { bMenuOpen = false; SetVisibility(ESlateVisibility::Collapsed); }

FReply UChainBuilderWidget::NativeOnKeyDown(const FGeometry&, const FKeyEvent& Event)
{
    if (Event.GetKey() == EKeys::Tab && Resonance && Resonance->GetCastLimits().bChainMenuUnlocked)
    {
        ToggleMenu();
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
