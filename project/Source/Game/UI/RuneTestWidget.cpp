#include "RuneTestWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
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
#include "../Runes/ResonanceComponent.h"
#include "../Runes/HealthComponent.h"
#include "../Runes/RuneCastSpeed.h"
#include "../Data/RuneData.h"
#include "../Data/RuneDataRegistry.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Engine/EngineTypes.h"
#include "CollisionQueryParams.h"
#include "TimerManager.h"
#include "UObject/UObjectGlobals.h"
#include "../Materials/MaterialStateComponent.h"
#include "../Materials/MaterialProfile.h"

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
    RefreshHud();
}

URuneTestWidget* URuneTestWidget::InstallForPlayer(APlayerController* PlayerController, TSubclassOf<URuneTestWidget> WidgetClass)
{
    // ULocalPlayer path only: no local player -> no HUD. Automation attaches one
    // via NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass) + PC->SetPlayer.
    if (!PlayerController || !PlayerController->GetLocalPlayer())
    {
        return nullptr;
    }

    UClass* Class = WidgetClass ? WidgetClass.Get() : URuneTestWidget::StaticClass();
    URuneTestWidget* Widget = CreateWidget<URuneTestWidget>(PlayerController, Class);
    if (Widget)
    {
        Widget->AddToViewport();
    }
    return Widget;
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
    BindHudComponents();
    RefreshHud();

    // LOG-44 readout: periodic refresh via timer; EventTick stays forbidden.
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().SetTimer(ReadoutTimer, this, &URuneTestWidget::RefreshTargetReadout, 0.2f, true);
    }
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
    else if (WidgetTree)
    {
        // Blueprint layout (WBP_RuneHud): adopt the named panels instead of
        // building the C++ fallback tree.
        AdoptBlueprintWidgets();
    }
    UE_LOG(LogTemp, Warning, TEXT("RuneTestWidget::RebuildWidget RootWidget=%s"),
        (WidgetTree && WidgetTree->RootWidget) ? TEXT("ok") : TEXT("null"));
    return Super::RebuildWidget();
}

// LOG-44 UI: compact info-table font; unique prefix for unity blobs.
static void RuneHudSetFontSize(UTextBlock* Text, int32 Size)
{
    if (!Text)
    {
        return;
    }
    FSlateFontInfo Font = Text->GetFont();
    Font.Size = Size;
    Text->SetFont(Font);
}

static void RuneHudSetSmallFont(UTextBlock* Text)
{
    RuneHudSetFontSize(Text, 11);
}

// FEATURE-21 UI: solid dark backing for the tidy corner blocks.
static void RuneHudStylePanelBorder(UBorder* Border)
{
    if (!Border)
    {
        return;
    }
    Border->SetBrushColor(FLinearColor(0.015f, 0.02f, 0.035f, 0.72f));
}

// FEATURE-21 UI: icon with a school-colored placeholder when the presentation
// table has no texture for the rune (name text stays readable either way).
static void RuneHudApplyRuneIcon(UImage* Icon, UTexture2D* Texture, ERuneId Rune)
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

