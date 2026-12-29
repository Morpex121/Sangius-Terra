#include "ThermalPropagationSubsystem.h"
#include "Runes/RunePhysicsRoomSI.h"
#include "Engine/World.h"
#include "World/TerraWorldFrame.h"
#include "WMS/WmsCopperBridge.h"
#include "ThermalExpansionContact.h"

#include "MaterialStateComponent.h"
#include "../Physics/ChemTuning.h"
#include "Chaos/Collision/CollisionConstraintAllocator.h"
#include "Chaos/Collision/CollisionVisitor.h"
#include "Chaos/Collision/PBDCollisionConstraint.h"
#include "Chaos/Collision/ParticlePairMidPhase.h"
#include "Chaos/Declares.h"
#include "Chaos/Framework/PhysicsSolverBase.h"
#include "Chaos/GeometryParticlesfwd.h"
#include "Chaos/ImplicitObject.h"
#include "Chaos/ParticleHandle.h"
#include "Chaos/PBDRigidsEvolutionGBF.h"
#include "PBDRigidsSolver.h"
#include "PhysicsSolver.h"
#include "Chaos/SimCallbackObject.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "Components/PrimitiveComponent.h"
#include "Containers/Queue.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsEngine/BodyInstance.h"
#include "TimerManager.h"
#include <atomic>

// Unity builds merge every file's anonymous namespace into one translation unit.
// Everything here carries a Thermal prefix so the merge stays unambiguous.
namespace
{
	constexpr float ThermalTickSeconds = 0.25f;
	// Game-time calibration of real W/(m K) conductivities: keeps FI1-scale
	// heat spread at seconds per pair instead of minutes.
	constexpr float ThermalConductionScale = 20000.0f;
	// The PreSolve feed reads the solver collision container every physics
	// step, sleeping islands included, so a live pair refreshes its edge on
	// every consume tick. Zero tolerance: an edge not refreshed this tick
	// means the constraint vanished (separation) and must stop exchanging
	// heat immediately.
	constexpr int32 ContactExpiryTicks = 0;
	constexpr float WakeTemperatureEpsilonK = 1.0f;

	// One touching manifold sample marshalled physics thread -> game thread.
	struct FThermalContactRecord
	{
		uint32 BodyA = 0;
		uint32 BodyB = 0;
		FVector Normal = FVector::ZeroVector;
		FVector Location = FVector::ZeroVector;
		float AreaM2 = 0.f;
	};

	struct FThermalContactBatch
	{
		TArray<FThermalContactRecord> Records;
	};

	// World-space manifold extraction mirroring Chaos::FContactPairModifier's
	// read path (ContactModification.cpp), applied directly to the constraint
	// so sleeping contacts can be read outside the modification callback.
	Chaos::FVec3 ThermalManifoldWorldNormal(const Chaos::FPBDCollisionConstraint& C, const Chaos::FManifoldPoint& MP)
	{
		return C.GetShapeWorldTransform1().TransformVectorNoScale(Chaos::FVec3(MP.ContactPoint.ShapeContactNormal));
	}

	void ThermalManifoldWorldLocations(const Chaos::FPBDCollisionConstraint& C, const Chaos::FManifoldPoint& MP, Chaos::FVec3& Out0, Chaos::FVec3& Out1)
	{
		Out0 = C.GetShapeWorldTransform0().TransformPositionNoScale(Chaos::FVec3(MP.ContactPoint.ShapeContactPoints[0]));
		Out1 = C.GetShapeWorldTransform1().TransformPositionNoScale(Chaos::FVec3(MP.ContactPoint.ShapeContactPoints[1]));
	}
} // namespace

