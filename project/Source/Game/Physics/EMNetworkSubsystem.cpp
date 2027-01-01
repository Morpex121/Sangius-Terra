#include "Physics/EMNetworkSubsystem.h"
#include "AM/AMNumericalCore.h"
#include "AM/Convergence/ConservativeTransfer.h"
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemLinks.h"
#include "WMS/WmsCopperBridge.h"

#include "Materials/MaterialStateComponent.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Physics/EMTuning.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"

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
		const EMaterialType Type = ClassOf(Profile);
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
    // Shared worlds dispatch this subsystem from the fixed physics clock.
    if(FTerraWorldFrame::Get(&InWorld)) return;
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
	RetiredNodes.Reset();
	NodeCharge.Empty();
	NodePotential.Empty();
	Injections.Empty();
	LastEdgeResults.Reset();
	ResetJouleStatistics();
	Super::Deinitialize();
}

FVector UEMNetworkSubsystem::SegmentTesla(const FVector& A,const FVector& B,const FVector& PointM,
    double CurrentA,double AreaM2)
{
    if(CurrentA==0. || !FMath::IsFinite(CurrentA) || !(AreaM2>0.) || !FMath::IsFinite(AreaM2) ||
        A.ContainsNaN() || B.ContainsNaN() || PointM.ContainsNaN()) return FVector::ZeroVector;
    const FVector Wire=B-A;
    const double Length=Wire.Size();
    if(!(Length>UE_DOUBLE_SMALL_NUMBER)) return FVector::ZeroVector;
    const FVector Axis=Wire/Length;
    const FVector Offset=PointM-A;
    const double Z=FVector::DotProduct(Offset,Axis);
    const FVector Radial=Offset-Axis*Z;
    // Finite straight-segment Biot-Savart integral with a smooth core.
    // Core radius is the equivalent contact disk, not a material constant.
    const double D2=Radial.SizeSquared()+AreaM2/UE_DOUBLE_PI;
    const double Other=Length-Z;
    const double Ends=Z/FMath::Sqrt(D2+Z*Z)+Other/FMath::Sqrt(D2+Other*Other);
    return FVector::CrossProduct(Axis,Radial)*(1.e-7*CurrentA*Ends/D2);
}

FVector UEMNetworkSubsystem::SampleMagneticTesla(const FVector& PointCm,const AActor* Observer) const
{
    const FVector PointM=PointCm*.01;
    FVector Total=FVector::ZeroVector;
    for(const auto& Edge:LastEdgeResults)
    {
        if(Edge.MeanCurrentA==0.) continue;
        const auto* A=Edge.A.Get();
        const auto* B=Edge.B.Get();
        if(!A || !B || !IsValid(A->GetOwner()) || !IsValid(B->GetOwner()) ||
           A->GetOwner()==Observer || B->GetOwner()==Observer ||
           A->GetOwner()->IsHidden() || B->GetOwner()->IsHidden()) continue;
        Total+=SegmentTesla(Edge.StartM,Edge.EndM,PointM,Edge.MeanCurrentA,Edge.AreaM2);
    }
    return Total.GetClampedToMaxSize(EMTuning::MagneticFieldClamp);
}

FString UEMNetworkSubsystem::RecentPulseText() const
{
    if(!GetWorld() || GetWorld()->GetTimeSeconds()>PulseUntilS) return {};
    FString Line=FString::Printf(TEXT("Молния • макс. ток %.4g А • тепло сети %.4g Дж"),PulsePeakA,PulseJ);
    Line+=FString::Printf(TEXT(" • влажность у источника %.1f%%"),100.f*PulseHumidity);
    if(bPulseFieldSampled)
        Line+=FString::Printf(TEXT(" • поле у игрока %.4g мкТл"),PulseFieldT*1.e6);
    if(PulsePeakA==0.f) Line+=TEXT(" • нет тока через контакты");
    return Line;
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
    if(!FMath::IsFinite(Humidity01)) return;
    const float Value=FMath::Clamp(Humidity01,0.f,1.f);
    auto* Frame=FTerraWorldFrame::Get(GetWorld());
    if(Frame && Frame->Links)
    {
        if(!Frame->Writing()) Frame->Links->BackgroundHumidity=Value;
        return;
    }
    AmbientHumidity=Value;
}

float UEMNetworkSubsystem::GetAmbientHumidity() const
{
    const auto* Frame=FTerraWorldFrame::Get(GetWorld());
    return Frame && Frame->Links ? Frame->Links->BackgroundHumidity : AmbientHumidity;
}

