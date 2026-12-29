#include "Physics/EMNetworkSubsystem.h"
#include "WMS/WmsCopperBridge.h"

#include "Materials/MaterialStateComponent.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Physics/EMTuning.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"

namespace EMNetwork
{
	EMaterialType ClassifyMaterial(FName MaterialName)
	{
		// FName comparison is case-insensitive. Function-local statics keep
		// the table allocation-free per call and unity-blob-safe.
		static const FName WaterName(TEXT("Water"));
		static const FName IceName(TEXT("Ice"));
		static const FName SoilName(TEXT("Soil"));
		static const FName WoodName(TEXT("Wood"));
		static const FName CharcoalName(TEXT("Charcoal"));
		static const FName IronName(TEXT("Iron"));
		static const FName CopperName(TEXT("Copper"));
		static const FName MetalName(TEXT("Metal"));
		static const FName FleshName(TEXT("Flesh"));
		static const FName CrystalName(TEXT("Crystal"));
		static const FName AirName(TEXT("Air"));
		static const FName FiberName(TEXT("Fiber"));
		static const FName FoodName(TEXT("Food"));

		if (MaterialName == WaterName || MaterialName == IceName) return EMaterialType::Water;
		if (MaterialName == SoilName) return EMaterialType::Soil;
		if (MaterialName == WoodName || MaterialName == CharcoalName) return EMaterialType::Wood;
		if (MaterialName == IronName || MaterialName == CopperName || MaterialName == MetalName) return EMaterialType::Metal;
		if (MaterialName == FleshName) return EMaterialType::Flesh;
		if (MaterialName == CrystalName) return EMaterialType::Crystal;
		if (MaterialName == AirName) return EMaterialType::Air;
		if (MaterialName == FiberName) return EMaterialType::Fiber;
		if (MaterialName == FoodName) return EMaterialType::Food;
		// Stone/Glass/Bone/Lava/unknown: rock-like dielectric fallback.
		return EMaterialType::Stone;
	}

	float PhaseFactor(EMaterialType Type, EMaterialPhase Phase)
	{
		if (Type == EMaterialType::Water && Phase == EMaterialPhase::Solid)
		{
			return 1e-6f; // ice: water conducts, ice does not
		}
		return 1.0f;
	}

	float HumidityFactor(float Humidity01)
	{
		return 0.1f + 0.9f * FMath::Clamp(Humidity01, 0.f, 1.f);
	}

	float RelativePermittivity(EMaterialType Type, EMaterialPhase Phase)
	{
		switch (Type)
		{
		case EMaterialType::Water:
			if (Phase == EMaterialPhase::Solid) return 3.f;  // ice
			if (Phase == EMaterialPhase::Liquid) return 80.f;
			return 1.f; // steam/unlisted phase
		case EMaterialType::Stone: return 6.f;
		case EMaterialType::Wood: return 2.f;
		case EMaterialType::Metal: return 1.f; // conductor: tau -> 0, value irrelevant
		default: return 1.f; // unlisted classes: documented fallback debt
		}
	}

	bool IsConductorClass(EMaterialType Type)
	{
		return Type == EMaterialType::Metal;
	}

	float EffectiveSigma(const FMaterialProfile& Profile, float Humidity01)
	{
		const EMaterialType Type = ClassifyMaterial(Profile.MaterialName);
		return Profile.GetEffectiveConductivity() * PhaseFactor(Type, Profile.Phase) * HumidityFactor(Humidity01);
	}

	float EdgeConductance(const FEMNetworkNode& NodeA, const FEMNetworkNode& NodeB, float AreaM2, float LengthM)
	{
		const float SigmaA = NodeA.SigmaEffSm;
		const float SigmaB = NodeB.SigmaEffSm;
		if (SigmaA <= 0.f || SigmaB <= 0.f || AreaM2 <= 0.f)
		{
			return 0.f;
		}
		// Two half-length resistances in series:
		// R = L/(2*sigmaA*A) + L/(2*sigmaB*A)  =>  G = harmonic_mean * A / L.
		const float SigmaSeries = 2.f * SigmaA * SigmaB / (SigmaA + SigmaB);
		const float Length = FMath::Max(LengthM, MinEdgeLengthM);
		return SigmaSeries * AreaM2 / Length;
	}