// Runs on the physics thread before constraint solve (PreSolve), after
// collision detection: manifolds still carry detected penetration, the same
// read point as the legacy ContactModification path. Reads the collision
// constraint container directly — sleeping islands included — so resting
// contacts feed the graph every step, not only on impact. Extracts the
// touching manifold of each non-probe pair and pushes it to the game thread
// through a lock-free SPSC queue. No UObject access here.
class UThermalPropagationSubsystem::FMaterialContactSimCallback
	: public Chaos::TSimCallbackObject<
		Chaos::FSimCallbackNoInput,
		Chaos::FSimCallbackNoOutput,
		Chaos::ESimCallbackOptions::PreSolve>
{
public:
	TQueue<TUniquePtr<FThermalContactBatch>, EQueueMode::Spsc> Batches;
	std::atomic<uint64> Steps{0};
	std::atomic<uint64> ConstraintsVisited{0};
	std::atomic<uint64> RecordsEnqueued{0};

protected:
	// FPhysicsSolverBase dispatches PreSimulate_Internal to every callback in
	// SimCallbackObjects regardless of options (PhysicsSolverBase.cpp:492-500);
	// the base implementation is check(false). PreSolve membership therefore
	// requires this no-op override.
	virtual void OnPreSimulate_Internal() override {}

	virtual void OnPreSolve_Internal() override
	{
		Steps.fetch_add(1, std::memory_order_relaxed);

		Chaos::FPhysicsSolver* RigidSolver = static_cast<Chaos::FPhysicsSolver*>(GetSolver());
		if (!RigidSolver)
		{
			return;
		}
		Chaos::FPBDRigidsEvolution* Evolution = RigidSolver->GetEvolution();
		if (!Evolution)
		{
			return;
		}
		Chaos::FPBDCollisionConstraints& Constraints = Evolution->GetCollisionConstraints();

		TUniquePtr<FThermalContactBatch> Batch = MakeUnique<FThermalContactBatch>();
		uint64 Visited = 0;

		// VisitDefault = active awake + sleeping collisions; expired ones are
		// excluded by the visitor, disabled/probe pairs are filtered below.
		Constraints.GetConstraintAllocator().VisitConstCollisions(
			[&Batch, &Visited](const Chaos::FPBDCollisionConstraint& C)
			{
				++Visited;
				if (C.GetIsProbe() || C.GetDisabled())
				{
					return Chaos::ECollisionVisitorResult::Continue;
				}

				const int32 NumContacts = C.NumManifoldPoints();
				if (NumContacts <= 0)
				{
					return Chaos::ECollisionVisitorResult::Continue;
				}

				const Chaos::FGeometryParticleHandle* P0 = C.GetParticle0();
				const Chaos::FGeometryParticleHandle* P1 = C.GetParticle1();
				if (!P0 || !P1)
				{
					return Chaos::ECollisionVisitorResult::Continue;
				}
				const uint32 UidA = static_cast<uint32>(P0->UniqueIdx().Idx);
				const uint32 UidB = static_cast<uint32>(P1->UniqueIdx().Idx);
				if (UidA == static_cast<uint32>(INDEX_NONE) || UidB == static_cast<uint32>(INDEX_NONE))
				{
					return Chaos::ECollisionVisitorResult::Continue;
				}

				// Touching means separation <= 0 on at least one enabled
				// manifold point. Warm-start points above the surface are ignored.
				TArray<FVector> TouchingPoints;
				int32 Deepest = INDEX_NONE;
				double DeepestSeparation = 0.0;
				Chaos::FVec3 DeepestNormal(0.0, 0.0, 0.0);
				Chaos::FVec3 DeepestLocation(0.0, 0.0, 0.0);
				const TArrayView<const Chaos::FManifoldPoint> Points = C.GetManifoldPoints();
				for (int32 i = 0; i < NumContacts; ++i)
				{
					const Chaos::FManifoldPoint& MP = Points[i];
					if (MP.Flags.bDisabled)
					{
						continue;
					}
					Chaos::FVec3 W0, W1;
					ThermalManifoldWorldLocations(C, MP, W0, W1);
					const Chaos::FVec3 N = ThermalManifoldWorldNormal(C, MP);
					const double Separation = Chaos::FVec3::DotProduct(N, W0 - W1);
					if (Separation > 0.0)
					{
						continue;
					}
					const Chaos::FVec3 Mid = (W0 + W1) * 0.5;
					TouchingPoints.Add(FVector(static_cast<float>(Mid.X), static_cast<float>(Mid.Y), static_cast<float>(Mid.Z)));
					if (Deepest == INDEX_NONE || Separation < DeepestSeparation)
					{
						Deepest = i;
						DeepestSeparation = Separation;
						DeepestNormal = N;
						DeepestLocation = Mid;
					}
				}
				if (TouchingPoints.Num() == 0 || Deepest == INDEX_NONE)
				{
					return Chaos::ECollisionVisitorResult::Continue;
				}

				const FVector Normal(static_cast<float>(DeepestNormal.X), static_cast<float>(DeepestNormal.Y), static_cast<float>(DeepestNormal.Z));
				const FVector Location(static_cast<float>(DeepestLocation.X), static_cast<float>(DeepestLocation.Y), static_cast<float>(DeepestLocation.Z));

				float AreaCm2 = 0.f;
				// Face contact can rest on only 2 active manifold points; the AABB overlap
				// is exact for aligned faces, so admit >= 2. Single-point sphere-like
				// contacts still fall back to the characteristic square below.
				if (TouchingPoints.Num() >= 2)
				{
					// Contact-patch estimate: overlap of the two shapes' world
					// AABBs projected onto the contact plane. Exact for aligned
					// face contact; the raw manifold hull insets points (0.12
					// vs 0.16 m^2 on a 40 cm face) and underestimates the patch.
					const FVector AxisZ = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
					const FVector RefAxis = FMath::Abs(AxisZ.Z) < 0.9f ? FVector::UpVector : FVector::RightVector;
					const FVector AxisX = FVector::CrossProduct(AxisZ, RefAxis).GetSafeNormal();
					const FVector AxisY = FVector::CrossProduct(AxisZ, AxisX);
					const Chaos::FImplicitObject* G0 = C.GetImplicit0();
					const Chaos::FImplicitObject* G1 = C.GetImplicit1();
					if (G0 && G1)
					{
						auto WorldBoundsOnPlane = [&](const Chaos::FImplicitObject* G, const Chaos::FRigidTransform3& Xform,
							double& MinU, double& MaxU, double& MinV, double& MaxV)
						{
							const Chaos::FAABB3 Local = G->BoundingBox();
							const Chaos::FVec3 Center = Local.Center();
							const Chaos::FVec3 Ext = Local.Extents() * 0.5;
							bool bFirst = true;
							MinU = MaxU = MinV = MaxV = 0.0;
							for (int32 Corner = 0; Corner < 8; ++Corner)
							{
								const Chaos::FVec3 LocalCorner(
									Center.X + ((Corner & 1) ? Ext.X : -Ext.X),
									Center.Y + ((Corner & 2) ? Ext.Y : -Ext.Y),
									Center.Z + ((Corner & 4) ? Ext.Z : -Ext.Z));
								const Chaos::FVec3 WorldCorner = Xform.TransformPositionNoScale(LocalCorner);
								const double U = WorldCorner.X * AxisX.X + WorldCorner.Y * AxisX.Y + WorldCorner.Z * AxisX.Z;
								const double V = WorldCorner.X * AxisY.X + WorldCorner.Y * AxisY.Y + WorldCorner.Z * AxisY.Z;
								if (bFirst)
								{
									MinU = MaxU = U;
									MinV = MaxV = V;
									bFirst = false;
								}
								else
								{
									MinU = FMath::Min(MinU, U);
									MaxU = FMath::Max(MaxU, U);
									MinV = FMath::Min(MinV, V);
									MaxV = FMath::Max(MaxV, V);
								}
							}
						};
						double MinU0, MaxU0, MinV0, MaxV0;
						double MinU1, MaxU1, MinV1, MaxV1;
						WorldBoundsOnPlane(G0, C.GetShapeWorldTransform0(), MinU0, MaxU0, MinV0, MaxV0);
						WorldBoundsOnPlane(G1, C.GetShapeWorldTransform1(), MinU1, MaxU1, MinV1, MaxV1);
						const double OverlapU = FMath::Max(0.0, FMath::Min(MaxU0, MaxU1) - FMath::Max(MinU0, MinU1));
						const double OverlapV = FMath::Max(0.0, FMath::Min(MaxV0, MaxV1) - FMath::Max(MinV0, MinV1));
						AreaCm2 = static_cast<float>(OverlapU * OverlapV);
					}
				}
				if (AreaCm2 <= SMALL_NUMBER)
				{
					// Degenerate patch (sphere-like single point contact): fall back
					// to a characteristic square sized by the smaller contact shape.
					double WidthCm = 2.0;
					if (const Chaos::FImplicitObject* G0 = C.GetImplicit0())
					{
						if (const Chaos::FImplicitObject* G1 = C.GetImplicit1())
						{
							const Chaos::FVec3 E0 = G0->BoundingBox().Extents() * 0.5;
							const Chaos::FVec3 E1 = G1->BoundingBox().Extents() * 0.5;
							const double MinHalf0 = FMath::Min3(static_cast<double>(E0.X), static_cast<double>(E0.Y), static_cast<double>(E0.Z));
							const double MinHalf1 = FMath::Min3(static_cast<double>(E1.X), static_cast<double>(E1.Y), static_cast<double>(E1.Z));
							WidthCm = FMath::Max(1.0, FMath::Min(MinHalf0, MinHalf1));
						}
					}
					AreaCm2 = WidthCm * WidthCm;
				}

				FThermalContactRecord& Record = Batch->Records.AddDefaulted_GetRef();
				Record.BodyA = UidA;
				Record.BodyB = UidB;
				Record.Normal = Normal;
				Record.Location = Location;
				Record.AreaM2 = AreaCm2 * 1.0e-4f;
				return Chaos::ECollisionVisitorResult::Continue;
			},
			Chaos::ECollisionVisitorFlags::VisitDefault);

		ConstraintsVisited.fetch_add(Visited, std::memory_order_relaxed);
		if (!Batch->Records.IsEmpty())
		{
			RecordsEnqueued.fetch_add(static_cast<uint64>(Batch->Records.Num()), std::memory_order_relaxed);
			Batches.Enqueue(MoveTemp(Batch));
		}
	}
};

void UThermalPropagationSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
    // Shared worlds dispatch this subsystem from the fixed physics clock.
    if(FTerraWorldFrame::Get(&InWorld)) return;
	InWorld.GetTimerManager().SetTimer(TickHandle, this, &UThermalPropagationSubsystem::PropagateHeat,
		ThermalTickSeconds, true, ThermalTickSeconds);
}

void UThermalPropagationSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TickHandle);
	}
	if (SimCallback)
	{
		if (UWorld* World = GetWorld())
		{
			if (FPhysScene_Chaos* PhysScene = World->GetPhysicsScene())
			{
				if (Chaos::FPhysicsSolver* Solver = PhysScene->GetSolver())
				{
					Solver->UnregisterAndFreeSimCallbackObject_External(SimCallback);
				}
			}
		}
		SimCallback = nullptr;
	}
	Registry.Empty();
	ContactGraph.Empty();
	PendingRegistrations.Empty();
	Super::Deinitialize();
}

void UThermalPropagationSubsystem::EnsureSimCallbackRegistered()
{
	if (SimCallback)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	FPhysScene_Chaos* PhysScene = World->GetPhysicsScene();
	if (!PhysScene)
	{
		return;
	}
	Chaos::FPhysicsSolver* Solver = PhysScene->GetSolver();
	if (!Solver)
	{
		return;
	}
	SimCallback = Solver->CreateAndRegisterSimCallbackObject_External<FMaterialContactSimCallback>();
}

