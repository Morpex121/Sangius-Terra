#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameFramework/Actor.h"
#include "BasicNPC.generated.h"
class APlayerController; class UStaticMeshComponent;
UCLASS()
class GAME_API UBasicNPCInteractionWidget : public UUserWidget
{ GENERATED_BODY()
public:
 void SetInteractionText(const FText& Text) { DisplayedText=Text; }
 FText GetDisplayedText() const { return DisplayedText; }
private:
 UPROPERTY(Transient) FText DisplayedText;
};
UCLASS(Blueprintable)
class GAME_API ABasicNPC : public AActor
{ GENERATED_BODY()
public:
 ABasicNPC();
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Interaction") float InteractionDistance=200.0f;
 UFUNCTION(BlueprintCallable,Category="Interaction") void Interact(APlayerController* PC);
 UFUNCTION(BlueprintPure,Category="Interaction") FText GetLastInteractionText() const{return LastInteractionText;}
 UFUNCTION(BlueprintPure,Category="Interaction") UBasicNPCInteractionWidget* GetInteractionWidget() const{return InteractionWidget;}
protected:
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Interaction") TObjectPtr<UStaticMeshComponent> Mesh;
 UPROPERTY(Transient) UBasicNPCInteractionWidget* InteractionWidget = nullptr;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Interaction") FText LastInteractionText;
};