	FEMNetworkSolution SolveNetwork(const TArray<FEMNetworkNode>& Nodes, const TArray<FEMNetworkEdge>& Edges, const TArray<float>& InjectionA, int32 Iterations)
	{
		FEMNetworkSolution Solution;
		const int32 NodeCount = Nodes.Num();
		Solution.PotentialV.Init(0.f, NodeCount);
		Solution.NodeResidualA.Init(0.f, NodeCount);
		Solution.EdgeCurrentA.Init(0.f, Edges.Num());
		Solution.IterationsUsed = 0;
		if (NodeCount == 0)
		{
			return Solution;
		}

		for (int32 Index = 0; Index < NodeCount; ++Index)
		{
			if (Nodes[Index].bFixedPotential)
			{
				Solution.PotentialV[Index] = Nodes[Index].FixedPotentialV;
			}
		}

		// Sparse adjacency + diagonal of the conductance Laplacian.
		struct FEMNetworkAdjacency
		{
			int32 Neighbor = INDEX_NONE;
			float ConductanceS = 0.f;
		};
		TArray<TArray<FEMNetworkAdjacency>> Adjacency;
		Adjacency.SetNum(NodeCount);
		TArray<float> DiagonalS;
		DiagonalS.Init(0.f, NodeCount);
		TArray<float> EdgeConductanceS;
		EdgeConductanceS.Init(0.f, Edges.Num());

		for (int32 EdgeIndex = 0; EdgeIndex < Edges.Num(); ++EdgeIndex)
		{
			const FEMNetworkEdge& Edge = Edges[EdgeIndex];
			if (!Nodes.IsValidIndex(Edge.A) || !Nodes.IsValidIndex(Edge.B) || Edge.A == Edge.B)
			{
				continue;
			}
			const float Conductance = EdgeConductance(Nodes[Edge.A], Nodes[Edge.B], Edge.AreaM2, Edge.LengthM);
			if (Conductance <= 0.f)
			{
				continue;
			}
			EdgeConductanceS[EdgeIndex] = Conductance;
			Adjacency[Edge.A].Add({ Edge.B, Conductance });
			Adjacency[Edge.B].Add({ Edge.A, Conductance });
			DiagonalS[Edge.A] += Conductance;
			DiagonalS[Edge.B] += Conductance;
		}

		// Gauss-Seidel: Vi = (sum_j Gij*Vj + Ii) / sum_j Gij. Fixed nodes
		// (ground/driven) are never updated; isolated nodes stay at 0.
		const int32 SweepCount = FMath::Clamp(Iterations, 1, 64);
		for (int32 Sweep = 0; Sweep < SweepCount; ++Sweep)
		{
			for (int32 Index = 0; Index < NodeCount; ++Index)
			{
				if (Nodes[Index].bFixedPotential || DiagonalS[Index] <= 0.f)
				{
					continue;
				}
				float Sum = InjectionA.IsValidIndex(Index) ? InjectionA[Index] : 0.f;
				for (const FEMNetworkAdjacency& Link : Adjacency[Index])
				{
					Sum += Link.ConductanceS * Solution.PotentialV[Link.Neighbor];
				}
				Solution.PotentialV[Index] = Sum / DiagonalS[Index];
			}
			++Solution.IterationsUsed;
		}

		// Gameplay clamp (floating networks without ground would drift).
		for (int32 Index = 0; Index < NodeCount; ++Index)
		{
			Solution.PotentialV[Index] = FMath::Clamp(Solution.PotentialV[Index], -EMTuning::ElectricPotentialLimit, EMTuning::ElectricPotentialLimit);
		}

		for (int32 EdgeIndex = 0; EdgeIndex < Edges.Num(); ++EdgeIndex)
		{
			const FEMNetworkEdge& Edge = Edges[EdgeIndex];
			if (EdgeConductanceS[EdgeIndex] > 0.f)
			{
				Solution.EdgeCurrentA[EdgeIndex] = EdgeConductanceS[EdgeIndex] * (Solution.PotentialV[Edge.A] - Solution.PotentialV[Edge.B]);
			}
		}

		for (int32 Index = 0; Index < NodeCount; ++Index)
		{
			float Residual = InjectionA.IsValidIndex(Index) ? -InjectionA[Index] : 0.f;
			for (const FEMNetworkAdjacency& Link : Adjacency[Index])
			{
				Residual += Link.ConductanceS * (Solution.PotentialV[Index] - Solution.PotentialV[Link.Neighbor]);
			}
			Solution.NodeResidualA[Index] = Residual;
		}

		return Solution;
	}

