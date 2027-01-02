#include "RunePhysicsWorldSubsystem.h"
#include "Levels/ZoneBodyPersistence.h"
#include <algorithm>
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemLinks.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Runes/GravityWellActor.h"
#include "EngineUtils.h"
#include "World/SimLoadGovernor.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> GTerraDebtOverride(TEXT("Terra.Water.DebtBudget"),-1,
    TEXT("-1 startup setting, 0 standard, 1 experimental debt-aware liquid budget"));
#include "WMS/WmsCopperBridge.h"
#include "RuneChargeMaterial.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Materials/MaterialContactReactions.h"
#include "Physics/EMNetworkSubsystem.h"
#include "RunePhysicsComponent.h"
#include "../Physics/MaterialReactions.h"
#include "../Physics/ChemTuning.h"
#include "../Physics/PhysicalUnits.h"
#include "RuneEffectSolver.h"
#include "RunePhysicsTypes.h"
#include "World/WorldRulesData.h"
#include "HealthComponent.h"
#include "RuneWindSubsystem.h"
#include "RuneShallowWaterSubsystem.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Components/PrimitiveComponent.h"
#include "HAL/PlatformTime.h"

TStatId URunePhysicsWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(URunePhysicsWorldSubsystem, STATGROUP_Tickables);
}

URunePhysicsWorldSubsystem* URunePhysicsWorldSubsystem::GetCoordinator(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<URunePhysicsWorldSubsystem>() : nullptr;
}

TArray<FString> URunePhysicsWorldSubsystem::GetContactPairIds() const
{
	TArray<FString> Ids;
	Ids.Reserve(ContactPairs.Num());
	for (const FContactPair& Pair : ContactPairs)
	{
		const URunePhysicsComponent* A = Pair.A.Get();
		const URunePhysicsComponent* B = Pair.B.Get();
		if (!A || !B) continue;
		const FString NameA = GetNameSafe(A->GetOwner());
		const FString NameB = GetNameSafe(B->GetOwner());
		Ids.Add(NameA < NameB ? NameA + TEXT("|") + NameB : NameB + TEXT("|") + NameA);
	}
	return Ids;
}

void URunePhysicsWorldSubsystem::RegisterComponent(URunePhysicsComponent* Component)
{
	if (!Component) return;
	Components.AddUnique(Component);
	UE_LOG(LogTemp, Warning, TEXT("RUNEPHYS: registered %s (%d total)"), *GetNameSafe(Component->GetOwner()), Components.Num());
}

void URunePhysicsWorldSubsystem::UnregisterComponent(URunePhysicsComponent* Component)
{
	if (!Component) return;
	Components.Remove(Component);
	Component->bInContact = false;
	for (int32 Index = ContactPairs.Num() - 1; Index >= 0; --Index)
		if (ContactPairs[Index].A.Get() == Component || ContactPairs[Index].B.Get() == Component) ContactPairs.RemoveAtSwap(Index);
	UE_LOG(LogTemp, Warning, TEXT("RUNEPHYS: unregistered %s (%d total)"), *GetNameSafe(Component->GetOwner()), Components.Num());
}

void URunePhysicsWorldSubsystem::Tick(float DeltaTime)
{
    if(!(DeltaTime>0.f) || !FMath::IsFinite(DeltaTime)) return;
    auto* World=GetWorld();
    auto* Frame=FTerraWorldFrame::Get(World);
    if(Frame)
    {
        if(!Frame->CanSimulate() || Frame->bAdvancing) return;
        FixedAccumulator=Frame->PhysicsRemainderS;
        BroadphaseAge=Frame->ContactAgeS;
    }
    // Do not admit a save from a callback half way through a batch.
    bool StandaloneStep=false;
    TGuardValue<bool> BatchGuard(Frame?Frame->bAdvancing:StandaloneStep,true);
	FixedAccumulator += DeltaTime;
	if (FixedAccumulator > RunePhysicsTuning::MaxBacklogSeconds)
	{
		DroppedSteps += FMath::Max(1, FMath::RoundToInt((FixedAccumulator - RunePhysicsTuning::MaxBacklogSeconds) / RunePhysicsTuning::FixedStepSeconds));
		FixedAccumulator = RunePhysicsTuning::MaxBacklogSeconds;
	}
	int32 StepsDone = 0;
	while (FixedAccumulator >= RunePhysicsTuning::FixedStepSeconds && StepsDone < RunePhysicsTuning::MaxStepsPerTick)
	{
		StepWorld(RunePhysicsTuning::FixedStepSeconds);
		FixedAccumulator -= RunePhysicsTuning::FixedStepSeconds;
		++StepsDone;
        if(Frame)
        {
            // Publish contacts, move charge, then evaluate chemistry. Use the
            // previously sampled contact graph between thermal boundaries.
            Frame->PhysicsPhase=(Frame->PhysicsPhase+1)%30;
            const bool HeatDue=Frame->PhysicsPhase%15==0;
            if(HeatDue)
                if(auto* Heat=World->GetSubsystem<UThermalPropagationSubsystem>()) Heat->PropagateHeat();
            Frame->Links->StepMaterialFields(World,double(RunePhysicsTuning::FixedStepSeconds),Frame->PhysicsPhase==0);
            if(Frame->PhysicsPhase%6==0)
                if(auto* Grid=World->GetSubsystem<UEMNetworkSubsystem>()) Grid->StepNetwork(.1f);
            if(HeatDue)
                if(auto* Chemistry=World->GetSubsystem<UMaterialContactReactions>()) Chemistry->ProcessContacts();
        }
	}
    if(Frame)
    {
        // Preserve the bounded tail across frames and save/load, instead of
        // dropping it when a frame hits the per-tick work cap.
        Frame->PhysicsRemainderS=FixedAccumulator;
        Frame->ContactAgeS=BroadphaseAge;
        if(StepsDone>0)
        {
            const float CompletedS=StepsDone*RunePhysicsTuning::FixedStepSeconds;
            Frame->LakeBatch.ExecuteIfBound(CompletedS);
            Frame->SceneBatch.ExecuteIfBound(CompletedS);
        }
        return;
    }
	if (StepsDone >= RunePhysicsTuning::MaxStepsPerTick && FixedAccumulator >= RunePhysicsTuning::FixedStepSeconds)
	{
		DroppedSteps += FMath::RoundToInt(FixedAccumulator / RunePhysicsTuning::FixedStepSeconds);
		FixedAccumulator = 0.f;
	}
}

