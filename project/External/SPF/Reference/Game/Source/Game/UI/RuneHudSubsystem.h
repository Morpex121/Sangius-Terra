#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "RuneHudSubsystem.generated.h"

class APlayerController;
class APawn;
class URuneTestWidget;

/**
 * B1/UI1 production hook: installs the rune HUD for every local player.
 * The engine calls PlayerControllerChanged when the local player receives a
 * controller (ULocalPlayer::ReceivedPlayerController); possession then creates
 * the widget through the ULocalPlayer path (URuneTestWidget::InstallForPlayer).
 * Lives entirely in UI/* so no foreign file needs editing.
 */
UCLASS()
class GAME_API URuneHudSubsystem : public ULocalPlayerSubsystem
{
    GENERATED_BODY()

public:
    virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;
    virtual void Deinitialize() override;

private:
    /** AController::OnPossessedPawnChanged carries (OldPawn, NewPawn). */
    UFUNCTION()
    void OnPossessedPawnChanged(APawn* OldPawn, APawn* NewPawn);

    void InstallHud();

    UPROPERTY()
    TObjectPtr<APlayerController> BoundController;

    UPROPERTY()
    TObjectPtr<URuneTestWidget> Hud;
};
