#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SwordComponent.generated.h"
class UStaticMesh;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnParrySuccess, AActor*, Attacker);
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class GAME_API USwordComponent : public UActorComponent
{
 GENERATED_BODY()
public:
 USwordComponent();
 UFUNCTION(BlueprintCallable, Category="Combat") void StartAttack();
 UFUNCTION(BlueprintCallable, Category="Combat") void StartParry();
 UFUNCTION(BlueprintPure, Category="Combat") bool IsParrying() const;
 UFUNCTION(BlueprintCallable, Category="Combat") void HandleParrySuccess(AActor* Attacker);
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Combat") TObjectPtr<UStaticMesh> SwordMesh;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Combat") float Damage=25.0f;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Combat") float ParryWindow=0.5f;
 UPROPERTY(BlueprintAssignable, Category="Combat") FOnParrySuccess OnParrySuccess;
protected:
 virtual void TickComponent(float DeltaSeconds,ELevelTick TickType,FActorComponentTickFunction* ThisTickFunction) override;
private:
 float ParryWindowTimer=0.0f;
};
