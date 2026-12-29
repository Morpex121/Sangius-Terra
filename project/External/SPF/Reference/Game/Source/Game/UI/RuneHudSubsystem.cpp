#include "RuneHudSubsystem.h"

#include "RuneTestWidget.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "UObject/SoftObjectPtr.h"

void URuneHudSubsystem::PlayerControllerChanged(APlayerController* NewPlayerController)
{
    if (BoundController)
    {
        BoundController->OnPossessedPawnChanged.RemoveDynamic(this, &URuneHudSubsystem::OnPossessedPawnChanged);
    }
    BoundController = NewPlayerController;
    if (BoundController)
    {
        BoundController->OnPossessedPawnChanged.AddUniqueDynamic(this, &URuneHudSubsystem::OnPossessedPawnChanged);
        if (BoundController->GetPawn())
        {
            InstallHud();
        }
    }
}

void URuneHudSubsystem::OnPossessedPawnChanged(APawn*, APawn*)
{
    InstallHud();
}

void URuneHudSubsystem::InstallHud()
{
    if (Hud && Hud->IsInViewport())
    {
        return;
    }

    APlayerController* PC = BoundController;
    if (!PC || !PC->GetLocalPlayer() || !PC->GetPawn())
    {
        return;
    }

    // LOG-44 UI: use the reworked C++ layout (compact info table top-right, 5 rune
    // sockets left). The WBP_RuneHud blueprint predates the owner's layout request
    // and would bypass BuildTree via AdoptBlueprintWidgets, so it is no longer loaded.
    Hud = URuneTestWidget::InstallForPlayer(PC, nullptr);
}

void URuneHudSubsystem::Deinitialize()
{
    if (BoundController)
    {
        BoundController->OnPossessedPawnChanged.RemoveDynamic(this, &URuneHudSubsystem::OnPossessedPawnChanged);
        BoundController = nullptr;
    }
    if (Hud)
    {
        Hud->RemoveFromViewport();
        Hud = nullptr;
    }
    Super::Deinitialize();
}