void URuneTestWidget::BuildTree()
{
    SlotLabels.Reset();
    SlotIcons.Reset();

    // FEATURE-21 UI: canvas root; display-only rune sockets top-left, compact
    // grouped state block top-right, chain tray + actions bottom-left. The Tab
    // menu is a centered overlay and never overlaps the corner blocks.
    UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
    WidgetTree->RootWidget = Canvas;

    RootBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("RootBox"));

    UHorizontalBox* TopRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TopRow"));

    UButton* SpawnButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("SpawnDummyButton"));
    SpawnButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnSpawnDummyClicked);
    UTextBlock* SpawnText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SpawnDummyText"));
    SpawnText->SetText(FText::FromString(TEXT("Spawn Dummy")));
    RuneHudSetFontSize(SpawnText, 10);
    SpawnButton->AddChild(SpawnText);
    TopRow->AddChildToHorizontalBox(SpawnButton)->SetPadding(FMargin(4.0f, 2.0f));

    UButton* CastButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("CastButton"));
    CastButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnCastClicked);
    UTextBlock* CastText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CastText"));
    CastText->SetText(FText::FromString(TEXT("Cast")));
    RuneHudSetFontSize(CastText, 10);
    CastButton->AddChild(CastText);
    TopRow->AddChildToHorizontalBox(CastButton)->SetPadding(FMargin(4.0f, 2.0f));

    UButton* ClearButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ClearButton"));
    ClearButton->OnClicked.AddDynamic(this, &URuneTestWidget::OnClearClicked);
    UTextBlock* ClearText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ClearText"));
    ClearText->SetText(FText::FromString(TEXT("Clear")));
    RuneHudSetFontSize(ClearText, 10);
    ClearButton->AddChild(ClearText);
    TopRow->AddChildToHorizontalBox(ClearButton)->SetPadding(FMargin(4.0f, 2.0f));

    // FEATURE-21 UI: five display-only sockets in a top-left row, each a neat
    // square with the rune icon and its name below. Rune selection/change lives
    // exclusively in the Tab picker (SetSlotRune); no [-]/[+] controls here.
    UHorizontalBox* SocketBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("SocketBox"));

    for (int32 SlotIndex = 0; SlotIndex < kSlotCount; ++SlotIndex)
    {
        UImage* Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(),
            *FString::Printf(TEXT("Slot%dIcon"), SlotIndex + 1));
        Icon->SetDesiredSizeOverride(FVector2D(32.0f, 32.0f));

        UTextBlock* SlotLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),
            *FString::Printf(TEXT("Slot%dLabel"), SlotIndex + 1));
        RuneHudSetFontSize(SlotLabel, 8);
        SlotLabel->SetMinDesiredWidth(44.0f);
        SlotLabel->SetJustification(ETextJustify::Center);
        SlotLabel->SetAutoWrapText(true);
        SlotLabel->SetWrapTextAt(44.0f);

        UVerticalBox* Cell = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(),
            *FString::Printf(TEXT("SlotCell%d"), SlotIndex + 1));
        Cell->AddChildToVerticalBox(Icon)->SetHorizontalAlignment(HAlign_Center);
        Cell->AddChildToVerticalBox(SlotLabel)->SetHorizontalAlignment(HAlign_Center);

        UBorder* Frame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(),
            *FString::Printf(TEXT("SlotFrame%d"), SlotIndex + 1));
        RuneHudStylePanelBorder(Frame);
        Frame->SetPadding(FMargin(3.0f));
        Frame->SetContent(Cell);

        USizeBox* CellBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),
            *FString::Printf(TEXT("SlotBox%d"), SlotIndex + 1));
        CellBox->SetMinDesiredWidth(52.0f);
        CellBox->SetMinDesiredHeight(58.0f);
        CellBox->AddChild(Frame);

        SocketBox->AddChildToHorizontalBox(CellBox)->SetPadding(FMargin(2.0f, 0.0f));

        SlotIcons.Add(Icon);
        SlotLabels.Add(SlotLabel);
    }

    // FEATURE-21 UI: bottom-left cast tray — queued chain + fracture warning,
    // then the action buttons. The full field preview lives in the Tab menu.
    UVerticalBox* CastBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CastBox"));

    UHorizontalBox* ChainRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ChainRow"));
    UTextBlock* ChainCaption = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ChainCaption"));
    ChainCaption->SetText(FText::FromString(TEXT("Chain: ")));
    ChainText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ChainText"));
    RuneHudSetFontSize(ChainCaption, 10);
    RuneHudSetFontSize(ChainText, 10);
    ChainRow->AddChildToHorizontalBox(ChainCaption);
    ChainRow->AddChildToHorizontalBox(ChainText);
    CastBox->AddChildToVerticalBox(ChainRow)->SetPadding(FMargin(0.0f, 1.0f));

    UHorizontalBox* ShockRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ShockRow"));
    UTextBlock* ShockCaption = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ShockCaption"));
    ShockCaption->SetText(FText::FromString(TEXT("Shock:  ")));
    ShockText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ShockText"));
    RuneHudSetFontSize(ShockCaption, 9);
    RuneHudSetFontSize(ShockText, 9);
    ShockRow->AddChildToHorizontalBox(ShockCaption);
    ShockRow->AddChildToHorizontalBox(ShockText);
    CastBox->AddChildToVerticalBox(ShockRow)->SetPadding(FMargin(0.0f, 1.0f));

    CastBox->AddChildToVerticalBox(TopRow)->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 0.0f));

    BuildHudPanels();

    UBorder* StateFrame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("StateFrame"));
    RuneHudStylePanelBorder(StateFrame);
    StateFrame->SetPadding(FMargin(10.0f, 8.0f));
    StateFrame->SetContent(RootBox);

    // FEATURE-21 UI anchors: sockets top-left, state block top-right, cast tray
    // bottom-left — all clear of the centered Tab menu overlay.
    UCanvasPanelSlot* SocketSlot = Canvas->AddChildToCanvas(SocketBox);
    SocketSlot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
    SocketSlot->SetAlignment(FVector2D(0.0f, 0.0f));
    SocketSlot->SetPosition(FVector2D(16.0f, 16.0f));
    SocketSlot->SetAutoSize(true);

    UCanvasPanelSlot* StateSlot = Canvas->AddChildToCanvas(StateFrame);
    StateSlot->SetAnchors(FAnchors(1.0f, 0.0f, 1.0f, 0.0f));
    StateSlot->SetAlignment(FVector2D(1.0f, 0.0f));
    StateSlot->SetPosition(FVector2D(-16.0f, 16.0f));
    StateSlot->SetAutoSize(true);

    UCanvasPanelSlot* CastSlot = Canvas->AddChildToCanvas(CastBox);
    CastSlot->SetAnchors(FAnchors(0.0f, 1.0f, 0.0f, 1.0f));
    CastSlot->SetAlignment(FVector2D(0.0f, 1.0f));
    CastSlot->SetPosition(FVector2D(16.0f, -16.0f));
    CastSlot->SetAutoSize(true);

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
    UnbindHudComponents();
    // LOG-44 readout: stop the periodic refresh.
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(ReadoutTimer);
    }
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
    RefreshHud();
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
        for (int32 Index = 0; Index < SlotLabels.Num(); ++Index)
        {
            if (SlotLabels[Index])
            {
                SlotLabels[Index]->SetText(FText::FromString(TEXT("-")));
            }
            if (SlotIcons.IsValidIndex(Index))
            {
                RuneHudApplyRuneIcon(SlotIcons[Index], nullptr, ERuneId::Fehu);
            }
        }
        return;
    }

    for (int32 Index = 0; Index < kSlotCount; ++Index)
    {
        const ERuneId SlotRune = Loadout->GetSlotRune(Index);
        if (SlotIcons.IsValidIndex(Index))
        {
            RuneHudApplyRuneIcon(SlotIcons[Index],
                PresentationCaster ? PresentationCaster->GetRuneIcon(SlotRune) : nullptr, SlotRune);
        }
        if (SlotLabels.IsValidIndex(Index) && SlotLabels[Index])
        {
            SlotLabels[Index]->SetText(FText::FromString(
                StaticEnum<ERuneId>()->GetNameStringByValue((int64)SlotRune)));
        }
    }
}

