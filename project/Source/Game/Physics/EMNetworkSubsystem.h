#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Materials/MaterialProfile.h"
#include "Runes/FieldState.h"
#include "Physics/PhysicalUnits.h"
#include "EMNetworkSubsystem.generated.h"

class UMaterialStateComponent;
class UThermalPropagationSubsystem;
class AActor;

// C1/EM1: quasi-static resistive network ON TOP of the persistent material
// contact graph (UThermalPropagationSubsystem::GetContactEdges). No new mesh,
// no async. Kirchhoff current law, sparse Laplacian, Gauss-Seidel sweeps.
//
// Units: FMaterialProfile::ElectricalConductivity is interpreted as S/m on the
// game scale (Iron 1.0, Copper 5.8, Wood 1e-4). The network is SI-equivalent:
// G in S, R in Ohm, V in V, I in A, stored charge in C, energy in J.
//
// Debts (NOT in this gate): per-node humidity from FEnvironmentState (ambient
// value is global for now), unification of node charge with
// URunePhysicsComponent::StoredCharge.
// C3/EM2: Joule heating P = G*dV^2 -> ApplyHeatEnergy(E/2) per endpoint body
// (grounded Soil/Water bodies included), with public joule statistics for the
// analytical thermal-seam test (the SI ledger does not track heat, LOG-21).
namespace EMNetwork
{
	// Vacuum permittivity, F/m.
	constexpr float Epsilon0 = static_cast<float>(PhysicalUnits::VacuumPermittivity);

	// Gauss-Seidel sweeps per tick (spec budget: 5..10).
	constexpr int32 SolverIterations = 8;

	// Lower clamp for the center-to-center edge length, m (coincident bodies).
	constexpr float MinEdgeLengthM = 0.01f;

	// One network node = one material body. SigmaEffSm already includes the
	// phase and humidity factors. bFixedPotential pins the node (ground is
	// FixedPotentialV = 0). bConductor marks metal class: relaxation tau -> 0.
	struct FEMNetworkNode
	{
		float SigmaEffSm = 0.f;
		float EpsilonR = 1.f;
		bool bConductor = false;
		bool bFixedPotential = false;
		float FixedPotentialV = 0.f;
	};

	// One contact edge. Conductance is derived: G = sigma_series * A / L with
	// sigma_series the harmonic mean of the endpoint conductivities (each body
	// contributes half of the center-to-center path, resistances in series).
	struct FEMNetworkEdge
	{
		int32 A = INDEX_NONE;
		int32 B = INDEX_NONE;
		float AreaM2 = 0.f;
		float LengthM = 1.f;
	};

	struct FEMNetworkSolution
	{
		// Per node, V (clamped to +/- EMTuning::ElectricPotentialLimit).
		TArray<float> PotentialV;
		// Per input edge, signed A->B, A.
		TArray<float> EdgeCurrentA;
		// Per node: sum G*(Vi-Vj) - I_injected, A (Kirchhoff residual).
		TArray<float> NodeResidualA;
		int32 IterationsUsed = 0;
	};

	// Explicit material-class table keyed by profile name (case-insensitive).
	// Water/Ice -> Water (phase separates ice), Iron/Copper -> Metal,
	// Soil -> Soil (ground). Unknown names fall back to Stone (rock-like
	// dielectric, not grounded).
	GAME_API EMaterialType ClassifyMaterial(FName MaterialName);
    inline EMaterialType ClassOf(const FMaterialProfile& P)
    {
        return !P.CatalogOriginId.IsNone() && P.CatalogOriginId==P.MaterialName ?
            P.CatalogPhysicalType : ClassifyMaterial(P.MaterialName);
    }

	// Explicit (MaterialType, Phase) table: Water+Liquid -> 1, Water+Solid
	// (ice) -> 1e-6, every other pair -> 1. Water conducts, ice does not.
	GAME_API float PhaseFactor(EMaterialType Type, EMaterialPhase Phase);

	// 0.1 + 0.9*humidity: monotone, dry 0.1 -> wet 1.0.
	GAME_API float HumidityFactor(float Humidity01);