bool UEMNetworkSubsystem::AcceptsCurrent(const AActor* Actor) const
{
    if(!IsValid(Actor) || Actor->GetWorld()!=GetWorld() || Actor->IsHidden()) return false;
    auto* Node=FindMaterialComponent(Actor);
    return IsValid(Node) && Node->IsRegistered() && !RetiredNodes.Contains(Node);
}

void UEMNetworkSubsystem::ArmContact(UMaterialStateComponent* Node,FEMNetworkInjection& Source)
{
    auto* W=GetWorld();
    if(!W || !FTerraWorldFrame::Get(W) || !Node || !Node->GetOwner()) return;
    auto* Root=Cast<UPrimitiveComponent>(Node->GetOwner()->GetRootComponent());
    auto* Thermal=W->GetSubsystem<UThermalPropagationSubsystem>();
    if(!Root || !Root->IsSimulatingPhysics() || !Thermal) return;
    Root->WakeAllRigidBodies();
    Source.AwaitStep=Thermal->GetContactFeedStats().Steps+1;
    Source.ContactWaitS=.35f;
}

void UEMNetworkSubsystem::ReadInjection(const AActor* Actor,float& Amperes,float& Seconds,float* WaitS) const
{
    const auto* Pending=Injections.Find(FindMaterialComponent(Actor));
    Amperes=Pending ? Pending->Amperes : 0.f;
    Seconds=Pending ? Pending->RemainingS : 0.f;
    if(WaitS)
    {
        *WaitS=0.f;
        if(Pending && Pending->AwaitStep && GetWorld())
            if(const auto* Thermal=GetWorld()->GetSubsystem<UThermalPropagationSubsystem>())
                if(Pending->AwaitStep>Thermal->GetContactFeedStats().Steps) *WaitS=Pending->ContactWaitS;
    }
}

bool UEMNetworkSubsystem::RestoreInjection(const AActor* Actor,float Amperes,float Seconds,float WaitS)
{
    check(IsInGameThread());
    auto* Node=FindMaterialComponent(Actor);
    if(!Node || RetiredNodes.Contains(Node) || !ValidInjection(Amperes,Seconds,WaitS)) return false;
    if(Seconds==0.f) Injections.Remove(Node);
    else
    {
        auto& Source=Injections.Add(Node,FEMNetworkInjection{Amperes,Seconds});
        if(WaitS!=0.f)
        {
            ArmContact(Node,Source);
            if(Source.AwaitStep && WaitS>0.f) Source.ContactWaitS=WaitS;
        }
    }
    return true;
}

void UEMNetworkSubsystem::InjectCurrent(AActor* Actor, float Amperes, float Seconds)
{
	UMaterialStateComponent* Component = FindMaterialComponent(Actor);
	if (!Component || RetiredNodes.Contains(Component) || !FMath::IsFinite(Amperes) || !FMath::IsFinite(Seconds) || Amperes == 0.f || Seconds <= 0.f)
	{
		return;
	}
	FEMNetworkInjection& Injection = Injections.FindOrAdd(Component);
	if(!FMath::IsFinite(Injection.Amperes+Amperes)) return;
    Injection.Amperes += Amperes;
	if(Injection.RemainingS<=0.f) ArmContact(Component,Injection);
    Injection.RemainingS = FMath::Max(Injection.RemainingS, Seconds);
}

void UEMNetworkSubsystem::RetireFracturedNode(const AActor* Source,const AActor* Carrier)
{
    check(IsInGameThread());
    auto* Old=FindMaterialComponent(Source);
    if(!Old || RetiredNodes.Contains(Old)) return;
    if(Carrier)
    {
        auto* Next=FindMaterialComponent(Carrier);
        if(!Next || Next==Old || RetiredNodes.Contains(Next) || Carrier->GetWorld()!=GetWorld()) return;
        const float Charge=NodeCharge.FindRef(Old)+NodeCharge.FindRef(Next);
        if(!FMath::IsFinite(Charge)) return;
        Next->JouleCarryJ+=Old->JouleCarryJ;
        Old->JouleCarryJ=0.;
        RestoreNodeCharge(Carrier,Charge);
    }
    RetiredNodes.Add(Old);
    NodeCharge.Remove(Old);
    NodePotential.Remove(Old);
    Injections.Remove(Old);
    LastEdgeResults.RemoveAll([Old](const FEMNetworkEdgeResult& Edge)
    {
        return Edge.A.Get()==Old || Edge.B.Get()==Old;
    });
}