FVector URunePhysicsWorldSubsystem::GetSimLodReferenceLocation() const
{
	if (const UWorld* W = GetWorld())
	{
		if (const APlayerController* PC = W->GetFirstPlayerController())
		{
			if (const APawn* P = PC->GetPawn()) { return P->GetActorLocation(); }
		}
	}
	return FVector::ZeroVector;
}

void URunePhysicsWorldSubsystem::RefreshContacts()
{
	const double StartTime = FPlatformTime::Seconds();
	ContactPairs.Reset();
	for (const TWeakObjectPtr<URunePhysicsComponent>& Weak : Components) if (URunePhysicsComponent* Comp = Weak.Get()) Comp->bInContact = false;
	TArray<URunePhysicsComponent*> Alive;
	Alive.Reserve(Components.Num());
	for (const TWeakObjectPtr<URunePhysicsComponent>& Weak : Components) if (URunePhysicsComponent* Comp = Weak.Get()) Alive.Add(Comp);
	Components.Reset();
	for (URunePhysicsComponent* Comp : Alive) Components.Add(Comp);
	struct FBoundsEntry { URunePhysicsComponent* Component=nullptr; FVector Center=FVector::ZeroVector; float Radius=0.f; bool bOversized=false; };
	TArray<FBoundsEntry> Entries;
	Entries.Reserve(Alive.Num());
	for (URunePhysicsComponent* Comp : Alive)
	{
		const AActor* Actor = Comp->GetOwner();
		if (!Actor) continue;
		const UPrimitiveComponent* Prim = Comp->SimulatingPrimitive.Get();
		if (!Prim) Prim = Cast<UPrimitiveComponent>(Actor->GetRootComponent());
		if (!Prim) continue;
		FBoundsEntry& Entry = Entries.AddDefaulted_GetRef();
		Entry.Component = Comp; Entry.Center = Prim->Bounds.Origin; Entry.Radius = Prim->Bounds.SphereRadius;
	}
	BroadphaseCandidatesLast = 0;
	if (Entries.Num() < 2) { BroadphaseMicrosecondsLast = (FPlatformTime::Seconds() - StartTime) * 1e6; return; }
	float MaxReach = 0.f;
	for (const FBoundsEntry& Entry : Entries) MaxReach = FMath::Max(MaxReach, Entry.Radius + RunePhysicsTuning::ContactProximityCm);
	// LOG-48 fix4 (P2-8): CellSize was 2*MaxReach, so one giant water surface
	// (river/lake box, radius ~40000 uu) inflated every cell to ~800 m and collapsed
	// the forest into 1-2 cells -> ~1.4M pair tests (44-50 ms each refresh). Clamp
	// CellSize to contact scale and route oversized bodies (AABB span > MaxSpan
	// cells/axis) through a bounded brute-force pass instead of the grid. The pair
	// SET is unchanged (same geometric dist test), so exchange semantics and the
	// B1_PairIdentities_Fairness gate (geometric pairing + full rotation coverage)
	// hold; an activity/tier filter would starve that gate's inactive FAR dummies.
	constexpr float MinCellSize = 100.f;
	// 2000 uu keeps the large stylized forest trees (reach ~1500 uu) inside the
	// grid (span <= MaxSpanPerAxis). A finer cell (600) misclassified them as
	// oversized -> 1200 trees x N brute force -> 45-90 ms (measured, worse).
	constexpr float MaxCellSize = 2000.f;
	constexpr int32 MaxSpanPerAxis = 4;
	const float CellSize = FMath::Clamp(2.f * MaxReach, MinCellSize, MaxCellSize);
	TMap<FIntVector, TArray<int32>> Grid;
	TArray<int32> Oversized;
	for (int32 Index=0; Index<Entries.Num(); ++Index)
	{
		FBoundsEntry& E=Entries[Index]; const float R=E.Radius+RunePhysicsTuning::ContactProximityCm;
		const FIntVector Lo(FMath::FloorToInt((E.Center.X-R)/CellSize),FMath::FloorToInt((E.Center.Y-R)/CellSize),FMath::FloorToInt((E.Center.Z-R)/CellSize));
		const FIntVector Hi(FMath::FloorToInt((E.Center.X+R)/CellSize),FMath::FloorToInt((E.Center.Y+R)/CellSize),FMath::FloorToInt((E.Center.Z+R)/CellSize));
		if (Hi.X-Lo.X+1>MaxSpanPerAxis || Hi.Y-Lo.Y+1>MaxSpanPerAxis || Hi.Z-Lo.Z+1>MaxSpanPerAxis) { E.bOversized=true; Oversized.Add(Index); continue; }
		for(int32 X=Lo.X;X<=Hi.X;++X) for(int32 Y=Lo.Y;Y<=Hi.Y;++Y) for(int32 Z=Lo.Z;Z<=Hi.Z;++Z) Grid.FindOrAdd(FIntVector(X,Y,Z)).Add(Index);
	}
	const int32 N=Entries.Num(); TSet<uint64> Seen; Seen.Reserve(N*2); TArray<uint64> Keys;
	for(int32 A=0;A<N;++A)
	{
		const FBoundsEntry& E=Entries[A]; if(E.bOversized) continue; const float R=E.Radius+RunePhysicsTuning::ContactProximityCm;
		const FIntVector Lo(FMath::FloorToInt((E.Center.X-R)/CellSize),FMath::FloorToInt((E.Center.Y-R)/CellSize),FMath::FloorToInt((E.Center.Z-R)/CellSize));
		const FIntVector Hi(FMath::FloorToInt((E.Center.X+R)/CellSize),FMath::FloorToInt((E.Center.Y+R)/CellSize),FMath::FloorToInt((E.Center.Z+R)/CellSize));
		for(int32 X=Lo.X;X<=Hi.X;++X) for(int32 Y=Lo.Y;Y<=Hi.Y;++Y) for(int32 Z=Lo.Z;Z<=Hi.Z;++Z)
		{
			const TArray<int32>* Cell=Grid.Find(FIntVector(X,Y,Z)); if(!Cell) continue;
			for(int32 B:*Cell)
			{
				if(B<=A) continue; const uint64 Key=static_cast<uint64>(A)*N+B; if(Seen.Contains(Key)) continue;
				const FBoundsEntry& EB=Entries[B];
				if(FVector::Dist(E.Center,EB.Center)<=E.Radius+EB.Radius+RunePhysicsTuning::ContactProximityCm){Seen.Add(Key);Keys.Add(Key);}
			}
		}
	}
	// Oversized bodies (giant water surfaces / level geometry): bounded brute force
	// against every entry with the SAME dist test, canonical key dedup. O(Oversized*N)
	// instead of inserting a 40000 uu radius into ~500k grid cells.
	for(int32 A:Oversized)
	{
		const FBoundsEntry& E=Entries[A];
		for(int32 B=0;B<N;++B)
		{
			if(B==A) continue;
			const int32 LoIdx=FMath::Min(A,B), HiIdx=FMath::Max(A,B);
			const uint64 Key=static_cast<uint64>(LoIdx)*N+HiIdx; if(Seen.Contains(Key)) continue;
			const FBoundsEntry& EB=Entries[B];
			if(FVector::Dist(E.Center,EB.Center)<=E.Radius+EB.Radius+RunePhysicsTuning::ContactProximityCm){Seen.Add(Key);Keys.Add(Key);}
		}
	}
	BroadphaseCandidatesLast=Keys.Num(); int32 Limit=Keys.Num();
	if(Limit>RunePhysicsTuning::MaxCachedPairs)
	{
		DroppedPairCount+=Limit-RunePhysicsTuning::MaxCachedPairs; PairRotationOffset=(PairRotationOffset+1)%Limit;
		TArray<uint64> Rotated; Rotated.SetNum(Limit); for(int32 K=0;K<Limit;++K) Rotated[K]=Keys[(PairRotationOffset+K)%Limit];
		Keys=MoveTemp(Rotated); Limit=RunePhysicsTuning::MaxCachedPairs;
	}
	ContactPairs.Reserve(Limit);
	for(int32 P=0;P<Limit;++P)
	{
		const int32 A=static_cast<int32>(Keys[P]/N), B=static_cast<int32>(Keys[P]%N); FContactPair Pair;
		Pair.A=Entries[A].Component; Pair.B=Entries[B].Component;
		Pair.PairConductivity=FMath::Min(RuneChargeMaterial::Conductivity(Entries[A].Component),RuneChargeMaterial::Conductivity(Entries[B].Component));
		ContactPairs.Add(Pair); Entries[A].Component->bInContact=true; Entries[B].Component->bInContact=true;
	}
	BroadphaseMicrosecondsLast=(FPlatformTime::Seconds()-StartTime)*1e6;
	UE_LOG(LogTemp,Warning,TEXT("RUNEPHYS: broadphase alive=%d candidates=%d pairs=%d droppedTotal=%d rotation=%d (%.3f ms)"),Entries.Num(),BroadphaseCandidatesLast,ContactPairs.Num(),DroppedPairCount,PairRotationOffset,BroadphaseMicrosecondsLast/1000.0);
}

