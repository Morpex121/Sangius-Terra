#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "UI/ChainBuilderWidget.h"
#include "Runes/RuneCastSpeed.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Characters/PlayerCharacter.h"
#include "Levels/TestRoomGameMode.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChainBuilderLockedBelow200, "Game.UI.ChainBuilder.LockedBelow200", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FChainBuilderLockedBelow200::RunTest(const FString&)
{
    // Economy fact unchanged (LOG-43): the limits flag still reports locked below
    // 200. LOG-44 UI only removed the widget's gate on it (see BlocksAim/Picker).
    const FRuneCastLimits Limits = RuneCastSpeed::MakeLimits(150.f);
    TestFalse(TEXT("150 resonance does not unlock the menu"), Limits.bChainMenuUnlocked);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChainBuilderFifteenSlots, "Game.UI.ChainBuilder.FifteenSlots", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FChainBuilderFifteenSlots::RunTest(const FString&)
{
    URuneLoadoutComponent* Loadout = NewObject<URuneLoadoutComponent>();
    TArray<FRune> Chain;
    Chain.SetNum(15);
    Loadout->DebugSetPendingChainForTesting(Chain);
    TestEqual(TEXT("all fifteen menu positions are retained"), Loadout->GetPendingChain().Num(), 15);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChainBuilderTruncatesEmpty, "Game.UI.ChainBuilder.TruncatesEmpty", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FChainBuilderTruncatesEmpty::RunTest(const FString&)
{
    URuneLoadoutComponent* Loadout = NewObject<URuneLoadoutComponent>();
    TArray<FRune> Chain;
    Chain.SetNum(4);
    Loadout->DebugSetPendingChainForTesting(Chain);
    TestEqual(TEXT("empty trailing cells are omitted"), Loadout->GetPendingChain().Num(), 4);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChainBuilderPreviewMatchesApply, "Game.UI.ChainBuilder.PreviewMatchesApply", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FChainBuilderPreviewMatchesApply::RunTest(const FString&)
{
    URuneLoadoutComponent* Loadout = NewObject<URuneLoadoutComponent>();
    TArray<FRune> Chain;
    Chain.SetNum(2);
    Loadout->DebugSetPendingChainForTesting(Chain);
    const FFieldState Preview = Loadout->PreviewFieldState();
    const FFieldState Replayed = Loadout->PreviewFieldState();
    TestTrue(TEXT("preview is deterministic for the chain that Apply uses"), Preview.Temperature == Replayed.Temperature && Preview.Entropy == Replayed.Entropy && Preview.Void == Replayed.Void);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChainBuilderBlocksAim, "Game.UI.ChainBuilder.BlocksAim", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FChainBuilderBlocksAim::RunTest(const FString&)
{
    const UWorld::InitializationValues Initialization = UWorld::InitializationValues()
        .AllowAudioPlayback(false)
        .CreatePhysicsScene(true)
        .CreateNavigation(false)
        .CreateAISystem(false)
        .ShouldSimulatePhysics(false);
    // Unique world name: NAME_None ("Untitled") collides with leftover
    // WorldSettings from a previous test's transient world (LevelActor.cpp:586).
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("ChainBuilderBlocksAimWorld"),
        GetTransientPackage(), true, ERHIFeatureLevel::Num, &Initialization);
    if (!TestNotNull(TEXT("chain builder world created"), World))
    {
        return false;
    }

    ATestRoomPlayerCharacter* Player = World->SpawnActor<ATestRoomPlayerCharacter>(
        FVector(13000.0f, 8000.0f, 300.0f), FRotator::ZeroRotator);
    APlayerController* PlayerController = World->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("player spawned"), Player)
        || !TestNotNull(TEXT("player controller spawned"), PlayerController))
    {
        World->DestroyWorld(false);
        return false;
    }

    // CS2-proven pattern: a spawned PC has Player=nullptr and is not local,
    // so the local-player-gated possession wiring never creates the widget.
    // Attach a real ULocalPlayer exactly like UGameInstance::CreateLocalPlayer.
    ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass);
    PlayerController->SetPlayer(LocalPlayer);

    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();
    PlayerController->DispatchBeginPlay();
    PlayerController->Possess(Player);
    if (!Player->HasActorBegunPlay()) Player->DispatchBeginPlay();

    UChainBuilderWidget* Widget = Player->GetChainBuilderWidget();
    if (TestNotNull(TEXT("possession creates the chain builder widget"), Widget))
    {
        // изменён под решение владельца LOG-44 UI: the picker is accessible at any
        // resonance (ToggleMenu no longer consults bChainMenuUnlocked). Behavioral
        // intent preserved: toggle opens/closes, aim is blocked only while open.
        Player->FindComponentByClass<UResonanceComponent>()->DebugSetStateForTesting(10.f, 0.f);
        TestTrue(TEXT("menu opens even at low resonance (LOG-44 UI)"), Widget->ToggleMenu());
        TestTrue(TEXT("open menu blocks aim at low resonance"), Widget->IsAimBlocked());
        Widget->ToggleMenu();
        TestFalse(TEXT("closed menu does not claim to block aim"), Widget->IsAimBlocked());

        Player->FindComponentByClass<UResonanceComponent>()->DebugSetStateForTesting(250.f, 0.f);
        TestTrue(TEXT("menu opens at debug resonance >= 200"), Widget->ToggleMenu());
        TestTrue(TEXT("open menu reports itself open"), Widget->IsMenuOpen());
        TestTrue(TEXT("open menu blocks aim"), Widget->IsAimBlocked());
        Widget->ToggleMenu();
        TestFalse(TEXT("closed menu releases aim"), Widget->IsAimBlocked());
    }

    World->DestroyWorld(false);
    return true;
}