	float RelaxCharge(float ChargeC, const FEMNetworkNode& Node, float DeltaSeconds)
	{
		if (Node.bConductor)
		{
			return 0.f; // metal: tau -> 0, charge drains fully each step
		}
		if (Node.SigmaEffSm <= 0.f || ChargeC == 0.f || DeltaSeconds <= 0.f)
		{
			return ChargeC; // perfect dielectric: tau -> inf, charge held
		}
		const double Permittivity = static_cast<double>(Epsilon0) * FMath::Max(static_cast<double>(Node.EpsilonR), 1e-6);
		const double Exponent = -static_cast<double>(DeltaSeconds) * static_cast<double>(Node.SigmaEffSm) / Permittivity;
		if (Exponent < -700.0)
		{
			return 0.f;
		}
		return ChargeC * static_cast<float>(FMath::Exp(Exponent));
	}

	float InjectAndRelaxCharge(float ChargeC, float InjectA, const FEMNetworkNode& Node, float DeltaSeconds)
	{
		if (DeltaSeconds <= 0.f)
		{
			return ChargeC;
		}
		if (Node.bConductor)
		{
			return 0.f; // metal: tau -> 0, canonical steady state I*tau -> 0
		}
		if (Node.SigmaEffSm <= 0.f)
		{
			return ChargeC + InjectA * DeltaSeconds; // perfect dielectric: tau -> inf, pure accumulation
		}
		// Exact affine exponential step of dQ/dt = I - Q/tau. Splitting this
		// into "inject I*dt, then decay" (or the reverse) drifts the discrete
		// steady state away from the canonical Q = I*tau by O(dt/tau); the
		// closed form below holds Q = I*tau exactly at any dt.
		const double Permittivity = static_cast<double>(Epsilon0) * FMath::Max(static_cast<double>(Node.EpsilonR), 1e-6);
		const double Tau = Permittivity / static_cast<double>(Node.SigmaEffSm);
		const double Exponent = -static_cast<double>(DeltaSeconds) / Tau;
		const double InjectedSteadyState = static_cast<double>(InjectA) * Tau;
		if (Exponent < -700.0)
		{
			return static_cast<float>(InjectedSteadyState); // fully relaxed within the step
		}
		const double Decay = FMath::Exp(Exponent);
		return static_cast<float>(static_cast<double>(ChargeC) * Decay + InjectedSteadyState * (1.0 - Decay));
	}
}

void UEMNetworkSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UWorld* World = GetWorld())
	{
		// Fixed 0.1 s step (test-fixture idiom: dt = 0.1, never 1.0).
		World->GetTimerManager().SetTimer(TickHandle, this, &UEMNetworkSubsystem::TickNetwork, 0.1f, true);
	}
}

void UEMNetworkSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TickHandle);
	}
	NodeCharge.Empty();
	NodePotential.Empty();
	Injections.Empty();
	LastEdgeResults.Reset();
	ResetJouleStatistics();
	Super::Deinitialize();
}

void UEMNetworkSubsystem::TickNetwork()
{
	StepNetwork(0.1f);
}

UMaterialStateComponent* UEMNetworkSubsystem::FindMaterialComponent(const AActor* Actor) const
{
	return Actor ? Actor->FindComponentByClass<UMaterialStateComponent>() : nullptr;
}

void UEMNetworkSubsystem::SetAmbientHumidity(float Humidity01)
{
	AmbientHumidity = FMath::Clamp(Humidity01, 0.f, 1.f);
}

void UEMNetworkSubsystem::InjectCurrent(AActor* Actor, float Amperes, float Seconds)
{
	UMaterialStateComponent* Component = FindMaterialComponent(Actor);
	if (!Component || Amperes == 0.f || Seconds <= 0.f)
	{
		return;
	}
	FEMNetworkInjection& Injection = Injections.FindOrAdd(Component);
	Injection.Amperes += Amperes;
	Injection.RemainingS = FMath::Max(Injection.RemainingS, Seconds);
}

void UEMNetworkSubsystem::RestoreNodeCharge(const AActor* Actor,float Coulombs)
{
    check(IsInGameThread());
    auto* Node=FindMaterialComponent(Actor);
    if(!Node || !FMath::IsFinite(Coulombs)) return;
    if(Coulombs==0.f) NodeCharge.Remove(Node);
    else NodeCharge.Add(Node,Coulombs);
}

float UEMNetworkSubsystem::GetNodeCharge(const AActor* Actor) const
{
	UMaterialStateComponent* Component = FindMaterialComponent(Actor);
	return Component ? NodeCharge.FindRef(Component) : 0.f;
}

float UEMNetworkSubsystem::GetNodePotential(const AActor* Actor) const
{
	UMaterialStateComponent* Component = FindMaterialComponent(Actor);
	return Component ? NodePotential.FindRef(Component) : 0.f;
}