	// Explicit epsilon_r table: water 80, ice ~3, stone ~6, wood ~2. Metal is
	// a conductor (tau -> 0 via IsConductorClass, epsilon_r irrelevant).
	// Unlisted classes fall back to 1 (documented debt).
	GAME_API float RelativePermittivity(EMaterialType Type, EMaterialPhase Phase);

	GAME_API bool IsConductorClass(EMaterialType Type);

	// sigma_eff = GetEffectiveConductivity() * PhaseFactor * HumidityFactor, S/m.
	GAME_API float EffectiveSigma(const FMaterialProfile& Profile, float Humidity01);

	// G = harmonic_mean(sigmaA, sigmaB) * AreaM2 / LengthM, S. Zero if either
	// endpoint is insulating or the patch has no area.
	GAME_API float EdgeConductance(const FEMNetworkNode& NodeA, const FEMNetworkNode& NodeB, float AreaM2, float LengthM);

	// Pure solver core: sparse Laplacian over nodes, Gauss-Seidel sweeps.
	// InjectionA is per-node current source, A (may be shorter than Nodes).
	// Fixed-potential nodes (ground/driven) are never updated. Testable
	// without any physics.
	GAME_API FEMNetworkSolution SolveNetwork(const TArray<FEMNetworkNode>& Nodes, const TArray<FEMNetworkEdge>& Edges, const TArray<float>& InjectionA, int32 Iterations = SolverIterations);

	// Charge relaxation dQ/dt = -Q/tau, tau = eps0*eps_r/sigma, exact
	// exponential decay over DeltaSeconds. Conductor class: tau -> 0, charge
	// drains fully. sigma <= 0 (perfect dielectric): tau -> inf, charge held.
	GAME_API float RelaxCharge(float ChargeC, const FEMNetworkNode& Node, float DeltaSeconds);

	// Exact step of the canonical driven relaxation dQ/dt = I - Q/tau over
	// DeltaSeconds with constant injection I:
	//   Q' = Q*exp(-dt/tau) + I*tau*(1 - exp(-dt/tau)).
	// Steady state is Q = I*tau for ANY dt (no operator-splitting drift).
	// Conductor class: tau -> 0, Q' = 0. sigma <= 0: tau -> inf, Q' = Q + I*dt.
	GAME_API float InjectAndRelaxCharge(float ChargeC, float InjectA, const FEMNetworkNode& Node, float DeltaSeconds);
}

