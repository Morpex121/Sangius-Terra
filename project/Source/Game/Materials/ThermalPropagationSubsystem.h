#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ThermalPropagationSubsystem.generated.h"

class UMaterialStateComponent;

namespace Chaos
{
class FSingleParticlePhysicsProxy;
}

// Game-thread view of one persistent Chaos contact edge between two registered
// material bodies. Normal/Location are the manifold anchor in world space;
// AreaM2 is the contact-patch estimate built from the touching manifold points.
struct FMaterialContactEdgeView
{
	UMaterialStateComponent* A = nullptr;
	UMaterialStateComponent* B = nullptr;
	FVector Normal = FVector::ZeroVector;
	FVector Location = FVector::ZeroVector;
	float AreaM2 = 0.f;
};

// Diagnostic counters of the physics-thread contact feed (read on game thread).
struct FThermalContactFeedStats
{
	uint64 Steps = 0;
	uint64 ConstraintsVisited = 0;
	uint64 RecordsEnqueued = 0;
};

// Heat propagation and the persistent material contact graph. The graph is
// fed by a PreSolve sim callback that reads the solver collision container
// every physics step (resting and sleeping contacts included, no proximity
// scan) and consumed by PropagateHeat and MaterialContactReactions.
// Game thread only for all public members.
UCLASS()
class GAME_API UThermalPropagationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	void PropagateHeat();

	// Component lifecycle feeds the shared body registry.
	void RegisterMaterial(UMaterialStateComponent* Component);
	void UnregisterMaterial(UMaterialStateComponent* Component);

	// Current persistent contact edges (undirected, A/B deduplicated).
	TArray<FMaterialContactEdgeView> GetContactEdges() const;
    // Consume pending solver reports without advancing heat or reaction time.
    void RefreshElectricalContacts() { DrainContactBatches(); }
	int32 GetRegisteredBodyCount() const { return Registry.Num(); }
	FThermalContactFeedStats GetContactFeedStats() const;

private:
	struct FBodyRegistration
	{
		Chaos::FSingleParticlePhysicsProxy* Proxy = nullptr;
		TWeakObjectPtr<UMaterialStateComponent> Component;
	};

	struct FMaterialContactEdge
	{
		TWeakObjectPtr<UMaterialStateComponent> A;
		TWeakObjectPtr<UMaterialStateComponent> B;
		FVector Normal = FVector::ZeroVector;
		FVector Location = FVector::ZeroVector;
		float AreaM2 = 0.f;
		int32 LastSeenTick = -1;
		float PreviousKelvinA = -1.f;
		float PreviousKelvinB = -1.f;
	};

	class FMaterialContactSimCallback;

	void EnsureSimCallbackRegistered();
	void DrainContactBatches();
	bool TryRegisterBody(UMaterialStateComponent* Component);
	void RemoveEdgesFor(UMaterialStateComponent* Component);
	UMaterialStateComponent* ResolveBody(uint32 UniqueIdx);
	friend class FRuntime3PairTest;
	void ApplyPair(UMaterialStateComponent* A, UMaterialStateComponent* B, float AreaM2, float DeltaSeconds, bool PhaseAware=false);

	FTimerHandle TickHandle;

	FMaterialContactSimCallback* SimCallback = nullptr;

	// Chaos particle UniqueIdx -> owning material component.
	TMap<uint32, FBodyRegistration> Registry;
	// Sorted (uidA, uidB) -> persistent edge.
	TMap<uint64, FMaterialContactEdge> ContactGraph;
	TArray<TWeakObjectPtr<UMaterialStateComponent>> PendingRegistrations;
	int32 TickCounter = 0;
};