float UEMNetworkSubsystem::GetContactCurrent(const AActor* A, const AActor* B) const
{
	UMaterialStateComponent* ComponentA = FindMaterialComponent(A);
	UMaterialStateComponent* ComponentB = FindMaterialComponent(B);
	if (!ComponentA || !ComponentB)
	{
		return 0.f;
	}
	for (const FEMNetworkEdgeResult& Result : LastEdgeResults)
	{
		if (Result.A == ComponentA && Result.B == ComponentB)
		{
			return Result.CurrentA;
		}
		if (Result.A == ComponentB && Result.B == ComponentA)
		{
			return -Result.CurrentA;
		}
	}
	return 0.f;
}

float UEMNetworkSubsystem::GetBodyJouleEnergyJ(const AActor* Actor) const
{
	UMaterialStateComponent* Component = FindMaterialComponent(Actor);
	return Component ? BodyJouleEnergyJ.FindRef(Component) : 0.f;
}

void UEMNetworkSubsystem::ResetJouleStatistics()
{
	LastTickJouleEnergyJ = 0.f;
	TotalJouleEnergyJ = 0.f;
	BodyJouleEnergyJ.Empty();
}

void UEMNetworkSubsystem::StepNetwork(float DeltaSeconds)
{
	if (DeltaSeconds <= 0.f)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Prune destroyed bodies.
	for (auto It = Injections.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = NodeCharge.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = NodePotential.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = BodyJouleEnergyJ.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}

	const UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
	const TArray<FMaterialContactEdgeView> ContactEdges = Thermal ? Thermal->GetContactEdges() : TArray<FMaterialContactEdgeView>();

	// Nodes = contact endpoints + injection/charge owners (isolated bodies
	// still store charge).
	TArray<UMaterialStateComponent*> NodeComponents;
	TMap<UMaterialStateComponent*, int32> NodeIndex;
	auto AddNode = [&NodeComponents, &NodeIndex](UMaterialStateComponent* Component)
	{
		if (Component && !NodeIndex.Contains(Component))
		{
			NodeIndex.Add(Component, NodeComponents.Num());
			NodeComponents.Add(Component);
		}
	};
	for (const FMaterialContactEdgeView& View : ContactEdges)
	{
		AddNode(View.A);
		AddNode(View.B);
	}
	for (const auto& Pair : Injections)
	{
		AddNode(Pair.Key.Get());
	}
	for (const auto& Pair : NodeCharge)
	{
		AddNode(Pair.Key.Get());
	}

	const int32 NodeCount = NodeComponents.Num();
	TArray<EMNetwork::FEMNetworkNode> Nodes;
	Nodes.SetNum(NodeCount);
	for (int32 Index = 0; Index < NodeCount; ++Index)
	{
		const FMaterialProfile& Profile = NodeComponents[Index]->Profile;
		const EMaterialType Type = EMNetwork::ClassifyMaterial(Profile.MaterialName);
		EMNetwork::FEMNetworkNode& Node = Nodes[Index];
		Node.SigmaEffSm = EMNetwork::EffectiveSigma(Profile, AmbientHumidity);
		Node.EpsilonR = EMNetwork::RelativePermittivity(Type, Profile.Phase);
		Node.bConductor = EMNetwork::IsConductorClass(Type);
		// Ground: Soil/Water class nodes are sinks pinned to V = 0.
		Node.bFixedPotential = (Type == EMaterialType::Soil || Type == EMaterialType::Water);
		Node.FixedPotentialV = 0.f;
	}

	TArray<EMNetwork::FEMNetworkEdge> Edges;
	TArray<FMaterialContactEdgeView> KeptViews;
	for (const FMaterialContactEdgeView& View : ContactEdges)
	{
		if (!View.A || !View.B || View.AreaM2 <= 0.f)
		{
			continue;
		}
		const int32* IndexA = NodeIndex.Find(View.A);
		const int32* IndexB = NodeIndex.Find(View.B);
		const AActor* OwnerA = View.A->GetOwner();
		const AActor* OwnerB = View.B->GetOwner();
		if (!IndexA || !IndexB || !OwnerA || !OwnerB)
		{
			continue;
		}
		// L = center-to-center distance of the owning bodies, meters.
		const float LengthM = static_cast<float>(FVector::Dist(OwnerA->GetActorLocation(), OwnerB->GetActorLocation())) / 100.f;
		EMNetwork::FEMNetworkEdge Edge;
		Edge.A = *IndexA;
		Edge.B = *IndexB;
		Edge.AreaM2 = View.AreaM2;
		Edge.LengthM = FMath::Max(LengthM, EMNetwork::MinEdgeLengthM);
		Edges.Add(Edge);
		KeptViews.Add(View);
	}

	TArray<float> InjectionA;
	InjectionA.Init(0.f, NodeCount);
	for (const auto& Pair : Injections)
	{
		UMaterialStateComponent* Component = Pair.Key.Get();
		if (Component && Pair.Value.RemainingS > 0.f)
		{
			if (const int32* Index = NodeIndex.Find(Component))
			{
				InjectionA[*Index] += Pair.Value.Amperes;
			}
		}
	}

	const EMNetwork::FEMNetworkSolution Solution = EMNetwork::SolveNetwork(Nodes, Edges, InjectionA, EMNetwork::SolverIterations);

	// Publish potentials and edge currents (game thread only, no async).
	NodePotential.Empty();
	for (int32 Index = 0; Index < NodeCount; ++Index)
	{
		NodePotential.Add(NodeComponents[Index], Solution.PotentialV[Index]);
	}
	LastEdgeResults.Reset();
	for (int32 EdgeIndex = 0; EdgeIndex < Edges.Num(); ++EdgeIndex)
	{
		FEMNetworkEdgeResult Result;
		Result.A = KeptViews[EdgeIndex].A;
		Result.B = KeptViews[EdgeIndex].B;
		Result.CurrentA = Solution.EdgeCurrentA[EdgeIndex];
		LastEdgeResults.Add(Result);
	}

	// C3/EM2 Joule heating: per edge P = G*dV^2 (W), E = P*dt (J). The edge
	// energy is split equally between the endpoint bodies via ApplyHeatEnergy
	// (E/2 each); grounded Soil/Water nodes are bodies too and receive their
	// half, so energy never vanishes. Phase plateaus live inside
	// ApplyHeatEnergy (MAT-H1); the SI ledger does not track heat (LOG-21),
	// hence the public joule accumulators for the analytical seam check.
	LastTickJouleEnergyJ = 0.f;
	for (int32 EdgeIndex = 0; EdgeIndex < Edges.Num(); ++EdgeIndex)
	{
		const EMNetwork::FEMNetworkEdge& Edge = Edges[EdgeIndex];
		const float Conductance = EMNetwork::EdgeConductance(Nodes[Edge.A], Nodes[Edge.B], Edge.AreaM2, Edge.LengthM);
		if (Conductance <= 0.f)
		{
			continue;
		}
		const float DeltaV = Solution.PotentialV[Edge.A] - Solution.PotentialV[Edge.B];
		const float EnergyJ = Conductance * DeltaV * DeltaV * DeltaSeconds;
		if (EnergyJ <= 0.f)
		{
			continue;
		}
        if(!FMath::IsFinite(EnergyJ)) continue;
        FWmsWriteScope AdmitA(KeptViews[EdgeIndex].A->GetOwner()), AdmitB(KeptViews[EdgeIndex].B->GetOwner());
        if(!AdmitA.Allowed() || !AdmitB.Allowed()) continue;
		LastTickJouleEnergyJ += EnergyJ;
		TotalJouleEnergyJ += EnergyJ;
		const float HalfEnergyJ = EnergyJ * 0.5f;
		UMaterialStateComponent* BodyA = KeptViews[EdgeIndex].A;
		UMaterialStateComponent* BodyB = KeptViews[EdgeIndex].B;
		BodyA->ApplyHeatEnergy(HalfEnergyJ);
		BodyB->ApplyHeatEnergy(HalfEnergyJ);
		BodyJouleEnergyJ.FindOrAdd(BodyA) += HalfEnergyJ;
		BodyJouleEnergyJ.FindOrAdd(BodyB) += HalfEnergyJ;
	}

	// Charge store: exact step of dQ/dt = I - Q/tau (tau = eps/sigma), steady
	// state Q = I*tau.
	for (int32 Index = 0; Index < NodeCount; ++Index)
	{
		UMaterialStateComponent* Component = NodeComponents[Index];
		float Charge = EMNetwork::InjectAndRelaxCharge(NodeCharge.FindRef(Component), InjectionA[Index], Nodes[Index], DeltaSeconds);
		if (Charge != 0.f)
		{
			NodeCharge.Add(Component, Charge);
		}
		else
		{
			NodeCharge.Remove(Component);
		}
	}

	// Expire current sources.
	for (auto It = Injections.CreateIterator(); It; ++It)
	{
		It.Value().RemainingS -= DeltaSeconds;
		if (It.Value().RemainingS <= 0.f)
		{
			It.RemoveCurrent();
		}
	}
}
