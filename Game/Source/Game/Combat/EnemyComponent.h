#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EnemyComponent.generated.h"
UENUM(BlueprintType) enum class EEnemyAIState:uint8 { Idle,Chasing,Attacking,Retreating,Dead };
UCLASS(ClassGroup=(Combat),meta=(BlueprintSpawnableComponent))
class GAME_API UEnemyComponent:public UActorComponent
{ GENERATED_BODY()
public:
 UEnemyComponent();
 UFUNCTION(BlueprintCallable,Category="Combat") void UpdateAI(float DeltaSeconds);
 UFUNCTION(BlueprintPure,Category="Combat") EEnemyAIState GetAIState()const{return State;}
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Combat") float DetectionRadius=800;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Combat") float AttackRange=150;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Combat") float AttackDamage=20;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Combat") float AttackCooldown=1.5;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Combat") float RetreatHPThreshold=0.3;
protected: virtual void BeginPlay()override; virtual void TickComponent(float DeltaSeconds,ELevelTick TickType,FActorComponentTickFunction* ThisTickFunction)override;
private: UPROPERTY(VisibleAnywhere,Category="Combat") EEnemyAIState State=EEnemyAIState::Idle; float CooldownRemaining=0;
};
