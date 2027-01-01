// Player character for Sangius Terra: rune caster + swordsman.
// Combines Resonance, Loadout, Caster, Health, Camera + input.
// Blueprint: BP_PlayerCharacter in Content/SangiusTerra/Characters/

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "InputActionValue.h"
#include "Engine/TimerHandle.h"
#include "PlayerCharacter.generated.h"

class UResonanceComponent;
class URuneLoadoutComponent;
class URuneCasterComponent;
class UHealthComponent;
class UCameraComponent;
class USpringArmComponent;
class UChainBuilderWidget;
class URuneParkour;
class AController;

UCLASS(Abstract)
class GAME_API APlayerCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    APlayerCharacter(const FObjectInitializer& ObjectInitializer=FObjectInitializer::Get());

    virtual void Tick(float DeltaSeconds) override;

    /** Chain builder menu created for this character on possession (null before it). */
    UChainBuilderWidget* GetChainBuilderWidget() const { return ChainBuilderWidget; }

protected:
    virtual void BeginPlay() override;
    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
    virtual void PossessedBy(AController* NewController) override;

    // --- Components ---

    /** Resonance throughput: channel capacity, growth, overload, void. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Magic")
    TObjectPtr<UResonanceComponent> Resonance;

    /** Rune loadout: 5 slots, pending chain. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Magic")
    TObjectPtr<URuneLoadoutComponent> Loadout;

    /** Rune caster: trace + dispatch cast to target. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Magic")
    TObjectPtr<URuneCasterComponent> Caster;

    /** Health: damage, heal, death. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
    TObjectPtr<UHealthComponent> Health;

    /** Parkour: Gebo grapple, Raido dash, Aether blink (CANON 8, PA1). */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Parkour")
    TObjectPtr<URuneParkour> Parkour;

    // --- Camera ---

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
    TObjectPtr<USpringArmComponent> CameraBoom;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
    TObjectPtr<UCameraComponent> Camera;

    // --- Movement (Enhanced Input) ---

    void Move(const FInputActionValue& Value);
    void Look(const FInputActionValue& Value);
    void HandleJumpAction(const FInputActionValue& Value);
    void JumpStarted();
    void JumpEnded();

    // --- Parkour input (CANON 8: C Gebo, V Raido x2; Aether key pending) ---

    /** C pressed: Gebo grapple along the view direction. */
    void HandleGrappleInput();
    /** C released: let go of the grapple. */
    void HandleGrappleRelease();
    /** V pressed: Raido dash along the view direction. */
    void HandleDashInput();
    /** Shift double-tap: Raido dash along the view direction. */
    void HandleShiftInput();
    /** Shift released: end sprint. */
    void HandleShiftReleased();
    void HandleRightShiftInput();
    void HandleRightShiftReleased();
    void PressSprintKey(uint8 KeyBit);
    void ReleaseSprintKey(uint8 KeyBit);
    uint8 HeldSprintKeys = 0;
    UPROPERTY(EditAnywhere, Category="Movement",meta=(ClampMin="0"))
    float ShiftDoubleTapSeconds = 0.3f;
    friend class FWorldFirstMotion;
    /** IA_AetherTeleport: Aether blink along the view direction. */
    void HandleTeleportInput();

    // --- Rune input (Enhanced Input) ---

    /** Slot 1..5 -> Loadout->AddSlotToChain (bound to IA_RuneSlot1..5). */
    void HandleSlot1();
    void HandleSlot2();
    void HandleSlot3();
    void HandleSlot4();
    void HandleSlot5();

    /** Cast the pending chain (bound to IA_CastRune). */
    void HandleCastInput();

    /** Toggles the chain builder menu (bound to Tab). */
    void ToggleChainBuilderMenu();
    /** Clears the pending cast chain (bound to Backspace). */
    void HandleClearChain();
    /** Toggles the 15 s chain auto-clear (bound to Y). */
    void HandleToggleAutoClear();

private:
    /** Loads the input actions this character listens for and binds them to
     *  the Enhanced Input component. Safe to call once per pawn. */
    void BindRuneAndLocomotionActions(UInputComponent* PlayerInputComponent);

    /** TERRALAB-PLAYABLE-EXPERIENCE-1: legacy key-axis fallbacks used only when
     *  the /Game/Input mapping assets are absent (isolated worktree checkout).
     *  If IMC_Default exists the Enhanced Input path above is the only binding. */
    void FallbackLookYaw(float Value);
    void FallbackLookPitch(float Value);
    void FallbackForwardPressed();
    void FallbackForwardReleased();
    void FallbackBackPressed();
    void FallbackBackReleased();
    void FallbackRightPressed();
    void FallbackRightReleased();
    void FallbackLeftPressed();
    void FallbackLeftReleased();
    bool bFallbackInputBound = false;
    bool bFallbackForward = false;
    bool bFallbackBack = false;
    bool bFallbackRight = false;
    bool bFallbackLeft = false;

    /** Last Shift press time (world seconds) for double-tap dash detection. */
    double LastShiftPressTime = -1000.0;

    /** Held Shift = sprint; double-tap Shift = dash. */
    UPROPERTY(EditAnywhere, Category = "Movement")
    float BaseWalkSpeed = 600.0f;
    UPROPERTY(EditAnywhere, Category = "Movement")
    float SprintSpeed = 1500.0f;

    /** Phase-1 auto-mantle: while airborne after a jump, pull up onto a ledge
     *  reached in the movement direction (Genshin/Zelda-style clamber). */
    void TryMantle();
    void BeginMantleWindow();
    FTimerHandle MantleTimer;

    /** Chain builder menu: created with the possessing PC, added to the
     *  viewport collapsed and bound to this pawn's Loadout/Resonance. */
    UPROPERTY(VisibleInstanceOnly, Category = "UI")
    TObjectPtr<UChainBuilderWidget> ChainBuilderWidget;
};