// Only explicit finite bodies share their catalogue state. A basin, for example,
// owns its mass in a separate water ledger and must not be consumed as a solid.
static UMaterialStateComponent* RuneWorldCatalogBody(URunePhysicsComponent* Comp)
{
	static const FName Tag(TEXT("RuneCatalogBody"));
	AActor* Owner = Comp->GetOwner();
	return Owner && Owner->ActorHasTag(Tag) ? Owner->FindComponentByClass<UMaterialStateComponent>() : nullptr;
}

void URunePhysicsWorldSubsystem::StepBlackHoles(float DeltaSeconds)
{
	(void)DeltaSeconds;
	// Freeze admission radii at step start. Resolve overlapping horizons by
	// normalized distance before changing masses or retiring any components.
	TArray<URunePhysicsComponent*> Holes;
	TArray<URunePhysicsComponent*> Bodies;
	float MaxRadiusCm = 0.f;
	for (const TWeakObjectPtr<URunePhysicsComponent>& Weak : Components)
	{
		URunePhysicsComponent* Comp = Weak.Get();
		if (!Comp || !Comp->GetOwner()) continue;
		Bodies.Add(Comp);
		if (Comp->GetStellarState().CosmicPhase == ECosmicState::BlackHole)
		{
			Holes.Add(Comp);
			MaxRadiusCm = FMath::Max(MaxRadiusCm, static_cast<float>(PhysicalUnits::MToCm(Comp->GetStellarState().SchwarzschildRadiusM)));
		}
	}
	if (Holes.Num() == 0 || Bodies.Num() < 2) return;
	const float CellSize = FMath::Max(MaxRadiusCm, 100.f);
	TMap<FIntVector, TArray<int32>> Grid;
	for (int32 Index = 0; Index < Bodies.Num(); ++Index)
	{
		const FVector Location = Bodies[Index]->GetOwner()->GetActorLocation();
		const FIntVector Cell(FMath::FloorToInt(Location.X / CellSize),
			FMath::FloorToInt(Location.Y / CellSize), FMath::FloorToInt(Location.Z / CellSize));
		Grid.FindOrAdd(Cell).Add(Index);
	}
	struct FGravityClaim
	{
		URunePhysicsComponent* Winner = nullptr;
		double Score = 0.;
		float DistanceM = 0.f;
	};
	TArray<FGravityClaim> Claims;
	Claims.SetNum(Bodies.Num());
	// Total order for coincident wells; a merger must always go uphill.
	// This makes the merge graph acyclic even with three overlapping holes.
	auto Stronger = [](const URunePhysicsComponent& A, const URunePhysicsComponent& B)
	{
		const float MA = A.GetStellarState().AggregatedMassKg, MB = B.GetStellarState().AggregatedMassKg;
		if (MA != MB) return MA > MB;
		const FVector PA = A.GetOwner()->GetActorLocation(), PB = B.GetOwner()->GetActorLocation();
		if (PA.X != PB.X) return PA.X < PB.X;
		if (PA.Y != PB.Y) return PA.Y < PB.Y;
		if (PA.Z != PB.Z) return PA.Z < PB.Z;
		return A.GetOwner()->GetFName().LexicalLess(B.GetOwner()->GetFName());
	};
	for (URunePhysicsComponent* Hole : Holes)
	{
		if (!IsValid(Hole) || !Hole->GetOwner() || Hole->GetOwner()->IsHidden()) continue;
		const FVector Origin = Hole->GetOwner()->GetActorLocation();
		const float RadiusCm = static_cast<float>(PhysicalUnits::MToCm(Hole->GetStellarState().SchwarzschildRadiusM));
		if (RadiusCm < 1.f) continue;
		const FIntVector Lo(FMath::FloorToInt((Origin.X - RadiusCm) / CellSize),
			FMath::FloorToInt((Origin.Y - RadiusCm) / CellSize), FMath::FloorToInt((Origin.Z - RadiusCm) / CellSize));
		const FIntVector Hi(FMath::FloorToInt((Origin.X + RadiusCm) / CellSize),
			FMath::FloorToInt((Origin.Y + RadiusCm) / CellSize), FMath::FloorToInt((Origin.Z + RadiusCm) / CellSize));
		for (int32 X = Lo.X; X <= Hi.X; ++X)
		for (int32 Y = Lo.Y; Y <= Hi.Y; ++Y)
		for (int32 Z = Lo.Z; Z <= Hi.Z; ++Z)
		{
			const TArray<int32>* Cell = Grid.Find(FIntVector(X, Y, Z));
			if (!Cell) continue;
			for (int32 Index : *Cell)
			{
				URunePhysicsComponent* Other = Bodies[Index];
				if (!IsValid(Other) || Other == Hole || !Other->GetOwner() || Other->GetOwner()->IsHidden()) continue;
				const float DistanceCm = FVector::Dist(Origin, Other->GetOwner()->GetActorLocation());
				if (DistanceCm >= RadiusCm) continue;
				if (Other->GetStellarState().CosmicPhase == ECosmicState::BlackHole && !Stronger(*Hole,*Other)) continue;
				auto& Claim = Claims[Index];
				const double Score = double(DistanceCm) / RadiusCm;
				if (!Claim.Winner || Score < Claim.Score || (Score == Claim.Score && Stronger(*Hole,*Claim.Winner)))
					Claim = {Hole,Score,DistanceCm / 100.f};
			}
		}
	}

	TArray<int32> Pending;
	for (int32 I=0;I<Claims.Num();++I) if (Claims[I].Winner) Pending.Add(I);
	// Ordinary matter first, then smaller holes before their parents.
	// Sorting finishes before any mass changes.
	Pending.Sort([&](int32 A,int32 B)
	{
		const bool HA = Bodies[A]->GetStellarState().CosmicPhase == ECosmicState::BlackHole;
		const bool HB = Bodies[B]->GetStellarState().CosmicPhase == ECosmicState::BlackHole;
		if (HA != HB) return !HA;
		return Stronger(*Bodies[B],*Bodies[A]);
	});
	for (int32 Index : Pending)
	{
		auto* Other = Bodies[Index];
		auto* Hole = Claims[Index].Winner;
		if (!IsValid(Other) || !IsValid(Hole)) continue;
		auto* Source = RuneWorldCatalogBody(Other);
		StellarCapture::FBody Body;
		Body.MassKg = Source ? Source->GetMassKg() : Other->GetBodyMassKg();
		if (Other->GetStellarState().CosmicPhase == ECosmicState::BlackHole)
			Body.MassKg = FMath::Max(Body.MassKg, Other->GetStellarState().AggregatedMassKg);
		if (!StellarCapture::CaptureWithinRadius(Hole->StellarState,Body,Claims[Index].DistanceM)) continue;
		Hole->PhysicalSchwarzschildRadiusM = static_cast<float>(2. * PhysicalUnits::GravitationalConstant *
			Hole->StellarState.AggregatedMassKg / FMath::Square(PhysicalUnits::SpeedOfLight));
		auto* Owner = Other->GetOwner();
		Owner->SetActorHiddenInGame(true);
		if (auto* Root = Cast<UPrimitiveComponent>(Owner->GetRootComponent()))
			if (Root->IsSimulatingPhysics()) Root->SetSimulatePhysics(false);
		Owner->SetActorEnableCollision(false);
		if (Source && Source->IsRegistered()) Source->UnregisterComponent();
		UnregisterComponent(Other);
		Other->DestroyComponent();
	}
}