void URuneTestWidget::BuildHudPanels()
{
    if (!RootBox || !WidgetTree)
    {
        return;
    }

    // FEATURE-21 UI: one tidy grouped block — resources, status, target readout.
    auto AddCaption = [this](const TCHAR* Name, const TCHAR* Label)
    {
        UTextBlock* Caption = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
        Caption->SetText(FText::FromString(Label));
        RuneHudSetFontSize(Caption, 9);
        Caption->SetColorAndOpacity(FLinearColor(0.62f, 0.66f, 0.72f));
        RootBox->AddChildToVerticalBox(Caption)->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 1.0f));
    };

    auto AddPanel = [this](const TCHAR* Name, TObjectPtr<UTextBlock>& OutText)
    {
        OutText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
        RuneHudSetSmallFont(OutText);
        RootBox->AddChildToVerticalBox(OutText)->SetPadding(FMargin(0.0f, 1.0f));
    };

    AddCaption(TEXT("ResourcesCaption"), TEXT("Resources"));
    AddPanel(TEXT("ResonanceText"), ResonanceText);
    AddPanel(TEXT("MagicText"), MagicText);
    AddPanel(TEXT("VoidText"), VoidText);

    AddCaption(TEXT("StatusCaption"), TEXT("Status"));
    AddPanel(TEXT("HpText"), HpText);
    AddPanel(TEXT("SpeedText"), SpeedText);
    AddPanel(TEXT("SchoolText"), SchoolText);

    TargetReadoutText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TargetReadoutText"));
    TargetReadoutText->SetText(FText::FromString(TEXT("Target: —")));
    RuneHudSetSmallFont(TargetReadoutText);
    RootBox->AddChildToVerticalBox(TargetReadoutText)->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 0.0f));

    RefreshSchool();
}