void UThermalPropagationSubsystem::RegisterMaterial(UMaterialStateComponent* Component)
{
	if (!Component)
	{
		return;
	}
	if (TryRegisterBody(Component))
	{
		return;
	}
	// Physics body not created yet (primitive registers later): retry each tick.
	PendingRegistrations.AddUnique(Component);
}

void UThermalPropagationSubsystem::UnregisterMaterial(UMaterialStateComponent* Component)
{
	if (!Component)
	{
		return;
	}
	PendingRegistrations.RemoveAllSwap([Component](const TWeakObjectPtr<UMaterialStateComponent>& Weak) {
		return Weak.Get() == Component;
	}, EAllowShrinking::No);
	for (auto It = Registry.CreateIterator(); It; ++It)
	{
		if (It.Value().Component.Get() == Component)
		{
			It.RemoveCurrent();
		}
	}
	RemoveEdgesFor(Component);
}

bool UThermalPropagationSubsystem::TryRegisterBody(UMaterialStateComponent* Component)
{
	AActor* Owner = Component ? Component->GetOwner() : nullptr;
	UPrimitiveComponent* Primitive = Owner ? Owner->FindComponentByClass<UPrimitiveComponent>() : nullptr;
	FBodyInstance* Body = Primitive ? Primitive->GetBodyInstance() : nullptr;
	Chaos::FSingleParticlePhysicsProxy* Proxy = Body ? Body->GetPhysicsActorHandle() : nullptr;
	if (!Proxy)
	{
		return false;
	}
	const uint32 Uid = static_cast<uint32>(Proxy->GetParticle_LowLevel()->UniqueIdx().Idx);
	if (Uid == static_cast<uint32>(INDEX_NONE))
	{
		return false;
	}
	// Drop a stale registration for the same component (body recreated case).
	for (auto It = Registry.CreateIterator(); It; ++It)
	{
		if (It.Value().Component.Get() == Component)
		{
			It.RemoveCurrent();
		}
	}
	FBodyRegistration& Registration = Registry.Add(Uid);
	Registration.Proxy = Proxy;
	Registration.Component = Component;
	return true;
}

