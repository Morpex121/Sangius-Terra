#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "RunePhysicsWorldSubsystem.generated.h"

class URunePhysicsComponent;

/** World coordinator for the opt-in rune physics runtime: owns the fixed 1/60 logic step,
 * passive relaxation/DoT/status updates, pair heat exchange and contact charge flow.
 * Components register in BeginPlay and unregister in EndPlay. */
UCLASS()
class GAME_API URunePhysicsWorldSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// ~USubsystem / UTickableWorldSubsystem
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	void RegisterComponent(URunePhysicsComponent* Component);
	void UnregisterComponent(URunePhysicsComponent* Component);

	/** World-context accessor for the coordinator (Blueprint/Python friendly). */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics", meta = (WorldContext = "WorldContextObject"))
	static URunePhysicsWorldSubsystem* GetCoordinator(const UObject* WorldContextObject);

	/** --- Diagnostics for tests --- */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Diagnostics")
	int32 GetRegisteredComponentCount() const { return Components.Num(); }

	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Diagnostics")
	int32 GetActivePairCount() const { return ContactPairs.Num(); }

	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Diagnostics")
	int32 GetDroppedSteps() const { return DroppedSteps; }

	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Diagnostics")
	int32 GetExchangeSteps() const { return ExchangeSteps; }

	/** Sim-LOD: near+medium bodies counted against ActiveBodyBudget last step. */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Diagnostics")
	int32 GetLastFullSimCount() const { return LastFullSimCount; }
	/** Player pawn location, or origin when no pawn (editor/tests). */
	FVector GetSimLodReferenceLocation() const;

	/** Registered components (read-only): consumed by the LOG-47 wind layer for
	 * per-tier force/breeze/fire-spread composition without a second registry. */
	const TArray<TWeakObjectPtr<URunePhysicsComponent>>& GetRegisteredComponents() const { return Components; }

	/** Broadphase saturation diagnostics: candidate contact pairs beyond the
	 * MaxCachedPairs window, accumulated across refreshes (fairness rotation
	 * guarantees every candidate pair still cycles into the window). */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Diagnostics")
	int32 GetDroppedPairCount() const { return DroppedPairCount; }

	/** Candidate pairs (pre-cap) found by the last broadphase refresh. */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Diagnostics")
	int32 GetBroadphaseCandidatesLast() const { return BroadphaseCandidatesLast; }

	/** Duration of the last broadphase refresh, microseconds (load diagnostics). */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Diagnostics")
	double GetBroadphaseMicrosecondsLast() const { return BroadphaseMicrosecondsLast; }

	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Diagnostics")
	float GetAccumulatorSeconds() const { return FixedAccumulator; }

	/** Stable identity of every cached contact pair for set-level diagnostics:
	 * "OwnerA|OwnerB" with the two owner names sorted, one entry per live pair.
	 * Read-only; intended for tests that must know EXACTLY which pairs the
	 * broadphase cache is servicing (identity, not just counts). */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Diagnostics")
	TArray<FString> GetContactPairIds() const;

private:
	struct FContactPair
	{
		TWeakObjectPtr<URunePhysicsComponent> A;
		TWeakObjectPtr<URunePhysicsComponent> B;
		/** Pair conductivity, dimensionless gameplay k. */
		float PairConductivity = 0.0f;
	};

	/** Rebuilds the cached contact pair list (broadphase, every 0.1 s). */
	void RefreshContacts();

	/** One fixed step: passive updates, charge decay/contact flow, pair heat exchange. */
	void StepWorld(float DeltaSeconds);
	void StepCatalogRadiation(float DeltaSeconds);
	float RadiationElapsed = 0.f;
	int32 RadiationCursor = 0;
	using FRadiationKey = TPair<TWeakObjectPtr<URunePhysicsComponent>, TWeakObjectPtr<URunePhysicsComponent>>;
	TMap<FRadiationKey, double> RadiationRemainders;
	void StepBlackHoles(float DeltaSeconds);

	/** Applies contact charge flow for one component with the given pair conductivity sums. */
	void StepChargeFlow(URunePhysicsComponent* Component, const TArray<TPair<TWeakObjectPtr<URunePhysicsComponent>, float>>& ContactSum, class FTerraSystemLinks* Links);

	/** Registered opt-in components (weak; EndPlay unregisters). */
	UPROPERTY()
	TArray<TWeakObjectPtr<URunePhysicsComponent>> Components;

	/** Cached contact pairs. */
	TArray<FContactPair> ContactPairs;

	/** Fixed-step accumulator, seconds. */
	float FixedAccumulator = 0.0f;

	/** Seconds since the last broadphase refresh. */
	float BroadphaseAge = 0.0f;

	/** Diagnostics counters. */
	int32 DroppedSteps = 0;
	int32 LastFullSimCount = 0;
	int32 ExchangeSteps = 0;

	/** Broadphase candidates beyond the pair-cache window (saturation pressure). */
	int32 DroppedPairCount = 0;

	/** Fairness rotation offset into the candidate pair list; incremented each
	 * refresh that saturates the MaxCachedPairs window so every candidate pair
	 * cycles into the cache over time instead of a fixed subset being dropped. */
	int32 PairRotationOffset = 0;

	/** Candidate pairs found by the last broadphase refresh, before the cap. */
	int32 BroadphaseCandidatesLast = 0;

	/** Wall-clock duration of the last broadphase refresh, microseconds. */
	double BroadphaseMicrosecondsLast = 0.0;

	friend class URunePhysicsComponent;
};