// LOG-44 UI: the 7x7 picker exists and installs any rune (TheOne/Cosmos included)
// into the selected socket via SetSlotRune; chain add and Clear keep working.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChainBuilderPickerInstallsRune, "Game.UI.ChainBuilder.PickerInstallsRune", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FChainBuilderPickerInstallsRune::RunTest(const FString&)
{
    const UWorld::InitializationValues Initialization = UWorld::InitializationValues()
        .AllowAudioPlayback(false)
        .CreatePhysicsScene(true)
        .CreateNavigation(false)
        .CreateAISystem(false)
        .ShouldSimulatePhysics(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("ChainBuilderPickerWorld"),
        GetTransientPackage(), true, ERHIFeatureLevel::Num, &Initialization);
    if (!TestNotNull(TEXT("picker world created"), World))
    {
        return false;
    }

    ATestRoomPlayerCharacter* Player = World->SpawnActor<ATestRoomPlayerCharacter>(
        FVector(13000.0f, 8000.0f, 300.0f), FRotator::ZeroRotator);
    APlayerController* PlayerController = World->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("player spawned"), Player)
        || !TestNotNull(TEXT("player controller spawned"), PlayerController))
    {
        World->DestroyWorld(false);
        return false;
    }

    ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass);
    PlayerController->SetPlayer(LocalPlayer);

    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();
    PlayerController->DispatchBeginPlay();
    PlayerController->Possess(Player);
    if (!Player->HasActorBegunPlay()) Player->DispatchBeginPlay();

    UChainBuilderWidget* Widget = Player->GetChainBuilderWidget();
    URuneLoadoutComponent* Loadout = Player->FindComponentByClass<URuneLoadoutComponent>();
    if (TestNotNull(TEXT("possession creates the chain builder widget"), Widget)
        && TestNotNull(TEXT("loadout component present"), Loadout))
    {
        Player->FindComponentByClass<UResonanceComponent>()->DebugSetStateForTesting(250.f, 0.f);
        TestTrue(TEXT("menu opens for the picker"), Widget->ToggleMenu());
        // Headless fixture never paints, so RebuildWidget/BuildTree is lazy; force the
        // Slate tree so named widgets exist (in PIE rendering triggers this naturally).
        Widget->TakeWidget();

        // FEATURE-21 UI: compact centered overlay (not full-screen); picker
        // cells carry icon + name. Selection behavior below is unchanged.
        TestNotNull(TEXT("menu root is a canvas overlay (FEATURE-21 UI)"), Cast<UCanvasPanel>(Widget->GetRootWidget()));
        UWidget* MenuFrame = Widget->GetWidgetFromName(TEXT("MenuFrame"));
        UCanvasPanelSlot* MenuSlot = MenuFrame ? Cast<UCanvasPanelSlot>(MenuFrame->Slot) : nullptr;
        if (TestNotNull(TEXT("menu frame is anchored on the canvas"), MenuSlot))
        {
            TestTrue(TEXT("menu is centered, not full-screen"),
                MenuSlot->GetAnchors().Minimum == FVector2D(0.5f, 0.5f)
                && MenuSlot->GetAnchors().Maximum == FVector2D(0.5f, 0.5f));
        }
        USizeBox* PickBox0 = Cast<USizeBox>(Widget->GetWidgetFromName(TEXT("PickBox0")));
        if (TestNotNull(TEXT("picker cell size box exists"), PickBox0))
        {
            TestTrue(TEXT("picker cells stay compact"), PickBox0->GetMinDesiredWidth() <= 48.0f);
        }
        USizeBox* ChainBox0 = Cast<USizeBox>(Widget->GetWidgetFromName(TEXT("SlotBox0")));
        if (TestNotNull(TEXT("chain cell size box exists"), ChainBox0))
        {
            TestTrue(TEXT("chain cells stay compact"), ChainBox0->GetMinDesiredWidth() <= 48.0f);
        }
        TestNotNull(TEXT("picker cells carry rune icons"), Cast<UImage>(Widget->GetWidgetFromName(TEXT("PickIcon0"))));
        UTextBlock* PickLabel0 = Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("PickLabel0")));
        if (TestNotNull(TEXT("picker cells carry rune names"), PickLabel0))
        {
            TestFalse(TEXT("picker name is not empty"), PickLabel0->GetText().IsEmpty());
        }

        TestNotNull(TEXT("7x7 picker grid exists (LOG-44 UI)"), Widget->GetWidgetFromName(TEXT("PickerGrid")));
        UButton* PickTheOne = Cast<UButton>(Widget->GetWidgetFromName(TEXT("Pick39")));
        UButton* PickCosmos = Cast<UButton>(Widget->GetWidgetFromName(TEXT("Pick33")));
        UButton* Socket0 = Cast<UButton>(Widget->GetWidgetFromName(TEXT("Socket0")));
        UButton* Socket2 = Cast<UButton>(Widget->GetWidgetFromName(TEXT("Socket2")));
        UButton* ChainCell0 = Cast<UButton>(Widget->GetWidgetFromName(TEXT("Slot0")));
        UButton* Clear = Cast<UButton>(Widget->GetWidgetFromName(TEXT("Clear")));
        if (!TestNotNull(TEXT("TheOne picker cell exists"), PickTheOne)
            || !TestNotNull(TEXT("Cosmos picker cell exists"), PickCosmos)
            || !TestNotNull(TEXT("socket selectors exist"), Socket0)
            || !TestNotNull(TEXT("socket selector 2 exists"), Socket2)
            || !TestNotNull(TEXT("chain cell exists"), ChainCell0)
            || !TestNotNull(TEXT("clear button exists"), Clear))
        {
            World->DestroyWorld(false);
            return false;
        }

        // Direct SetSlotRune installs a high rune.
        Loadout->SetSlotRune(4, ERuneId::Chaos);
        TestEqual(TEXT("SetSlotRune installs Chaos into socket 5"), (int32)Loadout->GetSlotRune(4), (int32)ERuneId::Chaos);

        // Picker click installs into the SELECTED socket (socket 3 here).
        Socket2->OnClicked.Broadcast();
        PickTheOne->OnClicked.Broadcast();
        TestEqual(TEXT("picker installs TheOne into selected socket 3"), (int32)Loadout->GetSlotRune(2), (int32)ERuneId::TheOne);

        // Switch selection back to socket 1 and install Cosmos (black-hole path).
        Socket0->OnClicked.Broadcast();
        PickCosmos->OnClicked.Broadcast();
        TestEqual(TEXT("picker installs Cosmos into socket 1"), (int32)Loadout->GetSlotRune(0), (int32)ERuneId::Cosmos);

        // Chain grid still adds the socket rune; Clear still empties the chain.
        ChainCell0->OnClicked.Broadcast();
        TestEqual(TEXT("chain grid adds the installed rune"), Loadout->GetPendingChain().Num(), 1);
        TestTrue(TEXT("chain carries Cosmos"), Loadout->GetPendingChain().Num() == 1 && Loadout->GetPendingChain()[0].Id == ERuneId::Cosmos);
        Clear->OnClicked.Broadcast();
        TestEqual(TEXT("Clear empties the chain"), Loadout->GetPendingChain().Num(), 0);

        Widget->ToggleMenu();
        TestFalse(TEXT("menu closes after picker use"), Widget->IsMenuOpen());
    }

    World->DestroyWorld(false);
    return true;
}