void UThermalPropagationSubsystem::RemoveEdgesFor(UMaterialStateComponent* Component)
{
	TArray<uint64> DeadKeys;
	for (const auto& KV : ContactGraph)
	{
		if (KV.Value.A.Get() == Component || KV.Value.B.Get() == Component)
		{
			DeadKeys.Add(KV.Key);
		}
	}
	for (const uint64 Key : DeadKeys)
	{
		ContactGraph.Remove(Key);
	}
}

UMaterialStateComponent* UThermalPropagationSubsystem::ResolveBody(uint32 UniqueIdx)
{
	FBodyRegistration* Entry = Registry.Find(UniqueIdx);
	if (!Entry)
	{
		return nullptr;
	}
	UMaterialStateComponent* Component = Entry->Component.Get();
	if (!Component)
	{
		Registry.Remove(UniqueIdx);
		return nullptr;
	}
	AActor* Owner = Component->GetOwner();
	UPrimitiveComponent* Primitive = Owner ? Owner->FindComponentByClass<UPrimitiveComponent>() : nullptr;
	FBodyInstance* Body = Primitive ? Primitive->GetBodyInstance() : nullptr;
	if (!Body || Body->GetPhysicsActorHandle() != Entry->Proxy)
	{
		// Body was destroyed or recreated without a component re-registration.
		Registry.Remove(UniqueIdx);
		PendingRegistrations.AddUnique(Component);
		return nullptr;
	}
	return Component;
}

