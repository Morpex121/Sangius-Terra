#include "RuneTestWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/SWidget.h"
#include "../Runes/RuneCasterComponent.h"
#include "../Runes/RuneLoadoutComponent.h"
#include "../Runes/FieldState.h"

void URuneTestWidget::BindLoadout(URuneLoadoutComponent* InLoadout)
{
    if (Loadout)
    {
        Loadout->OnChainChanged.RemoveDynamic(this, &URuneTestWidget::OnChainChanged);
    }

    Loadout = InLoadout;

    if (Loadout)
    {
        Loadout->OnChainChanged.AddDynamic(this, &URuneTestWidget::OnChainChanged);
    }

    RefreshSlotLabels();
    RebuildChainDisplay();
}

void URuneTestWidget::NativeConstruct()
{
    Super::NativeConstruct();

    if (!Loadout)
    {
        APawn* Owner = GetOwningPlayerPawn();
        if (Owner)
        {
            Loadout = Owner->FindComponentByClass<URuneLoadoutComponent>();
        }
    }

    if (Loadout)
    {
        Loadout->OnChainChanged.AddDynamic(this, &URuneTestWidget::OnChainChanged);
    }

    UE_LOG(LogTemp, Warning, TEXT("RuneTestWidget::NativeConstruct Loadout=%s"),
        Loadout ? TEXT("ok") : TEXT("null"));

    if (APawn* Pawn = GetOwningPlayerPawn())
    {
        PresentationCaster = Pawn->FindComponentByClass<URuneCasterComponent>();
        if (PresentationCaster)
        {
            PresentationCaster->OnPresentationReady.AddUniqueDynamic(this, &URuneTestWidget::OnPresentationReady);
        }
    }
    RefreshSlotLabels();
    RebuildChainDisplay();
    RefreshFieldState();
}

TSharedRef<SWidget> URuneTestWidget::RebuildWidget()
{
    if (!WidgetTree)
    {
        WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
    }
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        BuildTree();
    }
    UE_LOG(LogTemp, Warning, TEXT("RuneTestWidget::RebuildWidget RootWidget=%s"),
        (WidgetTree && WidgetTree->RootWidget) ? TEXT("ok") : TEXT("null"));
    return Super::RebuildWidget();
}

