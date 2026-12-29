#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Runes/RuneCastSpeed.h"
#include "ChainBuilderWidget.generated.h"

class UButton;
class UImage;
class UTextBlock;
class UUniformGridPanel;
class UVerticalBox;
class URuneCasterComponent;
class URuneLoadoutComponent;
class UResonanceComponent;
class UChainBuilderSlot;

UCLASS()
class GAME_API UChainBuilderWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category="Chain Builder")
    void BindComponents(URuneLoadoutComponent* InLoadout, UResonanceComponent* InResonance);

    UFUNCTION(BlueprintCallable, Category="Chain Builder")
    bool ToggleMenu();

    UFUNCTION(BlueprintPure, Category="Chain Builder")
    bool IsMenuOpen() const { return bMenuOpen; }

    UFUNCTION(BlueprintPure, Category="Chain Builder")
    bool IsAimBlocked() const { return bMenuOpen; }

    UFUNCTION(BlueprintPure, Category="Chain Builder")
    bool IsApplyEnabled() const;

protected:
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
    void BuildTree();
    void Refresh();
    void OpenMenu();
    void CloseMenu();
    UFUNCTION()
    void OnChainChanged();
    /** FEATURE-21 UI: re-apply picker icons once the presentation table is cached. */
    UFUNCTION()
    void OnPresentationReady();
    void OnRuneClicked(int32 SlotIndex);
    // LOG-44 UI: socket selection + 7x7 rune picker install.
    void OnSocketClicked(int32 SocketIndex);
    void OnPickClicked(int32 PickerIndex);
    // BindDynamic in BuildTree requires UFUNCTION; OnRuneClicked stays plain
    // because it is only called from the generated no-argument wrappers.
    UFUNCTION()
    void OnApplyClicked();
    UFUNCTION()
    void OnClearClicked();

    void EnsurePresentationCaster();
    void RefreshPickerIcons();

    /** Binds the button at Index to its generated handler. */
    void BindRuneButton(UButton* Button, int32 Index);
    void BindCellButton(UChainBuilderSlot* Cell, int32 Index);
    void BindSocketButton(UButton* Button, int32 Index);
    void BindPickButton(UButton* Button, int32 Index);

    // FOnButtonClickedEvent carries no payload, so each of the twenty buttons
    // gets its own no-argument UFUNCTION. Generated deliberately: a lambda
    // cannot bind to a dynamic delegate and a parameterised handler cannot bind
    // to a zero-argument signature.
    UFUNCTION() void OnRune0Clicked();
    UFUNCTION() void OnRune1Clicked();
    UFUNCTION() void OnRune2Clicked();
    UFUNCTION() void OnRune3Clicked();
    UFUNCTION() void OnRune4Clicked();
    UFUNCTION() void OnCell0Clicked();
    UFUNCTION() void OnCell1Clicked();
    UFUNCTION() void OnCell2Clicked();
    UFUNCTION() void OnCell3Clicked();
    UFUNCTION() void OnCell4Clicked();
    UFUNCTION() void OnCell5Clicked();
    UFUNCTION() void OnCell6Clicked();
    UFUNCTION() void OnCell7Clicked();
    UFUNCTION() void OnCell8Clicked();
    UFUNCTION() void OnCell9Clicked();
    UFUNCTION() void OnCell10Clicked();
    UFUNCTION() void OnCell11Clicked();
    UFUNCTION() void OnCell12Clicked();
    UFUNCTION() void OnCell13Clicked();
    UFUNCTION() void OnCell14Clicked();
    // LOG-44 UI: no-arg wrappers for the 5 socket selectors and 49 picker cells.
    UFUNCTION() void OnSocket0Clicked();
    UFUNCTION() void OnSocket1Clicked();
    UFUNCTION() void OnSocket2Clicked();
    UFUNCTION() void OnSocket3Clicked();
    UFUNCTION() void OnSocket4Clicked();
    UFUNCTION() void OnPick0Clicked();
    UFUNCTION() void OnPick1Clicked();
    UFUNCTION() void OnPick2Clicked();
    UFUNCTION() void OnPick3Clicked();
    UFUNCTION() void OnPick4Clicked();
    UFUNCTION() void OnPick5Clicked();
    UFUNCTION() void OnPick6Clicked();
    UFUNCTION() void OnPick7Clicked();
    UFUNCTION() void OnPick8Clicked();
    UFUNCTION() void OnPick9Clicked();
    UFUNCTION() void OnPick10Clicked();
    UFUNCTION() void OnPick11Clicked();
    UFUNCTION() void OnPick12Clicked();
    UFUNCTION() void OnPick13Clicked();
    UFUNCTION() void OnPick14Clicked();
    UFUNCTION() void OnPick15Clicked();
    UFUNCTION() void OnPick16Clicked();
    UFUNCTION() void OnPick17Clicked();
    UFUNCTION() void OnPick18Clicked();
    UFUNCTION() void OnPick19Clicked();
    UFUNCTION() void OnPick20Clicked();
    UFUNCTION() void OnPick21Clicked();
    UFUNCTION() void OnPick22Clicked();
    UFUNCTION() void OnPick23Clicked();
    UFUNCTION() void OnPick24Clicked();
    UFUNCTION() void OnPick25Clicked();
    UFUNCTION() void OnPick26Clicked();
    UFUNCTION() void OnPick27Clicked();
    UFUNCTION() void OnPick28Clicked();
    UFUNCTION() void OnPick29Clicked();
    UFUNCTION() void OnPick30Clicked();
    UFUNCTION() void OnPick31Clicked();
    UFUNCTION() void OnPick32Clicked();
    UFUNCTION() void OnPick33Clicked();
    UFUNCTION() void OnPick34Clicked();
    UFUNCTION() void OnPick35Clicked();
    UFUNCTION() void OnPick36Clicked();
    UFUNCTION() void OnPick37Clicked();
    UFUNCTION() void OnPick38Clicked();
    UFUNCTION() void OnPick39Clicked();
    UFUNCTION() void OnPick40Clicked();
    UFUNCTION() void OnPick41Clicked();
    UFUNCTION() void OnPick42Clicked();
    UFUNCTION() void OnPick43Clicked();
    UFUNCTION() void OnPick44Clicked();
    UFUNCTION() void OnPick45Clicked();
    UFUNCTION() void OnPick46Clicked();
    UFUNCTION() void OnPick47Clicked();
    UFUNCTION() void OnPick48Clicked();


    UPROPERTY() TObjectPtr<URuneLoadoutComponent> Loadout;
    UPROPERTY() TObjectPtr<UResonanceComponent> Resonance;
    UPROPERTY() TObjectPtr<UUniformGridPanel> Grid;
    UPROPERTY() TObjectPtr<UTextBlock> PreviewText;
    UPROPERTY() TObjectPtr<UButton> ApplyButton;
    UPROPERTY() TArray<TObjectPtr<UChainBuilderSlot>> Slots;
    // LOG-44 UI: socket row + 7x7 picker state.
    UPROPERTY() TObjectPtr<UUniformGridPanel> PickerGrid;
    UPROPERTY() TArray<TObjectPtr<UButton>> SocketButtons;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> SocketLabels;
    UPROPERTY() TArray<TObjectPtr<UButton>> PickerButtons;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> PickerLabels;
    // FEATURE-21 UI: picker icons come from the same presentation path as the HUD.
    UPROPERTY() TArray<TObjectPtr<UImage>> PickerIcons;
    UPROPERTY() TObjectPtr<URuneCasterComponent> PresentationCaster;
    int32 SelectedSocket = 0;
    bool bMenuOpen = false;
    static constexpr int32 SlotCount = 15;
    static constexpr int32 SocketCount = 5;
    static constexpr int32 PickerCellCount = 49;
};