void UThermalPropagationSubsystem::DrainContactBatches()
{
	if (!SimCallback)
	{
		return;
	}
	TUniquePtr<FThermalContactBatch> Batch;
	while (SimCallback->Batches.Dequeue(Batch))
	{
		for (const FThermalContactRecord& Record : Batch->Records)
		{
			UMaterialStateComponent* CompA = ResolveBody(Record.BodyA);
			UMaterialStateComponent* CompB = ResolveBody(Record.BodyB);
			if (!CompA || !CompB || CompA == CompB)
			{
				continue;
			}
			const bool bOrdered = Record.BodyA <= Record.BodyB;
			const uint64 Key = (static_cast<uint64>(FMath::Min(Record.BodyA, Record.BodyB)) << 32)
				| static_cast<uint64>(FMath::Max(Record.BodyA, Record.BodyB));
			FMaterialContactEdge& Edge = ContactGraph.FindOrAdd(Key);
			Edge.A = bOrdered ? CompA : CompB;
			Edge.B = bOrdered ? CompB : CompA;
			Edge.Normal = Record.Normal;
			Edge.Location = Record.Location;
			Edge.AreaM2 = Record.AreaM2;
			Edge.LastSeenTick = TickCounter;
		}
	}
}

void UThermalPropagationSubsystem::PropagateHeat()
{
	EnsureSimCallbackRegistered();

	for (int32 i = PendingRegistrations.Num() - 1; i >= 0; --i)
	{
		UMaterialStateComponent* Pending = PendingRegistrations[i].Get();
		if (!Pending || TryRegisterBody(Pending))
		{
			PendingRegistrations.RemoveAtSwap(i, EAllowShrinking::No);
		}
	}

	DrainContactBatches();

	TArray<uint64> DeadKeys;
	const auto* FrameGate=FTerraWorldFrame::Get(GetWorld());
    if(FrameGate && !FrameGate->CanSimulate()) return;
    const bool PhaseAware=!ContactGraph.IsEmpty() && FrameGate!=nullptr;
    for (auto& KV : ContactGraph)
	{
		FMaterialContactEdge& Edge = KV.Value;
		UMaterialStateComponent* A = Edge.A.Get();
		UMaterialStateComponent* B = Edge.B.Get();
		const bool bExpired = Edge.LastSeenTick < TickCounter - ContactExpiryTicks;
		if (!A || !B || bExpired)
		{
			DeadKeys.Add(KV.Key);
			continue;
		}
		// Sleeping islands leave the active constraint list and the visitor
		// stops seeing them (empirical: visited froze at sleep). Keep the pair
		// awake while heat flows or contact chemistry is possible, so resting
		// contacts stay in the per-tick feed.
		const float MaxTemperature = FMath::Max(A->Profile.Temperature_K, B->Profile.Temperature_K);
		if (FMath::Abs(A->Profile.Temperature_K - B->Profile.Temperature_K) > WakeTemperatureEpsilonK
			|| MaxTemperature >= ChemTuning::WoodIgnitionTemperatureK)
		{
			for (UMaterialStateComponent* Side : { A, B })
			{
				if (AActor* Owner = Side->GetOwner())
				{
					if (UPrimitiveComponent* Primitive = Owner->FindComponentByClass<UPrimitiveComponent>())
					{
						if (FBodyInstance* Body = Primitive->GetBodyInstance())
						{
							Body->WakeInstance();
						}
					}
				}
			}
		}
		const float Clock = RunePhysicsTuning::TimeRatePairClock(
			ThermalExpansionContact::Rate(A), ThermalExpansionContact::Rate(B));
		if (Clock > 0.f) ApplyPair(A, B, Edge.AreaM2, ThermalTickSeconds * Clock, PhaseAware);
		ThermalExpansionContact::Resolve(A,B,Edge.Normal,Edge.PreviousKelvinA,Edge.PreviousKelvinB,
			ThermalTickSeconds,Clock);
	}
	for (const uint64 Key : DeadKeys)
	{
		ContactGraph.Remove(Key);
	}

	// D2 (I): два узла поверхность/ядро на тело + термошок-напряжение.
	// Энергией по-прежнему владеет энтальпийный обмен выше; узлы оценивают
	// градиент по толщине (σ = E·α·ΔT против tensile_strength, CANON §5/§7).
	for (const auto& BodyKV : Registry)
	{
		if (UMaterialStateComponent* Body = BodyKV.Value.Component.Get())
		{
			Body->UpdateThermalNodes(ThermalTickSeconds * ThermalExpansionContact::Rate(Body));
		}
	}

	++TickCounter;
}