void URuneTestWidget::AdoptBlueprintWidgets()
{
    if (!WidgetTree)
    {
        return;
    }

    auto Adopt = [this](const TCHAR* Name, TObjectPtr<UTextBlock>& OutText)
    {
        if (UTextBlock* Found = WidgetTree->FindWidget<UTextBlock>(Name))
        {
            OutText = Found;
        }
    };

    Adopt(TEXT("ResonanceText"), ResonanceText);
    Adopt(TEXT("MagicText"), MagicText);
    Adopt(TEXT("VoidText"), VoidText);
    Adopt(TEXT("HpText"), HpText);
    Adopt(TEXT("SpeedText"), SpeedText);
    Adopt(TEXT("SchoolText"), SchoolText);
    Adopt(TEXT("ChainText"), ChainText);
    Adopt(TEXT("ShockText"), ShockText);
    Adopt(TEXT("FieldStateText"), FieldStateText);
    Adopt(TEXT("TargetReadoutText"), TargetReadoutText); // LOG-44 readout

    SlotLabels.Reset();
    for (int32 Index = 0; Index < kSlotCount; ++Index)
    {
        SlotLabels.Add(WidgetTree->FindWidget<UTextBlock>(*FString::Printf(TEXT("Slot%dLabel"), Index + 1)));
    }
}

void URuneTestWidget::BindHudComponents()
{
    APawn* Pawn = GetOwningPlayerPawn();
    if (!Pawn)
    {
        return;
    }

    if (!HudResonance)
    {
        HudResonance = Pawn->FindComponentByClass<UResonanceComponent>();
    }
    if (HudResonance)
    {
        HudResonance->OnOverload.AddUniqueDynamic(this, &URuneTestWidget::OnResonanceOverload);
        HudResonance->OnResonanceChanged.AddUniqueDynamic(this, &URuneTestWidget::OnResonanceChanged);
    }

    if (!HudHealth)
    {
        HudHealth = Pawn->FindComponentByClass<UHealthComponent>();
    }
    if (HudHealth)
    {
        HudHealth->OnDamaged.AddUniqueDynamic(this, &URuneTestWidget::OnHealthDamaged);
        HudHealth->OnHealed.AddUniqueDynamic(this, &URuneTestWidget::OnHealthHealed);
        HudHealth->OnDeath.AddUniqueDynamic(this, &URuneTestWidget::OnHealthDeath);
    }
}

void URuneTestWidget::UnbindHudComponents()
{
    if (HudResonance)
    {
        HudResonance->OnOverload.RemoveDynamic(this, &URuneTestWidget::OnResonanceOverload);
        HudResonance->OnResonanceChanged.RemoveDynamic(this, &URuneTestWidget::OnResonanceChanged);
        HudResonance = nullptr;
    }
    if (HudHealth)
    {
        HudHealth->OnDamaged.RemoveDynamic(this, &URuneTestWidget::OnHealthDamaged);
        HudHealth->OnHealed.RemoveDynamic(this, &URuneTestWidget::OnHealthHealed);
        HudHealth->OnDeath.RemoveDynamic(this, &URuneTestWidget::OnHealthDeath);
        HudHealth = nullptr;
    }
}

