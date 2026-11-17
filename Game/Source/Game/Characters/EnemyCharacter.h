// Enemy character for Sangius Terra: combat target with health and AI.
// Blueprint: BP_EnemyCharacter in Content/SangiusTerra/Characters/

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "EnemyCharacter.generated.h"

class UHealthComponent;
class UEnemyComponent;
UCLASS(Abstract)
class GAME_API AEnemyCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    AEnemyCharacter();

protected:
    virtual void BeginPlay() override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
    TObjectPtr<UHealthComponent> Health;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
    TObjectPtr<UEnemyComponent> EnemyAI;
};
