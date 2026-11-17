#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Runes/RuneCastSpeed.h"
#include "ChainBuilderWidget.generated.h"

class UButton;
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
    void OnChainChanged();
    void OnRuneClicked(int32 SlotIndex);
    void OnApplyClicked();
    void OnClearClicked();

    /** Binds the button at Index to its generated handler. */
    void BindRuneButton(UButton* Button, int32 Index);
    void BindCellButton(UChainBuilderSlot* Cell, int32 Index);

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


    UPROPERTY() TObjectPtr<URuneLoadoutComponent> Loadout;
    UPROPERTY() TObjectPtr<UResonanceComponent> Resonance;
    UPROPERTY() TObjectPtr<UUniformGridPanel> Grid;
    UPROPERTY() TObjectPtr<UTextBlock> PreviewText;
    UPROPERTY() TObjectPtr<UButton> ApplyButton;
    UPROPERTY() TArray<TObjectPtr<UChainBuilderSlot>> Slots;
    bool bMenuOpen = false;
    static constexpr int32 SlotCount = 15;
};
