// B1/UI1 gate tests: HUD registration through the ULocalPlayer path and
// delegate-driven updates. No Event Tick and no world tick between stimulus
// and assert: every HUD change under test must arrive via a C++ delegate.
// Fixture idioms applied (ue-test-fixture-idioms.md): unique world names (6),
// BeginPlay on the transient world (7), root component via ACharacter (8),
// ULocalPlayer via NewObject + SetPlayer, never CreateLocalPlayer (5).
// Idioms 1-4 (Chaos stepping, ++GFrameCounter, dt=0.1, solver callbacks) are
// not triggered here because these tests deliberately never tick the world.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "UI/RuneTestWidget.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneTypes.h"
#include "Data/RuneData.h"
#include "Data/RuneDataRegistry.h"
#include "Levels/TestRoomGameMode.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"

/** Shared fixture: transient game world + local player + viewport + installed HUD. */
struct FRuneHudTestFixture
{
    UWorld* World = nullptr;
    ATestRoomPlayerCharacter* Player = nullptr;
    APlayerController* PC = nullptr;
    URuneTestWidget* Hud = nullptr;

    bool Setup(FAutomationTestBase& Test, const TCHAR* WorldName)
    {
        const UWorld::InitializationValues Initialization = UWorld::InitializationValues()
            .AllowAudioPlayback(false)
            .CreatePhysicsScene(true)
            .CreateNavigation(false)
            .CreateAISystem(false)
            .ShouldSimulatePhysics(false);
        // Idiom 6: unique world name per test; NAME_None collides with leftover
        // WorldSettings from a previous transient world (LevelActor.cpp:586).
        World = UWorld::CreateWorld(EWorldType::Game, false, WorldName,
            GetTransientPackage(), true, ERHIFeatureLevel::Num, &Initialization);
        if (!Test.TestNotNull(TEXT("hud world created"), World))
        {
            return false;
        }

        // UE 5.8: AddToViewport routes through UGameViewportSubsystem, which
        // requires World->GetGameViewport() == WorldContext->GameViewport and a
        // valid overlay (UGameViewportClient::AddViewportWidgetContent ensures
        // ViewportOverlayWidget). Wire a minimal headless viewport for it.
        FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
        Context.SetCurrentWorld(World);
        UGameViewportClient* ViewportClient = NewObject<UGameViewportClient>(GEngine, GEngine->GameViewportClientClass);
        ViewportClient->SetViewportOverlayWidget(TSharedPtr<SWindow>(), SNew(SOverlay));
        Context.GameViewport = ViewportClient;

        // Idiom 8: ATestRoomPlayerCharacter is an ACharacter (capsule root), so
        // the spawn transform survives and GetActorLocation stays meaningful.
        Player = World->SpawnActor<ATestRoomPlayerCharacter>(
            FVector(14000.0f, 8000.0f, 300.0f), FRotator::ZeroRotator);
        PC = World->SpawnActor<APlayerController>();
        if (!Test.TestNotNull(TEXT("hud player spawned"), Player)
            || !Test.TestNotNull(TEXT("hud controller spawned"), PC))
        {
            return false;
        }

        // Idiom 5: CreateLocalPlayer is forbidden in automation; attach a real
        // ULocalPlayer exactly like the CS2-proven chain builder fixture.
        ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass);
        PC->SetPlayer(LocalPlayer);

        // Idiom 7: the transient world must begin play before possession wiring.
        World->InitializeActorsForPlay(FURL());
        World->BeginPlay();
        PC->DispatchBeginPlay();
        PC->Possess(Player);
        if (!Player->HasActorBegunPlay())
        {
            Player->DispatchBeginPlay();
        }