void URuneTestWidget::OnResonanceOverload(const FResonanceOverloadRecord&)
{
    RefreshHud();
}

void URuneTestWidget::OnHealthDamaged(float)
{
    RefreshHud();
}

void URuneTestWidget::OnHealthDeath()
{
    RefreshHud();
}

void URuneTestWidget::OnResonanceChanged()
{
    RefreshHud();
}

void URuneTestWidget::OnHealthHealed(float)
{
    RefreshHud();
}

void URuneTestWidget::RefreshHud()
{
    if (HudResonance)
    {
        if (ResonanceText)
        {
            ResonanceText->SetText(FText::FromString(FString::Printf(
                TEXT("Resonance: %.0f"),
                HudResonance->GetCurrentChannel())));
        }
        if (MagicText)
        {
            MagicText->SetText(FText::FromString(FString::Printf(
                TEXT("Magic: %.0f"),
                HudResonance->GetPractice())));
        }
        if (VoidText)
        {
            const float VoidEnergy = HudResonance->GetVoidEnergy();
            VoidText->SetText(FText::FromString(FString::Printf(
                TEXT("Void: %.1f / %.0f"),
                VoidEnergy, RuneTuning::Resonance_VoidMax)));
            VoidText->SetColorAndOpacity(VoidEnergy > kVoidHighlightThreshold
                ? FLinearColor::Red : FLinearColor::White);
        }
    }

    if (HudHealth && HpText)
    {
        HpText->SetText(FText::FromString(FString::Printf(
            TEXT("HP: %.0f / %.0f"), HudHealth->GetHealth(), HudHealth->MaxHealth)));
    }

    if (SpeedText)
    {
        ECastSpeed Speed = ECastSpeed::None;
        if (Loadout && HudResonance)
        {
            Speed = RuneCastSpeed::ResolveSpeed(Loadout->GetPendingChain().Num(), HudResonance->GetCastLimits());
        }
        SpeedText->SetText(FText::FromString(FString::Printf(
            TEXT("Speed: %s"), *StaticEnum<ECastSpeed>()->GetNameStringByValue((int64)Speed))));
    }

    RefreshSchool();
    RefreshTargetReadout(); // LOG-44 readout: on-demand update
}

// LOG-44 readout: what the crosshair points at (material/phase/temperature/fire).
void URuneTestWidget::RefreshTargetReadout()
{
    if (!TargetReadoutText)
    {
        return;
    }

    const FText NoTarget = FText::FromString(TEXT("Target: —"));

    APawn* Pawn = GetOwningPlayerPawn();
    APlayerController* PC = GetOwningPlayer();
    UWorld* World = GetWorld();
    if (!Pawn || !PC || !World)
    {
        TargetReadoutText->SetText(NoTarget);
        return;
    }

    FVector CamLoc;
    FRotator CamRot;
    PC->GetPlayerViewPoint(CamLoc, CamRot);

    FCollisionQueryParams Params;
    Params.AddIgnoredActor(Pawn);

    FHitResult Hit;
    const FVector TraceEnd = CamLoc + CamRot.Vector() * 5000.0f;
    if (!World->LineTraceSingleByChannel(Hit, CamLoc, TraceEnd, ECC_Visibility, Params) || !Hit.GetActor())
    {
        TargetReadoutText->SetText(NoTarget);
        return;
    }

    AActor* Target = Hit.GetActor();
    if (const UMaterialStateComponent* State = Target->FindComponentByClass<UMaterialStateComponent>())
    {
        const FString PhaseName = StaticEnum<EMaterialPhase>()->GetNameStringByValue((int64)State->GetPhase());
        // LOG-44: show the gradual solid fraction so partial freezing/melting is visible.
        const FString FractionInfo = State->Profile.bIsFreezable
            ? FString::Printf(TEXT(" | ice %.0f%%"), State->Profile.SolidFraction * 100.f)
            : FString(TEXT(""));
        TargetReadoutText->SetText(FText::FromString(FString::Printf(
            TEXT("Target: %s | %s | %.0fK | %s%s"),
            *State->Profile.MaterialName.ToString(),
            *PhaseName,
            State->Profile.Temperature_K,
            State->bIsBurning ? TEXT("BURNING") : TEXT("not burning"),
            *FractionInfo)));
        return;
    }

    TargetReadoutText->SetText(FText::FromString(FString::Printf(
        TEXT("Target: %s (no material)"), *Target->GetName())));
}

