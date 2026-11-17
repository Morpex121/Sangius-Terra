#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "RuneTestWidget.generated.h"

class URuneLoadoutComponent;
class URuneCasterComponent;
class UButton;
class UImage;
class UTextBlock;
class UVerticalBox;
class UHorizontalBox;

UCLASS()
class GAME_API URuneTestWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "RuneTest")
    void BindLoadout(URuneLoadoutComponent* InLoadout);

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

    void SlotStep(int32 SlotIndex, int32 Delta);
    void RebuildChainDisplay();
    void RefreshSlotLabels();
    void RefreshFieldState();

    UPROPERTY() TObjectPtr<URuneCasterComponent> PresentationCaster;
    UPROPERTY() TArray<TObjectPtr<UImage>> SlotIcons;
    UPROPERTY() TObjectPtr<URuneLoadoutComponent> Loadout;
    UPROPERTY() TObjectPtr<UVerticalBox> RootBox;
    UPROPERTY() TObjectPtr<UTextBlock> ChainText;
    UPROPERTY() TObjectPtr<UTextBlock> ShockText;
    UPROPERTY() TObjectPtr<UTextBlock> FieldStateText;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> SlotLabels;

    static constexpr int32 kSlotCount = 5;

private:
    void BuildTree();
};
