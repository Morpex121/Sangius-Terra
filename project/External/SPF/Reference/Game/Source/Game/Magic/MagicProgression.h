#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Runes/RuneTypes.h"
#include "MagicProgression.generated.h"

UCLASS(ClassGroup=(Magic), meta=(BlueprintSpawnableComponent))
class GAME_API UMagicProgression : public UActorComponent
{
    GENERATED_BODY()

public:
    UMagicProgression();

    UFUNCTION(BlueprintPure, Category="Magic|Progression")
    int32 GetMagicLevel() const { return KnownRunes.Num(); }

    UFUNCTION(BlueprintPure, Category="Magic|Progression")
    bool KnowsRune(ERuneId Rune) const { return KnownRunes.Contains(Rune); }

    UFUNCTION(BlueprintPure, Category="Magic|Progression")
    float GetDiscoveryProgress(ERuneId Rune) const;

    UFUNCTION(BlueprintCallable, Category="Magic|Progression")
    void OnRuneCast(ERuneId Rune);

private:
    UPROPERTY(VisibleAnywhere, Category="Magic|Progression")
    TMap<ERuneId, float> DiscoveryProgress;

    UPROPERTY(VisibleAnywhere, Category="Magic|Progression")
    TSet<ERuneId> KnownRunes;
};
