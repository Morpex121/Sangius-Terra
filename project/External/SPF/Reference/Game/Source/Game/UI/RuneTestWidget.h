#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Engine/TimerHandle.h"
#include "RuneTestWidget.generated.h"

class URuneLoadoutComponent;
class URuneCasterComponent;
class UResonanceComponent;
class UHealthComponent;
class APlayerController;
class UButton;
class UImage;
class UTextBlock;
class UVerticalBox;
class UHorizontalBox;
struct FResonanceOverloadRecord;
enum class EElement : uint8;

UCLASS()
class GAME_API URuneTestWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "RuneTest")
    void BindLoadout(URuneLoadoutComponent* InLoadout);

    /**
     * B1/UI1: HUD registration through the ULocalPlayer path. Requires a
     * controller with an attached ULocalPlayer (production: PC->GetLocalPlayer();
     * automation: NewObject<ULocalPlayer> + PC->SetPlayer, never CreateLocalPlayer).
     * Returns nullptr without a local player. WidgetClass may point at the
     * WBP_RuneHud Blueprint layout; nullptr uses the C++ fallback tree.
     */
    UFUNCTION(BlueprintCallable, Category = "RuneTest")
    static URuneTestWidget* InstallForPlayer(APlayerController* PlayerController, TSubclassOf<URuneTestWidget> WidgetClass = nullptr);

    /** Delegate-driven HUD refresh (Event Tick is forbidden). Public for test baselines. */
    UFUNCTION(BlueprintCallable, Category = "RuneTest")
    void RefreshHud();

    /** B1/UI1 presentation: school (EElement) -> display color. UI-owned mapping. */
    UFUNCTION(BlueprintPure, Category = "RuneTest")
    static FLinearColor SchoolColorForElement(EElement Element);

protected:
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual TSharedRef<SWidget> RebuildWidget() override;

    UFUNCTION() void OnChainChanged();
    UFUNCTION() void OnPresentationReady();
    UFUNCTION() void OnSpawnDummyClicked();
    UFUNCTION() void OnCastClicked();
    UFUNCTION() void OnClearClicked();
    UFUNCTION() void OnSlot1Minus();  UFUNCTION() void OnSlot1Plus();
    UFUNCTION() void OnSlot2Minus();  UFUNCTION() void OnSlot2Plus();
    UFUNCTION() void OnSlot3Minus();  UFUNCTION() void OnSlot3Plus();
    UFUNCTION() void OnSlot4Minus();  UFUNCTION() void OnSlot4Plus();
    UFUNCTION() void OnSlot5Minus();  UFUNCTION() void OnSlot5Plus();

    /** B1/UI1 HUD delegate handlers (no tick). */
    UFUNCTION() void OnResonanceOverload(const FResonanceOverloadRecord& Record);
    UFUNCTION() void OnResonanceChanged();
    UFUNCTION() void OnHealthDamaged(float Amount);
    UFUNCTION() void OnHealthHealed(float Amount);
    UFUNCTION() void OnHealthDeath();

    void SlotStep(int32 SlotIndex, int32 Delta);
    void RebuildChainDisplay();
    void RefreshSlotLabels();
    void RefreshFieldState();
    void RefreshSchool();
    /** LOG-44 readout: crosshair target material/phase/temperature/burning. */
    void RefreshTargetReadout();
    void BindHudComponents();
    void UnbindHudComponents();
    void BuildHudPanels();
    void AdoptBlueprintWidgets();

    UPROPERTY() TObjectPtr<URuneCasterComponent> PresentationCaster;
    UPROPERTY() TArray<TObjectPtr<UImage>> SlotIcons;
    UPROPERTY() TObjectPtr<URuneLoadoutComponent> Loadout;
    UPROPERTY() TObjectPtr<UVerticalBox> RootBox;
    UPROPERTY() TObjectPtr<UTextBlock> ChainText;
    UPROPERTY() TObjectPtr<UTextBlock> ShockText;
    UPROPERTY() TObjectPtr<UTextBlock> FieldStateText;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> SlotLabels;

    /** B1/UI1 HUD state: components + named panels (C++ tree or WBP_RuneHud). */
    UPROPERTY() TObjectPtr<UResonanceComponent> HudResonance;
    UPROPERTY() TObjectPtr<UHealthComponent> HudHealth;
    UPROPERTY() TObjectPtr<UTextBlock> ResonanceText;
    UPROPERTY() TObjectPtr<UTextBlock> MagicText;
    UPROPERTY() TObjectPtr<UTextBlock> VoidText;
    UPROPERTY() TObjectPtr<UTextBlock> HpText;
    UPROPERTY() TObjectPtr<UTextBlock> SpeedText;
    UPROPERTY() TObjectPtr<UTextBlock> SchoolText;

    /** LOG-44 readout: target row in the info table + periodic refresh timer. */
    UPROPERTY(Transient) TObjectPtr<UTextBlock> TargetReadoutText;
    FTimerHandle ReadoutTimer;

    static constexpr int32 kSlotCount = 5;
    /** Void price highlight: 50% of the 0..1000 scale (owner rescale LOG-42). */
    static constexpr float kVoidHighlightThreshold = 500.0f;

private:
    void BuildTree();
};