void URuneTestWidget::BuildTree()
{
    SlotLabels.Reset();
    SlotIcons.Reset();

    RootBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("RootBox"));
    WidgetTree->RootWidget = RootBox;

    UHorizontalBox* TopRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TopRow"));

    UButton* SpawnButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("SpawnDummyButton"));
    SpawnButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSpawnDummyClicked);
    UTextBlock* SpawnText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SpawnDummyText"));
    SpawnText->SetText(FText::FromString(TEXT("Spawn Dummy")));
    SpawnButton->AddChild(SpawnText);
    TopRow->AddChildToHorizontalBox(SpawnButton)->SetPadding(FMargin(4.0f, 2.0f));

    UButton* CastButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("CastButton"));
    CastButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnCastClicked);
    UTextBlock* CastText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CastText"));
    CastText->SetText(FText::FromString(TEXT("Cast")));
    CastButton->AddChild(CastText);
    TopRow->AddChildToHorizontalBox(CastButton)->SetPadding(FMargin(4.0f, 2.0f));

    UButton* ClearButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ClearButton"));
    ClearButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnClearClicked);
    UTextBlock* ClearText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ClearText"));
    ClearText->SetText(FText::FromString(TEXT("Clear")));
    ClearButton->AddChild(ClearText);
    TopRow->AddChildToHorizontalBox(ClearButton)->SetPadding(FMargin(4.0f, 2.0f));

    RootBox->AddChildToVerticalBox(TopRow)->SetPadding(FMargin(4.0f));

    for (int32 SlotIndex = 0; SlotIndex < kSlotCount; ++SlotIndex)
    {
        UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(),
            *FString::Printf(TEXT("SlotRow%d"), SlotIndex + 1));

        UButton* MinusButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(),
            *FString::Printf(TEXT("Slot%dMinus"), SlotIndex + 1));
        UTextBlock* MinusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),
            *FString::Printf(TEXT("Slot%dMinusText"), SlotIndex + 1));
        MinusText->SetText(FText::FromString(TEXT("[-]")));
        MinusButton->AddChild(MinusText);

        UTextBlock* SlotLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),
            *FString::Printf(TEXT("Slot%dLabel"), SlotIndex + 1));
        SlotLabel->SetMinDesiredWidth(96.0f);

        UButton* PlusButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(),
            *FString::Printf(TEXT("Slot%dPlus"), SlotIndex + 1));
        UTextBlock* PlusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),
            *FString::Printf(TEXT("Slot%dPlusText"), SlotIndex + 1));
        PlusText->SetText(FText::FromString(TEXT("[+]")));
        PlusButton->AddChild(PlusText);

        switch (SlotIndex)
        {
        case 0:
            MinusButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSlot1Minus);
            PlusButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSlot1Plus);
            break;
        case 1:
            MinusButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSlot2Minus);
            PlusButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSlot2Plus);
            break;
        case 2:
            MinusButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSlot3Minus);
            PlusButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSlot3Plus);
            break;
        case 3:
            MinusButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSlot4Minus);
            PlusButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSlot4Plus);
            break;
        case 4:
            MinusButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSlot5Minus);
            PlusButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSlot5Plus);
            break;
        default:
            break;
        }

        UImage* Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(),
            *FString::Printf(TEXT("Slot%dIcon"), SlotIndex + 1));
        Icon->SetDesiredSizeOverride(FVector2D(40.0f, 40.0f));
        Row->AddChildToHorizontalBox(Icon)->SetPadding(FMargin(2.0f));
        SlotIcons.Add(Icon);

        Row->AddChildToHorizontalBox(MinusButton)->SetPadding(FMargin(2.0f));
        Row->AddChildToHorizontalBox(SlotLabel)->SetPadding(FMargin(8.0f, 4.0f));
        Row->AddChildToHorizontalBox(PlusButton)->SetPadding(FMargin(2.0f));

        RootBox->AddChildToVerticalBox(Row)->SetPadding(FMargin(4.0f));

        SlotLabels.Add(SlotLabel);
    }

    UHorizontalBox* ChainRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ChainRow"));
    UTextBlock* ChainCaption = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ChainCaption"));
    ChainCaption->SetText(FText::FromString(TEXT("Chain: ")));
    ChainText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ChainText"));
    ChainRow->AddChildToHorizontalBox(ChainCaption);
    ChainRow->AddChildToHorizontalBox(ChainText);
    RootBox->AddChildToVerticalBox(ChainRow)->SetPadding(FMargin(4.0f));

    UHorizontalBox* ShockRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ShockRow"));
    UTextBlock* ShockCaption = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ShockCaption"));
    ShockCaption->SetText(FText::FromString(TEXT("Shock:  ")));
    ShockText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ShockText"));
    ShockRow->AddChildToHorizontalBox(ShockCaption);
    ShockRow->AddChildToHorizontalBox(ShockText);
    RootBox->AddChildToVerticalBox(ShockRow)->SetPadding(FMargin(4.0f));

    UHorizontalBox* FieldRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("FieldRow"));
    UTextBlock* FieldCaption = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FieldCaption"));
    FieldCaption->SetText(FText::FromString(TEXT("Field: ")));
    FieldStateText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FieldStateText"));
    FieldRow->AddChildToHorizontalBox(FieldCaption);
    FieldRow->AddChildToHorizontalBox(FieldStateText);
    RootBox->AddChildToVerticalBox(FieldRow)->SetPadding(FMargin(4.0f));

    RefreshSlotLabels();
    RebuildChainDisplay();
}

void URuneTestWidget::NativeDestruct()
{
    if (Loadout)
    {
        Loadout->OnChainChanged.RemoveDynamic(this, &URuneTestWidget::OnChainChanged);
    }

    if (PresentationCaster)
    {
        PresentationCaster->OnPresentationReady.RemoveDynamic(this, &URuneTestWidget::OnPresentationReady);
    }
    PresentationCaster = nullptr;
    Super::NativeDestruct();
}

void URuneTestWidget::OnPresentationReady()
{
    RefreshSlotLabels();
}

void URuneTestWidget::OnChainChanged()
{
    RefreshSlotLabels();
    RebuildChainDisplay();
}