void URuneTestWidget::RefreshSchool()
{
    if (!SchoolText)
    {
        return;
    }

    bool bHasLead = false;
    ERuneId LeadRune = ERuneId::Fehu;
    if (Loadout)
    {
        const TArray<FRune>& Chain = Loadout->GetPendingChain();
        if (Chain.Num() > 0)
        {
            LeadRune = Chain[0].Id;
            bHasLead = true;
        }
    }

    if (!bHasLead)
    {
        SchoolText->SetText(FText::FromString(TEXT("School: -")));
        SchoolText->SetColorAndOpacity(FLinearColor::White);
        return;
    }

    const URuneData* Data = URuneDataRegistry::GetRuneData(LeadRune);
    if (!Data)
    {
        SchoolText->SetText(FText::FromString(TEXT("School: ?")));
        SchoolText->SetColorAndOpacity(FLinearColor::White);
        return;
    }

    const FString SchoolName = StaticEnum<EElement>()->GetNameStringByValue((int64)Data->Element);
    FString Label = FString::Printf(TEXT("School: %s"), *SchoolName);
    const FString TrueName = Data->TrueName.ToString();
    if (!TrueName.IsEmpty())
    {
        Label += FString::Printf(TEXT(" (%s)"), *TrueName);
    }
    SchoolText->SetText(FText::FromString(Label));
    SchoolText->SetColorAndOpacity(SchoolColorForElement(Data->Element));
}

FLinearColor URuneTestWidget::SchoolColorForElement(EElement Element)
{
    // UI-owned presentation mapping (school -> color); names come from EElement
    // reflection in RefreshSchool.
    switch (Element)
    {
    case EElement::Fire:      return FLinearColor(1.00f, 0.35f, 0.10f);
    case EElement::Ice:       return FLinearColor(0.55f, 0.80f, 1.00f);
    case EElement::Motion:    return FLinearColor(1.00f, 0.85f, 0.20f);
    case EElement::Life:      return FLinearColor(0.30f, 0.90f, 0.35f);
    case EElement::Death:     return FLinearColor(0.60f, 0.20f, 0.80f);
    case EElement::Gravity:   return FLinearColor(0.45f, 0.45f, 0.60f);
    case EElement::Knowledge: return FLinearColor(0.30f, 0.85f, 0.90f);
    case EElement::Space:     return FLinearColor(0.50f, 0.40f, 1.00f);
    case EElement::Chaos:     return FLinearColor(1.00f, 0.25f, 0.70f);
    case EElement::Order:     return FLinearColor(0.95f, 0.90f, 0.60f);
    case EElement::Time:      return FLinearColor(0.40f, 0.75f, 0.65f);
    case EElement::Illusion:  return FLinearColor(0.85f, 0.60f, 1.00f);
    case EElement::Blood:     return FLinearColor(0.75f, 0.10f, 0.15f);
    case EElement::Nature:    return FLinearColor(0.50f, 0.75f, 0.30f);
    case EElement::Memory:    return FLinearColor(0.70f, 0.65f, 0.90f);
    case EElement::Wind:      return FLinearColor(0.75f, 0.95f, 0.95f);
    case EElement::None:
    default:                  return FLinearColor::White;
    }
}