void UEMNetworkSubsystem::RestoreNodeCharge(const AActor* Actor,float Coulombs)
{
    check(IsInGameThread());
    auto* Node=FindMaterialComponent(Actor);
    if(!Node || RetiredNodes.Contains(Node) || !FMath::IsFinite(Coulombs)) return;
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
	if (!(DeltaSeconds>0.f) || !FMath::IsFinite(DeltaSeconds))
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

    const auto* Frame=FTerraWorldFrame::Get(World);
    if(Frame && !Frame->CanSimulate()) return;
	// Prune destroyed bodies.
    for(auto It=RetiredNodes.CreateIterator();It;++It)
        if(!(*It).IsValid()) It.RemoveCurrent();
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

	auto* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
    bool ActivePulse=false;
    if(!Injections.IsEmpty())
    {
        const uint64 Step=Thermal?Thermal->GetContactFeedStats().Steps:0;
        for(auto& Pair:Injections)
        {
            auto& Pulse=Pair.Value;
            if(Pulse.AwaitStep>Step)
            {
                Pulse.ContactWaitS-=DeltaSeconds;
                if(Pulse.ContactWaitS>0.f) continue;
            }
            Pulse.ContactWaitS=0.f;
            Pulse.AwaitStep=0;
            ActivePulse=true;
        }
        if(Thermal && ActivePulse && Frame) Thermal->RefreshElectricalContacts();
    }
	const TArray<FMaterialContactEdgeView> ContactEdges = Thermal ? Thermal->GetContactEdges() : TArray<FMaterialContactEdgeView>();

	// Nodes = contact endpoints + injection/charge owners (isolated bodies
	// still store charge).
	TArray<UMaterialStateComponent*> NodeComponents;
	TMap<UMaterialStateComponent*, int32> NodeIndex;
	auto AddNode = [this, &NodeComponents, &NodeIndex](UMaterialStateComponent* Component)
	{
		if (IsValid(Component) && !RetiredNodes.Contains(Component) && !NodeIndex.Contains(Component))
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
    TArray<float> Rates;
    Rates.Init(1.f,NodeCount);
    const auto* Links=Frame ? Frame->Links.Get() : nullptr;
    const float Background=Links ? Links->BackgroundHumidity : AmbientHumidity;
    if(ActivePulse) PulseHumidity=Background;
	for (int32 Index = 0; Index < NodeCount; ++Index)
	{
		const FMaterialProfile& Profile = NodeComponents[Index]->Profile;
		const EMaterialType Type = EMNetwork::ClassOf(Profile);
		EMNetwork::FEMNetworkNode& Node = Nodes[Index];
		const auto* Body=NodeComponents[Index]->GetOwner();
        if(Body)
            if(const auto* Clock=Body->FindComponentByClass<URunePhysicsComponent>())
                Rates[Index]=RunePhysicsTuning::TimeRateClamp(Clock->GetStellarField().TimeRate);
        const float Humidity=Links && Body ? Links->LocalHumidity(Body->GetActorLocation(),
            NodeComponents[Index]->AmbientTemperatureK,Background) : Background;
        if(const auto* Pulse=Injections.Find(NodeComponents[Index]); Pulse && !Pulse->AwaitStep)
            PulseHumidity=FMath::Max(PulseHumidity,Humidity);
        Node.SigmaEffSm = EMNetwork::EffectiveSigma(Profile, Humidity);
		Node.EpsilonR = EMNetwork::RelativePermittivity(Type, Profile.Phase);
		Node.bConductor = EMNetwork::IsConductorClass(Type);
		// Material class controls conductivity, not the presence of a return
        // path. Preserve the legacy ground fixtures without grounding every
        // soil sample, ice shard or water-class catalog entry.
        const auto BoundaryType=EMNetwork::ClassifyMaterial(Profile.MaterialName);
        Node.bFixedPotential = (BoundaryType == EMaterialType::Soil || BoundaryType == EMaterialType::Water ||
            (Body && Body->ActorHasTag(TEXT("TerraGroundElectrode"))));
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
		if (!IndexA || !IndexB) continue;
		const AActor* OwnerA = View.A->GetOwner();
		const AActor* OwnerB = View.B->GetOwner();
		if (!OwnerA || !OwnerB)
		{
			continue;
		}
		// L = center-to-center distance of the owning bodies, meters.
		const float LengthM = static_cast<float>(FVector::Dist(OwnerA->GetActorLocation(), OwnerB->GetActorLocation())) / 100.f;
		EMNetwork::FEMNetworkEdge Edge;
		Edge.A = *IndexA;
		Edge.B = *IndexB;
        // Conductance is linear in area. Integrate the network in world
        // seconds, using min(endpoint rates) for the shared contact clock.
        const float Rate=RunePhysicsTuning::TimeRatePairClock(Rates[*IndexA],Rates[*IndexB]);
        if(!(Rate>0.f)) continue;
        Edge.AreaM2=View.AreaM2*Rate;
		Edge.LengthM = FMath::Max(LengthM, EMNetwork::MinEdgeLengthM);
		Edges.Add(Edge);
		KeptViews.Add(View);
	}

	TArray<float> InjectionA;
	InjectionA.Init(0.f, NodeCount);
    TArray<float> OnLocalS,LocalA;
    OnLocalS.Init(0.f,NodeCount);
    LocalA.Init(0.f,NodeCount);
    TArray<float,TInlineAllocator<8>> Ends;
	for (const auto& Pair : Injections)
	{
		UMaterialStateComponent* Component = Pair.Key.Get();
		if (Component && Pair.Value.AwaitStep==0 && Pair.Value.RemainingS > 0.f)
		{
			if (const int32* Index = NodeIndex.Find(Component))
			{
				const float Rate=Rates[*Index];
                if(!(Rate>0.f)) continue;
                LocalA[*Index]=Pair.Value.Amperes;
                InjectionA[*Index]=Pair.Value.Amperes*Rate;
                OnLocalS[*Index]=FMath::Min(Pair.Value.RemainingS,DeltaSeconds*Rate);
                Ends.Add(FMath::Min(DeltaSeconds,Pair.Value.RemainingS/Rate));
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
    // Signed ampere-seconds drive the magnetic response. Only this derived
    // quantity uses adaptive precision. The charge store and heat are separate.
    TArray<AmNumerical::FAdaptiveScalar> Exposure;
    float PeakA=0.f;

    // Split at pulse expirations. Averaging the current over an entire
    // tick would lose the quadratic term and interference between sources.
    TArray<double> VoltageSquaredSeconds;
    VoltageSquaredSeconds.Init(0.,Edges.Num());
    if(!Edges.IsEmpty() && !Ends.IsEmpty())
    {
        Ends.Sort();
        Exposure.SetNum(Edges.Num());
        ++MagneticEpoch;
        AmNumerical::FAdaptivePolicy Policy;
        Policy.Budget=FMath::Min(1.e-12,1.e-11*double(DeltaSeconds)); // C per edge
        for(int32 I=0;I<Exposure.Num();++I)
            AmNumerical::AdaptiveScalarInit(Exposure[I],0.,uint64(I)+1,MagneticEpoch);
        float Start=0.f;
        EMNetwork::FEMNetworkSolution Later;
        for(const float End:Ends)
        {
            if(!(End>Start)) continue;
            if(Start>0.f)
            {
                for(int32 I=0;I<NodeCount;++I)
                    if(Rates[I]<=0.f || OnLocalS[I]/Rates[I]<=Start) InjectionA[I]=0.f;
                Later=EMNetwork::SolveNetwork(Nodes,Edges,InjectionA,EMNetwork::SolverIterations);
            }
            const auto& Segment=Start==0.f?Solution:Later;
            const auto& Voltages=Segment.PotentialV;
            const double Duration=double(End)-Start;
            for(int32 I=0;I<Edges.Num();++I)
            {
                const auto& Edge=Edges[I];
                const double DV=double(Voltages[Edge.A])-Voltages[Edge.B];
                VoltageSquaredSeconds[I]+=DV*DV*Duration;
                const float Amps=Segment.EdgeCurrentA[I];
                if(Amps!=0.f && FMath::IsFinite(Amps))
                {
                    PeakA=FMath::Max(PeakA,FMath::Abs(Amps));
                    auto& Flux=Exposure[I];
                    const double DQ=double(Amps)*Duration;
                    const double Prior=Flux.Value();
                    if(AmNumerical::AdaptiveScalarAdd(Flux,DQ,Policy,uint64(I)+1,MagneticEpoch)!=AmNumerical::EStatus::Ok ||
                       Flux.ErrBound>Policy.Budget)
                    {
                        Flux.Stored=Prior+DQ;
                        Flux.Residual=0.;
                        Flux.Level=AmNumerical::EAdaptiveLevel::FP64;
                    }
                }
            }
            Start=End;
        }
    }

	for (int32 EdgeIndex = 0; EdgeIndex < Edges.Num(); ++EdgeIndex)
	{
		FEMNetworkEdgeResult Result;
		Result.A = KeptViews[EdgeIndex].A;
		Result.B = KeptViews[EdgeIndex].B;
		Result.CurrentA = Solution.EdgeCurrentA[EdgeIndex];
        // Missing edges already report zero. Keep field sampling sparse.
        Result.MeanCurrentA=Exposure.IsEmpty()?0.:Exposure[EdgeIndex].Value()/DeltaSeconds;
        if(!FMath::IsFinite(Result.MeanCurrentA) || !FMath::IsFinite(Result.CurrentA) ||
           (Result.MeanCurrentA==0. && Result.CurrentA==0.f)) continue;
        {
            Result.AreaM2=KeptViews[EdgeIndex].AreaM2;
            Result.StartM=KeptViews[EdgeIndex].A->GetOwner()->GetActorLocation()*.01;
            Result.EndM=KeptViews[EdgeIndex].B->GetOwner()->GetActorLocation()*.01;
        }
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
		const float EnergyJ = float(TerraTransfer::JouleHeat(Conductance,VoltageSquaredSeconds[EdgeIndex],DeltaSeconds));
		if (EnergyJ <= 0.f)
		{
			continue;
		}
        if(!FMath::IsFinite(EnergyJ)) continue;
        FWmsWriteScope AdmitA(KeptViews[EdgeIndex].A->GetOwner()), AdmitB(KeptViews[EdgeIndex].B->GetOwner());
        if(!AdmitA.Allowed() || !AdmitB.Allowed()) continue;
		const float HalfEnergyJ = EnergyJ * 0.5f;
		UMaterialStateComponent* BodyA = KeptViews[EdgeIndex].A;
		UMaterialStateComponent* BodyB = KeptViews[EdgeIndex].B;
        if(!BodyA->CanExchangeHeat(HalfEnergyJ) || !BodyB->CanExchangeHeat(HalfEnergyJ)) continue;
		LastTickJouleEnergyJ += EnergyJ;
		TotalJouleEnergyJ += EnergyJ;
		BodyA->ExchangeHeatJ(HalfEnergyJ);
		BodyB->ExchangeHeatJ(HalfEnergyJ);
		BodyJouleEnergyJ.FindOrAdd(BodyA) += HalfEnergyJ;
		BodyJouleEnergyJ.FindOrAdd(BodyB) += HalfEnergyJ;
	}

	// Charge store: exact step of dQ/dt = I - Q/tau (tau = eps/sigma), steady
	// state Q = I*tau.
	for (int32 Index = 0; Index < NodeCount; ++Index)
	{
		UMaterialStateComponent* Component = NodeComponents[Index];
		const float LocalS=DeltaSeconds*Rates[Index];
        float Charge=EMNetwork::InjectAndRelaxCharge(NodeCharge.FindRef(Component),LocalA[Index],Nodes[Index],OnLocalS[Index]);
        if(LocalS>OnLocalS[Index])
            Charge=EMNetwork::InjectAndRelaxCharge(Charge,0.f,Nodes[Index],LocalS-OnLocalS[Index]);
		if (Charge != 0.f)
		{
			NodeCharge.Add(Component, Charge);
		}
		else
		{
			NodeCharge.Remove(Component);
		}
	}

	// A 100 ms pulse often falls between two HUD samples. Capture values
    // from this solve together, including zero for an open circuit.
    if(ActivePulse)
    {
        PulsePeakA=PeakA;
        PulseJ=LastTickJouleEnergyJ;
        PulseUntilS=World->GetTimeSeconds()+5.;
        const auto* Player=World->GetFirstPlayerController();
        const APawn* Pawn=Player?Player->GetPawn():nullptr;
        bPulseFieldSampled=IsValid(Pawn);
        PulseFieldT=bPulseFieldSampled ? SampleMagneticTesla(Pawn->GetActorLocation(),Pawn).Size() : 0.;
    }
    // Expire current sources.
	for (auto It = Injections.CreateIterator(); It; ++It)
	{
		if(It.Value().AwaitStep!=0) continue;
        const int32* Index=NodeIndex.Find(It.Key().Get());
        if(!Index) continue;
        It.Value().RemainingS-=OnLocalS[*Index];
		if (It.Value().RemainingS <= 0.f)
		{
			It.RemoveCurrent();
		}
	}
}
