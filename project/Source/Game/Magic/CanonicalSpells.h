#pragma once

#include "CoreMinimal.h"
#include "Runes/RuneTypes.h"
#include "CanonicalSpells.generated.h"

class AActor;

USTRUCT(BlueprintType)
struct GAME_API FCanonicalSpell
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Magic|Spell")
    FName Name;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Magic|Spell")
    TArray<ERuneId> Chain;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Magic|Spell")
    float Magnitude = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Magic|Spell")
    float ResonanceCost = 0.0f;
};

class GAME_API FCanonicalSpells
{
public:
    static const TArray<FCanonicalSpell>& GetRegisteredSpells();
    static const FCanonicalSpell* FindSpell(FName SpellName);
    // Shared by the canonical API and the already paid cursor dispatch.
    static bool InjectLightning(AActor* Target,float Scale=1.f);

    /** Spends the canonical chain and evaluates it as a field cast for the supplied actor.
     *  Target (optional) receives targeted spell effects: Lightning injects a current
     *  impulse into the target's EM network node instead of dealing instant damage. */
    static bool ApplyCanonicalSpell(AActor* Caster, FName SpellName, AActor* Target = nullptr);
};
