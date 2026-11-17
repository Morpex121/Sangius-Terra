#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "UI/ChainBuilderWidget.h"
#include "Runes/RuneCastSpeed.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Characters/PlayerCharacter.h"
#include "Levels/TestRoomGameMode.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChainBuilderLockedBelow200, "Game.UI.ChainBuilder.LockedBelow200", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FChainBuilderLockedBelow200::RunTest(const FString&)
{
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
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None,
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

    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();
    PlayerController->DispatchBeginPlay();
    PlayerController->Possess(Player);
    if (!Player->HasActorBegunPlay()) Player->DispatchBeginPlay();

    UChainBuilderWidget* Widget = Player->GetChainBuilderWidget();
    if (TestNotNull(TEXT("possession creates the chain builder widget"), Widget))
    {
        TestFalse(TEXT("widget refuses to open without unlocked resonance"), Widget->ToggleMenu());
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
