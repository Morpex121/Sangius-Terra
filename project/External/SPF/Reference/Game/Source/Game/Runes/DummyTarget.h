#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DummyTarget.generated.h"

class UStaticMeshComponent;
class UHealthComponent;

UCLASS()
class GAME_API ADummyTarget : public AActor
{
	GENERATED_BODY()

public:
	ADummyTarget();

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MeshComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UHealthComponent> HealthComp;
};
