#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HealthComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnDeath);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnDamaged, float, Amount);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHealed, float, Amount);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnStagger);

UCLASS(ClassGroup=(Gameplay), meta=(BlueprintSpawnableComponent))
class GAME_API UHealthComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UHealthComponent();
	bool RestoreVitals(float SavedHealth,float StaggerSeconds);
	UFUNCTION(BlueprintCallable, Category = "Health") void ApplyDamage(float Amount);
	UFUNCTION(BlueprintCallable, Category = "Health") void ApplyHeal(float Amount);
	UFUNCTION(BlueprintPure, Category = "Health") float GetHealth() const { return Health; }
	UFUNCTION(BlueprintPure, Category = "Health") bool IsDead() const { return Health <= 0.0f; }
	UFUNCTION(BlueprintCallable, Category = "Health") void ApplyStagger(float Duration);
	UFUNCTION(BlueprintPure, Category = "Health") bool IsStaggered() const { return StaggerTime > 0.0f; }
	UFUNCTION(BlueprintCallable, Category = "Health") void TickStagger(float DeltaSeconds);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Health") float MaxHealth = 100.0f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Health") float StaggerTime = 0.0f;
	UPROPERTY(BlueprintAssignable, Category = "Health") FOnDeath OnDeath;
	UPROPERTY(BlueprintAssignable, Category = "Health") FOnDamaged OnDamaged;
	UPROPERTY(BlueprintAssignable, Category = "Health") FOnHealed OnHealed;
	UPROPERTY(BlueprintAssignable, Category = "Health") FOnStagger OnStagger;
protected:
	virtual void BeginPlay() override;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Health") float Health = 0.0f;
};