void URunePhysicsWorldSubsystem::StepWorld(float DeltaSeconds)
{
    const auto* FrameGate=FTerraWorldFrame::Get(GetWorld());
    if(FrameGate && !FrameGate->CanSimulate()) return;
	BroadphaseAge+=DeltaSeconds;
	if(BroadphaseAge>=RunePhysicsTuning::BroadphasePeriodSeconds){BroadphaseAge=0.f;RefreshContacts();}
	// Snapshot: TickFixedStep may fracture a body and register fragment components into
	// Components mid-loop; iterating a copy keeps the ranged-for stable (Array.h:375 ensure).
	const TArray<TWeakObjectPtr<URunePhysicsComponent>> StepComponents = Components;
	// Sim-LOD: distance from the player pawn selects the tick tier. NEAR full
	// sim; MEDIUM coarse thermal; FAR statistical (game-hour). NEAR+MEDIUM count
	// against ActiveBodyBudget; FAR does not. Wake-on-approach is implicit: the
	// tier is recomputed every step, so entering NEAR promotes immediately.
	const FVector SimLodRef = GetSimLodReferenceLocation();
    // Resolve scarce slots before ticking. Keep the actual update order intact:
    // fracture callbacks may retire other members of this snapshot.
    TBitArray<> Admitted;
    if(FrameGate && StepComponents.Num()>WorldRules::ActiveBodyBudget)
    {
        struct FCandidate
        {
            int32 Index;
            bool Important;
            double DistanceSq;
            FVector Position;
        };
        TArray<FCandidate> Candidates;
        Candidates.Reserve(StepComponents.Num());
        for(int32 I=0;I<StepComponents.Num();++I)
        {
            const auto* Body=StepComponents[I].Get();
            const auto* Owner=Body?Body->GetOwner():nullptr;
            if(!IsValid(Owner) || Owner->IsHidden()) continue;
            const FVector Position=Owner->GetActorLocation();
            if(Position.ContainsNaN()) continue;
            const double D2=FVector::DistSquared(Position,SimLodRef);
            const bool Important=Body->GetSimLodImportanceRemaining()>DeltaSeconds ||
                Body->GetStellarState().CosmicPhase!=ECosmicState::None;
            if(Important || D2<FMath::Square(double(WorldRules::SimLodMediumUU)))
                Candidates.Add(FCandidate{I,Important,D2,Position});
        }
        if(Candidates.Num()>WorldRules::ActiveBodyBudget)
        {
            auto Prefer=[&StepComponents](const FCandidate& A,const FCandidate& B)
            {
                if(A.Important!=B.Important) return A.Important;
                if(A.DistanceSq!=B.DistanceSq) return A.DistanceSq<B.DistanceSq;
                if(A.Position.X!=B.Position.X) return A.Position.X<B.Position.X;
                if(A.Position.Y!=B.Position.Y) return A.Position.Y<B.Position.Y;
                if(A.Position.Z!=B.Position.Z) return A.Position.Z<B.Position.Z;
                const auto* Left=StepComponents[A.Index]->GetOwner();
                const auto* Right=StepComponents[B.Index]->GetOwner();
                const FName L=ZoneBodyPersistence::ExchangeId(Left);
                const FName R=ZoneBodyPersistence::ExchangeId(Right);
                return L==R?Left->GetFName().LexicalLess(Right->GetFName()):L.LexicalLess(R);
            };
            auto* First=Candidates.GetData();
            std::partial_sort(First,First+WorldRules::ActiveBodyBudget,First+Candidates.Num(),Prefer);
            Admitted.Init(false,StepComponents.Num());
            for(int32 I=0;I<WorldRules::ActiveBodyBudget;++I) Admitted[Candidates[I].Index]=true;
        }
    }
	int32 FullSimCount = 0;
	for(int32 StepIndex=0;StepIndex<StepComponents.Num();++StepIndex)
	{
		URunePhysicsComponent* Comp=StepComponents[StepIndex].Get(); if(!Comp) continue;
        if(FrameGate && (!IsValid(Comp->GetOwner()) || Comp->GetOwner()->IsHidden())) continue;
		const AActor* BodyOwner = Comp->GetOwner();
		const float DistUU = BodyOwner ? FVector::Dist(BodyOwner->GetActorLocation(), SimLodRef) : 0.f;
		// LOG-47: importance decays on the fixed-step clock (world time does not
		// advance in headless test pumps). Importance promotes to FULL.
		Comp->DecaySimLodImportance(DeltaSeconds);
		// Medium/Far skip TickStellarPhysics. An active stellar phase must
		// keep advancing even after cast importance expires at the Near boundary.
		// Use the existing importance path, including its active-body budget.
		const bool bImportant = Comp->IsSimLodImportant()
			|| Comp->GetStellarState().CosmicPhase != ECosmicState::None;
		URunePhysicsComponent::ESimLodTier Tier =
			(DistUU < WorldRules::SimLodNearUU || bImportant) ? URunePhysicsComponent::ESimLodTier::Near :
			(DistUU < WorldRules::SimLodMediumUU ? URunePhysicsComponent::ESimLodTier::Medium :
				URunePhysicsComponent::ESimLodTier::Far);
		if (Tier != URunePhysicsComponent::ESimLodTier::Far)
		{
			if (FullSimCount >= WorldRules::ActiveBodyBudget || (Admitted.Num() && !Admitted[StepIndex]))
			{
				// Over-budget demotes to FAR, but an importance-woken body never
				// drops below MEDIUM (coarse sim keeps the interaction alive).
				Tier = bImportant ? URunePhysicsComponent::ESimLodTier::Medium : URunePhysicsComponent::ESimLodTier::Far;
			}
			else { ++FullSimCount; }
		}
		Comp->SetSimLodTier(Tier);
		if (Tier == URunePhysicsComponent::ESimLodTier::Near) { Comp->TickFixedStep(DeltaSeconds,this); }
		else if (Tier == URunePhysicsComponent::ESimLodTier::Medium) { Comp->TickMediumStep(DeltaSeconds,this); }
		else { Comp->TickFarStep(DeltaSeconds,this); }
	}
	LastFullSimCount = FullSimCount;
	// LOG-47 wind layer (thin reuse): NEAR drag + field wind write + downwind
	// fire-spread assist; fluid LOD wake window decays on the same fixed clock.
	URuneWindSubsystem* WindSys = GetWorld() ? GetWorld()->GetSubsystem<URuneWindSubsystem>() : nullptr;
	if (WindSys)
	{
		WindSys->StepWindPhysics(DeltaSeconds);
		if(!FrameGate) WindSys->StepFireSpreadAssist(DeltaSeconds);
	}
	if (URuneShallowWaterSubsystem* Fluid = URuneShallowWaterSubsystem::Get(GetWorld()))
	{
		Fluid->TickFluidLod(DeltaSeconds);
        if(Fluid->IsWorldSimulationActive())
        {
            const auto* Gov=GetWorld()->GetSubsystem<USimLoadGovernorSubsystem>();
            const int32 Load=Gov?Gov->GetLevel():0;
            auto& Liquid=Fluid->SphCore();
            const auto* Clock=Fluid->ReservoirClock.Get();
            auto* Lake=Clock?Cast<AStTerrainLakeVolume>(Clock->GetOwner()):nullptr;
            const bool PhaseReady=Lake && Lake->PrepareWaterStep(Liquid.GetVolume().bFrozen);
            TArray<WaterSph::FLiquidAttractor,TInlineAllocator<4>> Sources;
            if(Liquid.ParticleCount()>0 || !Liquid.IceCells().IsEmpty())
            {
                for(TActorIterator<AGravityWellActor> It(GetWorld());It;++It)
                {
                    if(It->IsHidden() || It->LiquidReachCm()<=0.) continue;
                    const FVector Center=It->GetActorLocation();
                    if(Liquid.HasBoundary() && Liquid.GetBoundary().ComputeSquaredDistanceToPoint(Center)>
                        FMath::Square(It->LiquidReachCm())) continue;
                    Sources.Add(WaterSph::FLiquidAttractor{Center,It->LiquidReachCm(),It->LiquidMuM3S2()});
                }
            }
            static const bool Indexed=FParse::Param(FCommandLine::Get(),TEXT("TerraWakeIndex"));
            Liquid.ConfigureIndexedWake(Indexed);
            Liquid.ConfigureLiveRows(!FParse::Param(FCommandLine::Get(),TEXT("TerraNoCsr")));
            Liquid.ConfigureVectorDistances(!FParse::Param(FCommandLine::Get(),TEXT("TerraScalarDistances")));
            const float Rate=Clock ? Clock->GetStellarField().TimeRate : 1.f;
            const float LocalDt=DeltaSeconds*RunePhysicsTuning::TimeRateClamp(Rate);
            // A stopped reservoir also pauses queued spans, without discarding history.
            if(PhaseReady && FMath::IsFinite(LocalDt) && LocalDt>0.f)
            {
                if(Liquid.GetVolume().bFrozen)
                    Liquid.AdvanceMovingIce(LocalDt,MakeArrayView(Sources));
                else
                {
                    const double BedBefore=Liquid.BedDissipationJ();
                    static const bool AgeDebt=FParse::Param(FCommandLine::Get(),TEXT("TerraDebtBudget"));
                    const int32 WorkLimit=USimLoadGovernorSubsystem::LiquidStepBudget(Load,
                        Liquid.LiquidBacklogS(),Liquid.Params.FixedDtS,
                        GTerraDebtOverride.GetValueOnGameThread()<0 ? AgeDebt : GTerraDebtOverride.GetValueOnGameThread()>0);
                    Liquid.AdvanceLiquid(LocalDt,WorkLimit,MakeArrayView(Sources));
                    const double Heat=Liquid.BedDissipationJ()-BedBefore;
                    if(Heat>0.) Lake->DepositBedDissipation(Heat);
                }
            }
        }
#if WITH_DEV_AUTOMATION_TESTS
		// AM-03B diagnostic only. Never enable on an ordinary game world.
		auto& WaterCore = Fluid->SphCore();
		if (WaterCore.bProbeWorldStep && WaterCore.GetVolume().bFrozen)
		{
			WaterCore.StepIce(DeltaSeconds);
		}
		else if (WaterCore.bProbeWorldStep && WaterCore.ParticleCount() > 0 && !WaterCore.GetVolume().bFrozen)
		{
			WaterCore.Step(DeltaSeconds, 0);
		}
#endif
	}
	StepBlackHoles(DeltaSeconds);
	RadiationElapsed += DeltaSeconds;
	if (RadiationElapsed >= 1.f / 20.f)
	{
		StepCatalogRadiation(RadiationElapsed);
		RadiationElapsed = 0.f;
	}
	++ExchangeSteps;
	// Read launch options once per step. A contact storm can visit thousands of pairs per frame.
	const bool bTerraContactTrace = FParse::Param(FCommandLine::Get(),TEXT("TerraTrace"));
	for(const FContactPair& Pair:ContactPairs)
	{
		URunePhysicsComponent* A=Pair.A.Get(); URunePhysicsComponent* B=Pair.B.Get(); if(!A||!B) continue;
		FWmsWriteScope AdmitA(A->GetOwner()), AdmitB(B->GetOwner());
		if (!AdmitA.Allowed() || !AdmitB.Allowed()) continue;
		// Per-contact heat/EM exchange is a NEAR-tier cost only.
		if (A->GetSimLodTier()!=URunePhysicsComponent::ESimLodTier::Near || B->GetSimLodTier()!=URunePhysicsComponent::ESimLodTier::Near) continue;
		// G pair-clock: ONE multiplier per process step = min(TimeRate) of the two
		// ends. True zero at either end freezes exchange/reaction/oxidation below
		// (no process advance); dt is multiplied once, never per end.
		const float PairClock=RunePhysicsTuning::TimeRatePairClock(A->GetStellarField().TimeRate,B->GetStellarField().TimeRate);
		const float ProcessDt=DeltaSeconds*PairClock;
		if(ProcessDt<=0.f) continue;
        // Registered catalog materials exchange enthalpy on the Chaos manifold.
        // The broadphase is not a second heat source across air gaps.
        if(FrameGate && (RuneWorldCatalogBody(A) || RuneWorldCatalogBody(B))) continue;
		const float Energy=URuneEffectSolver::ComputeHeatExchange(A->Temperature,B->Temperature,A->Profile.GetEffectiveHeatCapacity(),B->Profile.GetEffectiveHeatCapacity(),A->Profile.GetEffectiveConductivity(),B->Profile.GetEffectiveConductivity(),ProcessDt);
		if(FMath::Abs(Energy)>=1e-8f)
		{
			if (bTerraContactTrace && A->GetOwner() && B->GetOwner())
            {
                UE_LOG(LogTemp, Display, TEXT("R3_CAUSE kind=Contact frame=%llu time=%.6f src=%s dst=%s cm=%.6f effective=%.9g dt=%.9g clock=%.9g"),
                    uint64(GFrameCounter),GetWorld()->GetTimeSeconds(),*A->GetOwner()->GetName(),*B->GetOwner()->GetName(),
                    FVector::Dist(A->GetOwner()->GetActorLocation(),B->GetOwner()->GetActorLocation()),Energy,ProcessDt,PairClock);
            }
            A->RecordContactHeatTransfer(Energy); B->RecordContactHeatTransfer(-Energy);
			A->ApplyContactHeatDelta(-Energy/A->Profile.GetEffectiveHeatCapacity()); B->ApplyContactHeatDelta(Energy/B->Profile.GetEffectiveHeatCapacity());
		}
		// LOG-47 thermal advection: heat carried downwind on top of conduction.
		// Gated by WindMinEffectSpeedUU so windless worlds keep the exact legacy
		// exchange (pair-clock regression). Not recorded in conduction diagnostics.
		if (WindSys)
		{
			const AActor* AdvOwnerA = A->GetOwner();
			const AActor* AdvOwnerB = B->GetOwner();
			if (AdvOwnerA && AdvOwnerB)
			{
				const FVector AdvMid = (AdvOwnerA->GetActorLocation() + AdvOwnerB->GetActorLocation()) * 0.5;
				const FVector WindUU = WindSys->GetWindAtPosition(AdvMid);
				if (WindUU.Size() >= WorldRules::WindMinEffectSpeedUU)
				{
					const FVector DirAB = (AdvOwnerB->GetActorLocation() - AdvOwnerA->GetActorLocation()).GetSafeNormal();
					const float DownwindUU = FMath::Max(0.f, FVector::DotProduct(WindUU, DirAB));
					const float AdvEnergy = WorldRules::WindThermalAdvectionCoefficient * (DownwindUU / 100.f)
						* (A->Temperature - B->Temperature) * ProcessDt;
					if (FMath::Abs(AdvEnergy) >= 1e-8f)
					{
						A->ApplyContactHeatDelta(-AdvEnergy / A->Profile.GetEffectiveHeatCapacity());
						B->ApplyContactHeatDelta(AdvEnergy / B->Profile.GetEffectiveHeatCapacity());
					}
				}
			}
		}
		// Catalogue bodies are registered with UMaterialContactReactions.
		// Its Chaos manifold owns chemistry. The rune proximity spheres above
		// may overlap across empty space and must not run a second reaction.
		if (RuneWorldCatalogBody(A) || RuneWorldCatalogBody(B)) continue;
		FMaterialProfile& MatA = A->GetMaterialProfile();
		FMaterialProfile& MatB = B->GetMaterialProfile();
		FMaterialReaction Reaction;
		const float ReactionTemperature = FMath::Max(MatA.Temperature_K, MatB.Temperature_K);
		const float Entropy = FMath::Max(A->GetStellarEntropy(), B->GetStellarEntropy());
		if (MaterialReactions::TryReact(MatA, MatB, ReactionTemperature, Entropy, Reaction))
		{
			MaterialReactions::ApplyContactReaction(MatA, MatB, ReactionTemperature, Entropy, A->GetBodyMassKg(), B->GetBodyMassKg(), ProcessDt);
		}
		for (FMaterialProfile* Material : {&MatA, &MatB})
		{
			MaterialReactions::ApplyOxidation(*Material, Material->Temperature_K, Entropy, ProcessDt);
		}
	}
	// Even Far bodies already have bounded broadphase contacts. Visit the
	// cache once per step, without activating distant full physics.
	using FChargeEdges = TArray<TPair<TWeakObjectPtr<URunePhysicsComponent>,float>>;
	TMap<TWeakObjectPtr<URunePhysicsComponent>,FChargeEdges> Charged;
	for (const auto& Weak : Components)
	{
		auto* Comp=Weak.Get();
		if (Comp && Comp->GetOwner() && !Comp->GetOwner()->IsHidden() &&
			FMath::Abs(Comp->StoredCharge)>=1e-8f && Comp->GetStellarField().TimeRate>0.f)
			Charged.Add(Weak);
	}
	if (Charged.IsEmpty()) return;
	auto AddEdge = [&Charged](const TWeakObjectPtr<URunePhysicsComponent>& Source,
		const TWeakObjectPtr<URunePhysicsComponent>& Target, float K)
	{
		auto* Edges=Charged.Find(Source);
		auto* Neighbor=Target.Get();
		if (!Edges || !Neighbor || !Neighbor->GetOwner() || Neighbor->GetOwner()->IsHidden()) return;
		const float Rate=RunePhysicsTuning::TimeRateClamp(Source->GetStellarField().TimeRate);
		const float Clock=RunePhysicsTuning::TimeRatePairClock(Rate,Neighbor->GetStellarField().TimeRate);
		// Solver dt already includes Rate for passive leakage. Apply min(A,B)
		// exactly once to the contact contribution of the same exponential.
		if (Clock>0.f && Rate>0.f) Edges->Emplace(Target,K*(Clock/Rate));
	};
	for (const auto& Pair : ContactPairs)
	{
		if (Pair.PairConductivity<=0.f) continue;
		AddEdge(Pair.A,Pair.B,Pair.PairConductivity);
		AddEdge(Pair.B,Pair.A,Pair.PairConductivity);
	}
    auto* ChargeFrame=FTerraWorldFrame::Get(GetWorld());
	for (const auto& Entry : Charged)
		if (auto* Comp=Entry.Key.Get()) StepChargeFlow(Comp,Entry.Value,ChargeFrame?ChargeFrame->Links.Get():nullptr);
}