// World subsystem owning the EM network. Feeds the contact graph into the
// pure solver on a fixed 0.1 s timer (game thread only, no async). The network
// owns node charge itself (TMap node->coulombs); InjectCurrent drives both the
// solver current source and the charge store. Ground: Soil/Water class nodes
// are pinned to V = 0.
UCLASS()
class GAME_API UEMNetworkSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	// One network step: contact graph -> solver -> potentials/currents/charge.
	// Public so tests can step deterministically; the timer calls it in game.
	void StepNetwork(float DeltaSeconds);

	// Inject Amperes into the actor's material node for Seconds seconds.
	UFUNCTION(BlueprintCallable, Category = "EM")
	void InjectCurrent(AActor* Actor, float Amperes, float Seconds);
    bool AcceptsCurrent(const AActor* Actor) const;
    void ReadInjection(const AActor* Actor,float& Amperes,float& Seconds,float* WaitS=nullptr) const;
    bool RestoreInjection(const AActor* Actor,float Amperes,float Seconds,float WaitS=-1.f);
    static bool ValidInjection(float Amperes,float Seconds,float WaitS=-1.f)
    {
        return (WaitS==-1.f || (WaitS>=0.f && WaitS<=.35f && (Seconds>0.f || WaitS==0.f))) &&
            FMath::IsFinite(Amperes) && FMath::IsFinite(Seconds) &&
            (Seconds>0.f || (Seconds==0.f && Amperes==0.f));
    }

	// Stored node charge, C (0 if the actor has no material node).
	UFUNCTION(BlueprintPure, Category = "EM")
	float GetNodeCharge(const AActor* Actor) const;
    void RestoreNodeCharge(const AActor* Actor,float Coulombs);
    // Call only after publishing the replacement(s). A null carrier means
    // the cut ledger already owns the partition. External electrodes detach.
    void RetireFracturedNode(const AActor* Source,const AActor* Carrier=nullptr);

	// Last solved node potential, V (0 if unknown).
	UFUNCTION(BlueprintPure, Category = "EM")
	float GetNodePotential(const AActor* Actor) const;

	// Last solved current through the contact between A and B, signed A->B, A
	// (0 if the bodies are not in contact).
	UFUNCTION(BlueprintPure, Category = "EM")
	float GetContactCurrent(const AActor* A, const AActor* B) const;

    // Field averaged over the last EM interval, including time after pulse expiry.
    // The observer never samples its own incident edges.
    FVector SampleMagneticTesla(const FVector& PointCm,const AActor* Observer) const;
    static FVector SegmentTesla(const FVector& A,const FVector& B,const FVector& PointM,
                                double CurrentA,double AreaM2);

    // World background (0..1). Local vapor is sampled separately per conductor.
	UFUNCTION(BlueprintCallable, Category = "EM")
	void SetAmbientHumidity(float Humidity01);

	UFUNCTION(BlueprintPure, Category = "EM")
	float GetAmbientHumidity() const;

	// C3/EM2: total edge energy dissipated in the last StepNetwork, J
	// (sum of G*dV^2*dt over the contact edges).
	UFUNCTION(BlueprintPure, Category = "EM")
	float GetLastTickJouleEnergyJ() const { return LastTickJouleEnergyJ; }

	// C3/EM2: cumulative dissipated edge energy since creation or
	// ResetJouleStatistics, J.
	UFUNCTION(BlueprintPure, Category = "EM")
	float GetTotalJouleEnergyJ() const { return TotalJouleEnergyJ; }
    FString RecentPulseText() const;

	// C3/EM2: cumulative Joule energy received by the actor's body through
	// ApplyHeatEnergy (its half of every touching edge), J. Grounded bodies
	// accumulate too. 0 if the actor has no material node.
	UFUNCTION(BlueprintPure, Category = "EM")
	float GetBodyJouleEnergyJ(const AActor* Actor) const;

	// C3/EM2: zero the tick/total/per-body Joule accumulators (test seam).
	UFUNCTION(BlueprintCallable, Category = "EM")
	void ResetJouleStatistics();

private:
	struct FEMNetworkInjection
	{
		float Amperes = 0.f;
		float RemainingS = 0.f;
        uint64 AwaitStep = 0;
        float ContactWaitS = 0.f;
	};

	struct FEMNetworkEdgeResult
	{
		TWeakObjectPtr<UMaterialStateComponent> A;
		TWeakObjectPtr<UMaterialStateComponent> B;
		float CurrentA = 0.f;
        double MeanCurrentA = 0.;
        double AreaM2 = 0.;
        FVector StartM = FVector::ZeroVector;
        FVector EndM = FVector::ZeroVector;
	};

	void TickNetwork();
    void ArmContact(UMaterialStateComponent* Node,FEMNetworkInjection& Source);
	UMaterialStateComponent* FindMaterialComponent(const AActor* Actor) const;

	// A stale thermal contact must not reintroduce a retired electrode.
    TSet<TWeakObjectPtr<UMaterialStateComponent>> RetiredNodes;

    // Node charge store, C. Keyed by material component (node identity).
	TMap<TWeakObjectPtr<UMaterialStateComponent>, float> NodeCharge;
	TMap<TWeakObjectPtr<UMaterialStateComponent>, float> NodePotential;
	TMap<TWeakObjectPtr<UMaterialStateComponent>, FEMNetworkInjection> Injections;
	TArray<FEMNetworkEdgeResult> LastEdgeResults;

	// C3/EM2 Joule accumulators, J (game thread only, published like C1).
	float LastTickJouleEnergyJ = 0.f;
	float TotalJouleEnergyJ = 0.f;
	TMap<TWeakObjectPtr<UMaterialStateComponent>, float> BodyJouleEnergyJ;

	double PulseUntilS=-1.;
    double PulseFieldT=0.;
    float PulsePeakA=0.f;
    float PulseHumidity=0.f;
    uint64 MagneticEpoch=0;
    float PulseJ=0.f;
    bool bPulseFieldSampled=false;
    float AmbientHumidity = 0.5f;
	FTimerHandle TickHandle;
};