void UThermalPropagationSubsystem::ApplyPair(UMaterialStateComponent* A, UMaterialStateComponent* B, float AreaM2, float DeltaSeconds, bool PhaseAware)
{
	// Reserve both endpoints before transferring energy. A closed receiver
	// must never leave the sender debited (or the reverse).
	FWmsWriteScope AdmitA(A->GetOwner()), AdmitB(B->GetOwner());
	if (!AdmitA.Allowed() || !AdmitB.Allowed()) return;
	// Phase-aware contacts use the material enthalpy curve below.
	const float Conductance = ThermalConductionScale
		* FMath::Min(A->Profile.ThermalConductivity_WmK, B->Profile.ThermalConductivity_WmK);
	if (Conductance <= 0.f)
	{
		return;
	}

	const float MassA = A->GetMassKg();
	const float MassB = B->GetMassKg();
	float Energy;
    if(PhaseAware)
    {
        const double Transfer=A->Profile.ContactEnergyJ(MassA,B->Profile,MassB,double(Conductance)*AreaM2*DeltaSeconds);
        if(!FMath::IsFinite(Transfer) || FMath::Abs(Transfer)>MAX_flt) return;
        Energy=static_cast<float>(Transfer);
    }
    else
    {
        const float CapacityA=FMath::Max(MassA*A->Profile.GetSpecificHeatForPhase(A->Profile.Phase),1.f);
        const float CapacityB=FMath::Max(MassB*B->Profile.GetSpecificHeatForPhase(B->Profile.Phase),1.f);
        // Conductance already includes the inverse contact length.
        const double Transfer=RuneRoomSI::PairHeat(A->Profile.Temperature_K,B->Profile.Temperature_K,
            CapacityA,CapacityB,Conductance,AreaM2,1.,DeltaSeconds);
        if(!FMath::IsFinite(Transfer) || FMath::Abs(Transfer)>MAX_flt) return;
        Energy=static_cast<float>(Transfer);
    }

	// Перенос идёт через энтальпийный API: энергия, ушедшая из A, побайтово
	// приходит в B, плато плавления/кипения соблюдаются обеими сторонами.
    if(!A->CanExchangeHeat(-Energy) || !B->CanExchangeHeat(Energy)) return;
    A->ExchangeHeatJ(-Energy);
    B->ExchangeHeatJ(Energy);
}

TArray<FMaterialContactEdgeView> UThermalPropagationSubsystem::GetContactEdges() const
{
	TArray<FMaterialContactEdgeView> Edges;
	for (const auto& KV : ContactGraph)
	{
		const FMaterialContactEdge& Edge = KV.Value;
		UMaterialStateComponent* A = Edge.A.Get();
		UMaterialStateComponent* B = Edge.B.Get();
		if (!A || !B)
		{
			continue;
		}
		FMaterialContactEdgeView& View = Edges.AddDefaulted_GetRef();
		View.A = A;
		View.B = B;
		View.Normal = Edge.Normal;
		View.Location = Edge.Location;
		View.AreaM2 = Edge.AreaM2;
	}
	return Edges;
}

FThermalContactFeedStats UThermalPropagationSubsystem::GetContactFeedStats() const
{
	FThermalContactFeedStats Stats;
	if (SimCallback)
	{
		Stats.Steps = SimCallback->Steps.load(std::memory_order_relaxed);
		Stats.ConstraintsVisited = SimCallback->ConstraintsVisited.load(std::memory_order_relaxed);
		Stats.RecordsEnqueued = SimCallback->RecordsEnqueued.load(std::memory_order_relaxed);
	}
	return Stats;
}