void URunePhysicsWorldSubsystem::StepChargeFlow(URunePhysicsComponent* Component,const TArray<TPair<TWeakObjectPtr<URunePhysicsComponent>,float>>& Contacts,FTerraSystemLinks* Links)
{
	float ContactRateSum=0.f; for(const auto& Contact:Contacts) ContactRateSum+=Contact.Value;
	float ContactShare=0.f;
	const float TotalOut=URuneEffectSolver::ComputeChargeOutflow(Component->StoredCharge,ContactRateSum,RunePhysicsTuning::FixedStepSeconds * RunePhysicsTuning::TimeRateClamp(Component->GetStellarField().TimeRate),ContactShare);
	if(FMath::Abs(TotalOut)<1e-8f) return;
	FWmsWriteScope ChargeWriter(Component->GetOwner());
	if (!ChargeWriter.Allowed()) return;
    const double BeforeCharge=Component->StoredCharge;
	Component->StoredCharge=FMath::Clamp(Component->StoredCharge-TotalOut,-RunePhysicsTuning::ChargeMax,RunePhysicsTuning::ChargeMax);
	if(FMath::Abs(Component->StoredCharge)<RunePhysicsTuning::SleepSnapTolerance) Component->StoredCharge=0.f;
    if(Links)
    {
        // Contact discharge is consumed at the interface. It is not a
        // recharge of the neighbouring rune or an electrical injection.
        Links->RunePassiveLoss+=double(TotalOut)-ContactShare;
        Links->RuneContactLoss+=ContactShare;
        Links->RuneSnapLoss+=BeforeCharge-Component->StoredCharge-TotalOut;
    }
	WmsCopperNotifyActor(Component->GetOwner());
	if(Contacts.Num()==0||ContactRateSum<=0.f) return;
	for(const auto& Contact:Contacts)
	{
		URunePhysicsComponent* Neighbor=Contact.Key.Get(); if(!Neighbor) continue;
		const float Incoming=ContactShare*(Contact.Value/ContactRateSum); if(FMath::Abs(Incoming)<1e-8f) continue;
		AActor* Owner=Neighbor->GetOwner(); UHealthComponent* Health=Owner?Owner->FindComponentByClass<UHealthComponent>():nullptr;
		if(Health&&!Health->IsDead())
		{
			const float Damage=FMath::Abs(Incoming)*RunePhysicsTuning::ContactChargeDamagePerUnit*(1.f-FMath::Clamp(Neighbor->ActiveResistance,0.f,RunePhysicsTuning::ResistanceMax));
			if(Damage>KINDA_SMALL_NUMBER) Health->ApplyDamage(Damage);
		}
	}
}
