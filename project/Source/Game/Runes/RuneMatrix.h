#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "FieldState.h"
#include "RuneTypes.h"
#include "RunePhysicsTypes.h"
#include "RuneMatrix.generated.h"

class AActor;

UCLASS(BlueprintType, Blueprintable)
class GAME_API URuneMatrix : public UObject
{
	GENERATED_BODY()

public:
	/** Applies individual runes, adjacent pair interactions and adjacent triple interactions,
	 * then evaluates the chain-wide thermal shock from the peak/trough temperature range and clamps.
	 * Invalid chains return Initial unchanged.
	 */
	UFUNCTION(BlueprintCallable, Category = "Runes")
	static FFieldState ApplyChain(const FRuneChain& Chain, const FFieldState& Initial, const FEnvironmentState& Env);

	/** Strict variant: rejects non-finite inputs/results before publishing Output. */
	static bool TryApplyChain(const FRuneChain& Chain, const FFieldState& Initial,
		const FEnvironmentState& Env, FFieldState& OutState);

	/** Sums strength raised to 1.2 for all runes; invalid chains return zero. */
	UFUNCTION(BlueprintPure, Category = "Runes")
	static float CalculateCost(const FRuneChain& Chain);

	/** True when the chain's thermal shock exceeds the environment's fracture threshold. */
	UFUNCTION(BlueprintCallable, Category = "Runes")
	static bool ShouldFracture(const FFieldState& State, const FEnvironmentState& Env);

	/** Casts a rune chain at an actor, inferring its dominant material from the first static mesh material, and hides it if the field fractures it. */
	static bool CastChainAtActor(AActor* Target, const TArray<FRune>& Chain);

	/** Structured dispatcher: a target with a URunePhysicsComponent takes the opt-in Step 3B
	 * runtime path (never the legacy one); every other target keeps the legacy Step 3A path verbatim.
	 * A default-constructed context casts along +X. */
	UFUNCTION(BlueprintCallable, Category = "Runes")
	static FRuneCastOutcome CastChainAtActorDetailed(
		AActor* Target, const TArray<FRune>& Chain, const FRuneCastContext& Context);

	static FRuneCastOutcome CastChainAtActorDetailed(
		AActor* Target, const TArray<FRune>& Chain, const FRuneCastContext& Context,
		FFieldState* OutResult, bool bApplyLegacyEffects = true);

	/** Applies the interaction of two adjacent runes; only meaningful pairs have an effect. */
	static void ApplyPairInteraction(ERuneId A, ERuneId B, FFieldState& S, const FEnvironmentState& Env);

	/** Applies the interaction of three adjacent runes; only meaningful triples have an effect. */
	static void ApplyTripleInteraction(ERuneId A, ERuneId B, ERuneId C, FFieldState& S, const FEnvironmentState& Env);

private:
	/** Four-phase chain evaluation used by ApplyChain. */
	static void ApplyChainInternal(const FRuneChain& Chain, FFieldState& S, const FEnvironmentState& Env);
};