void URuneTestWidget::OnSpawnDummyClicked()
{
    if (Loadout)
    {
        Loadout->SpawnDummyInFront();
    }
}

void URuneTestWidget::OnCastClicked()
{
    APawn* Owner = GetOwningPlayerPawn();
    if (Owner)
    {
        URuneCasterComponent* Caster = Owner->FindComponentByClass<URuneCasterComponent>();
        if (Caster)
        {
            Caster->CastAtCursor();
        }
    }
}

void URuneTestWidget::OnClearClicked()
{
    if (Loadout)
    {
        Loadout->ClearChain();
    }
}

void URuneTestWidget::SlotStep(int32 SlotIndex, int32 Delta)
{
    if (Loadout)
    {
        Loadout->CycleSlotRune(SlotIndex, Delta);
    }
}

void URuneTestWidget::OnSlot1Minus() { SlotStep(0, -1); }
void URuneTestWidget::OnSlot1Plus() { SlotStep(0, +1); }
void URuneTestWidget::OnSlot2Minus() { SlotStep(1, -1); }
void URuneTestWidget::OnSlot2Plus() { SlotStep(1, +1); }
void URuneTestWidget::OnSlot3Minus() { SlotStep(2, -1); }
void URuneTestWidget::OnSlot3Plus() { SlotStep(2, +1); }
void URuneTestWidget::OnSlot4Minus() { SlotStep(3, -1); }
void URuneTestWidget::OnSlot4Plus() { SlotStep(3, +1); }
void URuneTestWidget::OnSlot5Minus() { SlotStep(4, -1); }
void URuneTestWidget::OnSlot5Plus() { SlotStep(4, +1); }

void URuneTestWidget::RebuildChainDisplay()
{
    if (!Loadout)
    {
        if (ChainText)
        {
            ChainText->SetText(FText::FromString(TEXT("(no loadout)")));
        }
        if (ShockText)
        {
            ShockText->SetText(FText::FromString(TEXT("-")));
        }
        return;
    }

    FString ChainStr;
    for (const FRune& Rune : Loadout->GetPendingChain())
    {
        ChainStr += FString::Printf(TEXT("[%s]"),
            *StaticEnum<ERuneId>()->GetNameStringByValue((int64)Rune.Id));
    }

    if (ChainText)
    {
        ChainText->SetText(FText::FromString(ChainStr));
    }

    if (ShockText)
    {
        ShockText->SetText(FText::FromString(FString::Printf(
            TEXT("ThermalShock (Stone) = %.1f"), Loadout->PreviewThermalShock())));
    }

    RefreshFieldState();
}

void URuneTestWidget::RefreshFieldState()
{
    if (!Loadout)
    {
        if (FieldStateText)
        {
            FieldStateText->SetText(FText::FromString(TEXT("(no loadout)")));
        }
        return;
    }

    const FFieldState S = Loadout->PreviewFieldState();
    const FString Str = FString::Printf(
        TEXT("T=%.1f | Light=%.1f | Entropy=%.2f | Life=%.2f | Death=%.2f")
        TEXT(" | Void=%.2f | Charge=%.1f | Mem=%.2f"),
        S.Temperature, S.LightFlux, S.Entropy, S.LifeForce, S.DeathForce,
        S.Void, S.Charge, S.Memory);

    if (FieldStateText)
    {
        FieldStateText->SetText(FText::FromString(Str));
    }
}

void URuneTestWidget::RefreshSlotLabels()
{
    if (!Loadout)
    {
        for (UTextBlock* Label : SlotLabels)
        {
            if (Label)
            {
                Label->SetText(FText::FromString(TEXT("-")));
            }
        }
        return;
    }

    for (int32 Index = 0; Index < kSlotCount; ++Index)
    {
        if (SlotIcons.IsValidIndex(Index) && SlotIcons[Index])
        {
            SlotIcons[Index]->SetBrushFromTexture(PresentationCaster ?
                PresentationCaster->GetRuneIcon(Loadout->GetSlotRune(Index)) : nullptr);
        }
        if (SlotLabels.IsValidIndex(Index) && SlotLabels[Index])
        {
            SlotLabels[Index]->SetText(FText::FromString(
                StaticEnum<ERuneId>()->GetNameStringByValue((int64)Loadout->GetSlotRune(Index))));
        }
    }
}