        Hud = URuneTestWidget::InstallForPlayer(PC);
        return Test.TestNotNull(TEXT("hud installed through ULocalPlayer path"), Hud);
    }

    void Teardown()
    {
        if (Hud)
        {
            Hud->RemoveFromViewport();
            Hud = nullptr;
        }
        if (World)
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
            World = nullptr;
        }
    }

    UTextBlock* Panel(const TCHAR* Name) const
    {
        // UE 5.8: UUserWidget exposes no public GetWidgetTree(); GetWidgetFromName
        // is the public lookup (same semantics as WidgetTree->FindWidget<UTextBlock>).
        return Hud ? Cast<UTextBlock>(Hud->GetWidgetFromName(Name)) : nullptr;
    }
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHudInViewportTest, "Game.UI.HudInViewport", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneHudInViewportTest::RunTest(const FString&)
{
    FRuneHudTestFixture Fixture;
    if (!Fixture.Setup(*this, TEXT("RuneHudInViewportWorld")))
    {
        Fixture.Teardown();
        return false;
    }

    TestTrue(TEXT("hud is in viewport via the ULocalPlayer path"), Fixture.Hud->IsInViewport());
    TestTrue(TEXT("hud owning player is the local controller"), Fixture.Hud->GetOwningPlayer() == Fixture.PC);
    TestNotNull(TEXT("controller carries a local player"), Fixture.PC->GetLocalPlayer());
    TestNotNull(TEXT("hud widget tree was built"), Fixture.Hud->GetRootWidget());
    // LOG-44 UI: C++ fallback root is a canvas; info table uses the compact font.
    TestNotNull(TEXT("hud root is a canvas panel (LOG-44 UI)"), Cast<UCanvasPanel>(Fixture.Hud->GetRootWidget()));
    UTextBlock* ResonancePanel = Fixture.Panel(TEXT("ResonanceText"));
    if (TestNotNull(TEXT("ResonanceText panel present"), ResonancePanel))
    {
        TestTrue(TEXT("info table font is compact (LOG-44 UI)"), ResonancePanel->GetFont().Size == 11);
    }
    TestNotNull(TEXT("socket 1 label present (LOG-44 UI)"), Fixture.Panel(TEXT("Slot1Label")));

    // FEATURE-21 UI: sockets are a top-left row of display-only squares
    // (icon + name); rune change controls live only in the Tab picker.
    UWidget* SocketStrip = Fixture.Hud->GetWidgetFromName(TEXT("SocketBox"));
    if (TestNotNull(TEXT("socket strip present"), SocketStrip))
    {
        UCanvasPanelSlot* SocketSlot = Cast<UCanvasPanelSlot>(SocketStrip->Slot);
        if (TestNotNull(TEXT("socket strip is anchored on the canvas"), SocketSlot))
        {
            TestTrue(TEXT("sockets anchored top-left"),
                SocketSlot->GetAnchors().Minimum == FVector2D(0.0f, 0.0f)
                && SocketSlot->GetAnchors().Maximum == FVector2D(0.0f, 0.0f));
            TestTrue(TEXT("sockets inset from the top-left corner"),
                SocketSlot->GetPosition().X >= 0.0f && SocketSlot->GetPosition().Y >= 0.0f);
        }
    }
    for (int32 SlotNumber = 1; SlotNumber <= 5; ++SlotNumber)
    {
        UImage* SlotIcon = Cast<UImage>(Fixture.Hud->GetWidgetFromName(*FString::Printf(TEXT("Slot%dIcon"), SlotNumber)));
        UTextBlock* SlotLabel = Fixture.Panel(*FString::Printf(TEXT("Slot%dLabel"), SlotNumber));
        TestNotNull(TEXT("socket icon present"), SlotIcon);
        if (TestNotNull(TEXT("socket name present"), SlotLabel))
        {
            TestFalse(TEXT("socket shows the rune name"), SlotLabel->GetText().IsEmpty());
            TestTrue(TEXT("socket name font is compact"), SlotLabel->GetFont().Size <= 11);
        }
        TestNull(TEXT("no [-] control on the game screen"),
            Fixture.Hud->GetWidgetFromName(*FString::Printf(TEXT("Slot%dMinus"), SlotNumber)));
        TestNull(TEXT("no [+] control on the game screen"),
            Fixture.Hud->GetWidgetFromName(*FString::Printf(TEXT("Slot%dPlus"), SlotNumber)));
    }

    // FEATURE-21 UI: compact grouped state block in the top-right corner, clear
    // of the centered Tab menu overlay.
    UWidget* StateFrame = Fixture.Hud->GetWidgetFromName(TEXT("StateFrame"));
    if (TestNotNull(TEXT("state block frame present"), StateFrame))
    {
        UCanvasPanelSlot* StateSlot = Cast<UCanvasPanelSlot>(StateFrame->Slot);
        if (TestNotNull(TEXT("state block is anchored on the canvas"), StateSlot))
        {
            TestTrue(TEXT("state block anchored top-right"),
                StateSlot->GetAnchors().Minimum == FVector2D(1.0f, 0.0f));
        }
    }
    TestNotNull(TEXT("resources group caption present"), Fixture.Panel(TEXT("ResourcesCaption")));
    TestNotNull(TEXT("status group caption present"), Fixture.Panel(TEXT("StatusCaption")));
    TestNotNull(TEXT("target readout present in the state block"), Fixture.Panel(TEXT("TargetReadoutText")));

    // The ULocalPlayer gate: a controller without a local player gets no HUD.
    APlayerController* BarePC = Fixture.World->SpawnActor<APlayerController>();
    if (TestNotNull(TEXT("bare controller spawned"), BarePC))
    {
        TestNull(TEXT("install refuses a controller without ULocalPlayer"), URuneTestWidget::InstallForPlayer(BarePC));
    }

    Fixture.Teardown();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHudReflectsResonanceTest, "Game.UI.HudReflectsResonance", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneHudReflectsResonanceTest::RunTest(const FString&)
{
    FRuneHudTestFixture Fixture;
    if (!Fixture.Setup(*this, TEXT("RuneHudReflectsResonanceWorld")))
    {
        Fixture.Teardown();
        return false;
    }

    UResonanceComponent* Resonance = Fixture.Player->FindComponentByClass<UResonanceComponent>();
    UTextBlock* ResonanceText = Fixture.Panel(TEXT("ResonanceText"));
    if (!TestNotNull(TEXT("resonance component present"), Resonance)
        || !TestNotNull(TEXT("ResonanceText panel present"), ResonanceText))
    {
        Fixture.Teardown();
        return false;
    }

    // Non-depleting resonance (owner 2026-11-23): the counter grows +1/rune via
    // TrySpend; Recover no longer changes it. All HUD updates arrive through
    // OnResonanceChanged alone (no world tick). Debug seeding does not broadcast,
    // so baselines use one explicit RefreshHud. Resonance panel format is "%.0f".

    // 1) TrySpend grows the counter from zero without any tick.
    Resonance->DebugSetStateForTesting(0.0f, 0.0f);
    Fixture.Hud->RefreshHud(); // baseline only
    const FString Baseline = ResonanceText->GetText().ToString();
    TestTrue(TEXT("baseline shows zero resonance"), Baseline.Contains(TEXT("Resonance: 0")));
    TArray<FRune> Chain;
    Chain.SetNum(1);
    Chain[0].Id = ERuneId::Fehu;
    Chain[0].Magnitude = 1.0f;
    TestTrue(TEXT("cast accepted"), Resonance->TrySpend(Chain));
    const FString AfterCast = ResonanceText->GetText().ToString();
    TestTrue(TEXT("TrySpend updated the HUD via OnResonanceChanged"), AfterCast != Baseline);
    TestTrue(TEXT("HUD matches the grown counter"),
        AfterCast.Contains(FString::Printf(TEXT("Resonance: %.0f"), Resonance->GetCurrentChannel())));
    TestTrue(TEXT("counter actually grew +1"), Resonance->GetCurrentChannel() == 1.0f);

    // 2) AddVoidEnergy: void panel updates through the same delegate ("%.1f").
    UTextBlock* VoidText = Fixture.Panel(TEXT("VoidText"));
    if (!TestNotNull(TEXT("VoidText panel present"), VoidText))
    {
        Fixture.Teardown();
        return false;
    }
    Resonance->AddVoidEnergy(3.0f);
    TestTrue(TEXT("AddVoidEnergy updated the void panel"),
        VoidText->GetText().ToString().Contains(FString::Printf(TEXT("%.1f"), Resonance->GetVoidEnergy())));
    TestTrue(TEXT("void 3 stays below the highlight threshold"), VoidText->GetColorAndOpacity() == FLinearColor::White);

    // 3) A second cast grows the counter again; HUD tracks it.
    Resonance->DebugSetStateForTesting(10.0f, 0.0f);
    Fixture.Hud->RefreshHud(); // baseline only
    const FString BeforeSpend = ResonanceText->GetText().ToString();
    TestTrue(TEXT("second cast accepted"), Resonance->TrySpend(Chain));
    const FString AfterSpend = ResonanceText->GetText().ToString();
    TestTrue(TEXT("TrySpend updated the HUD via OnResonanceChanged"), AfterSpend != BeforeSpend);
    TestTrue(TEXT("HUD matches the post-cast counter (10+1)"),
        AfterSpend.Contains(FString::Printf(TEXT("Resonance: %.0f"), Resonance->GetCurrentChannel())));
    TestTrue(TEXT("counter grew to 11"), Resonance->GetCurrentChannel() == 11.0f);

    Fixture.Teardown();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHudReflectsVoidTest, "Game.UI.HudReflectsVoid", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneHudReflectsVoidTest::RunTest(const FString&)
{
    FRuneHudTestFixture Fixture;
    if (!Fixture.Setup(*this, TEXT("RuneHudReflectsVoidWorld")))
    {
        Fixture.Teardown();
        return false;
    }

    UResonanceComponent* Resonance = Fixture.Player->FindComponentByClass<UResonanceComponent>();
    UTextBlock* VoidText = Fixture.Panel(TEXT("VoidText"));
    if (!TestNotNull(TEXT("resonance component present"), Resonance)
        || !TestNotNull(TEXT("VoidText panel present"), VoidText))
    {
        Fixture.Teardown();
        return false;
    }

    Resonance->DebugSetStateForTesting(0.0f, 0.0f, false, 0.0f);
    Fixture.Hud->RefreshHud(); // baseline only
    TestTrue(TEXT("void starts clean"), Resonance->GetVoidEnergy() == 0.0f);
    TestTrue(TEXT("no highlight at zero"), VoidText->GetColorAndOpacity() == FLinearColor::White);

    // AddVoidEnergy broadcasts OnResonanceChanged; the highlight tracks the
    // strict >500 threshold (50% of the 0..1000 scale, owner rescale LOG-42),
    // including exactly 500. No world tick. Void panel format is "%.1f".
    Resonance->AddVoidEnergy(499.0f);
    TestTrue(TEXT("void 499 reflected in the panel"),
        VoidText->GetText().ToString().Contains(FString::Printf(TEXT("%.1f"), Resonance->GetVoidEnergy())));
    TestTrue(TEXT("no highlight below threshold"), VoidText->GetColorAndOpacity() == FLinearColor::White);

    Resonance->AddVoidEnergy(1.0f);
    TestTrue(TEXT("void exactly at threshold 500"), Resonance->GetVoidEnergy() == 500.0f);
    TestTrue(TEXT("no highlight at exactly 500 (strictly above)"), VoidText->GetColorAndOpacity() == FLinearColor::White);

    Resonance->AddVoidEnergy(1.0f);
    TestTrue(TEXT("void crossed threshold 500"), Resonance->GetVoidEnergy() > 500.0f);
    TestTrue(TEXT("highlight red above threshold"), VoidText->GetColorAndOpacity() == FLinearColor::Red);
    TestTrue(TEXT("void text shows the crossed value"),
        VoidText->GetText().ToString().Contains(FString::Printf(TEXT("%.1f"), Resonance->GetVoidEnergy())));

    Fixture.Teardown();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHudChainUpdatesTest, "Game.UI.HudChainUpdates", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneHudChainUpdatesTest::RunTest(const FString&)
{
    FRuneHudTestFixture Fixture;
    if (!Fixture.Setup(*this, TEXT("RuneHudChainUpdatesWorld")))
    {
        Fixture.Teardown();
        return false;
    }

    UResonanceComponent* Resonance = Fixture.Player->FindComponentByClass<UResonanceComponent>();
    URuneLoadoutComponent* Loadout = Fixture.Player->FindComponentByClass<URuneLoadoutComponent>();
    UTextBlock* ChainText = Fixture.Panel(TEXT("ChainText"));
    if (!TestNotNull(TEXT("resonance component present"), Resonance)
        || !TestNotNull(TEXT("loadout component present"), Loadout)
        || !TestNotNull(TEXT("ChainText panel present"), ChainText))
    {
        Fixture.Teardown();
        return false;
    }

    // Plenty of throughput so chain-length limits cannot refuse the add.
    Resonance->DebugSetStateForTesting(1000.0f, 0.0f);

    const FString RuneName = StaticEnum<ERuneId>()->GetNameStringByValue((int64)Loadout->GetSlotRune(0));
    Loadout->AddSlotToChain(0);
    TestEqual(TEXT("one rune entered the chain"), Loadout->GetPendingChain().Num(), 1);
    TestTrue(TEXT("chain text shows the rune name via OnChainChanged"), ChainText->GetText().ToString().Contains(RuneName));

    UTextBlock* SchoolText = Fixture.Panel(TEXT("SchoolText"));
    if (TestNotNull(TEXT("SchoolText panel present"), SchoolText))
    {
        const URuneData* RuneData = URuneDataRegistry::GetRuneData(Loadout->GetSlotRune(0));
        if (TestNotNull(TEXT("registry knows the slot rune"), RuneData))
        {
            const FString SchoolName = StaticEnum<EElement>()->GetNameStringByValue((int64)RuneData->Element);
            TestTrue(TEXT("school text shows the lead rune element"), SchoolText->GetText().ToString().Contains(SchoolName));
            TestTrue(TEXT("school color matches the UI element mapping"), SchoolText->GetColorAndOpacity() == URuneTestWidget::SchoolColorForElement(RuneData->Element));
        }
    }

    Loadout->ClearChain();
    TestEqual(TEXT("chain cleared"), Loadout->GetPendingChain().Num(), 0);
    TestTrue(TEXT("chain text empty after clear via OnChainChanged"), ChainText->GetText().IsEmpty());
    if (SchoolText)
    {
        TestTrue(TEXT("school resets when the chain empties"), SchoolText->GetText().ToString().Contains(TEXT("School: -")));
    }

    Fixture.Teardown();
    return true;
}
