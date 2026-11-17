#include "RunePhysicsWorldSubsystem.h"
#include "RunePhysicsComponent.h"
#include "../Physics/MaterialReactions.h"
#include "../Physics/ChemTuning.h"
#include "RuneEffectSolver.h"
#include "RunePhysicsTypes.h"
#include "HealthComponent.h"
#include "GameFramework/Actor.h"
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
	}
	if (StepsDone >= RunePhysicsTuning::MaxStepsPerTick && FixedAccumulator >= RunePhysicsTuning::FixedStepSeconds)
	{
		DroppedSteps += FMath::RoundToInt(FixedAccumulator / RunePhysicsTuning::FixedStepSeconds);
		FixedAccumulator = 0.f;
	}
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
	struct FBoundsEntry { URunePhysicsComponent* Component=nullptr; FVector Center=FVector::ZeroVector; float Radius=0.f; };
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
	const float CellSize = 2.f * MaxReach;
	TMap<FIntVector, TArray<int32>> Grid;
	for (int32 Index=0; Index<Entries.Num(); ++Index)
	{
		const FBoundsEntry& E=Entries[Index]; const float R=E.Radius+RunePhysicsTuning::ContactProximityCm;
		const FIntVector Lo(FMath::FloorToInt((E.Center.X-R)/CellSize),FMath::FloorToInt((E.Center.Y-R)/CellSize),FMath::FloorToInt((E.Center.Z-R)/CellSize));
		const FIntVector Hi(FMath::FloorToInt((E.Center.X+R)/CellSize),FMath::FloorToInt((E.Center.Y+R)/CellSize),FMath::FloorToInt((E.Center.Z+R)/CellSize));
		for(int32 X=Lo.X;X<=Hi.X;++X) for(int32 Y=Lo.Y;Y<=Hi.Y;++Y) for(int32 Z=Lo.Z;Z<=Hi.Z;++Z) Grid.FindOrAdd(FIntVector(X,Y,Z)).Add(Index);
	}
	const int32 N=Entries.Num(); TSet<uint64> Seen; Seen.Reserve(N*2); TArray<uint64> Keys;
	for(int32 A=0;A<N;++A)
	{
		const FBoundsEntry& E=Entries[A]; const float R=E.Radius+RunePhysicsTuning::ContactProximityCm;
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
		Pair.PairConductivity=FMath::Min(Entries[A].Component->Profile.GetEffectiveConductivity(),Entries[B].Component->Profile.GetEffectiveConductivity());
		ContactPairs.Add(Pair); Entries[A].Component->bInContact=true; Entries[B].Component->bInContact=true;
	}
	BroadphaseMicrosecondsLast=(FPlatformTime::Seconds()-StartTime)*1e6;
	UE_LOG(LogTemp,Warning,TEXT("RUNEPHYS: broadphase alive=%d candidates=%d pairs=%d droppedTotal=%d rotation=%d (%.3f ms)"),Entries.Num(),BroadphaseCandidatesLast,ContactPairs.Num(),DroppedPairCount,PairRotationOffset,BroadphaseMicrosecondsLast/1000.0);
}

void URunePhysicsWorldSubsystem::StepBlackHoles(float DeltaSeconds)
{
	(void)DeltaSeconds;
	for (const TWeakObjectPtr<URunePhysicsComponent>& Weak : Components)
	{
		URunePhysicsComponent* Hole=Weak.Get();
		if(!Hole||Hole->GetStellarState().CosmicPhase!=ECosmicState::BlackHole||!Hole->GetOwner()) continue;
		const FVector Origin=Hole->GetOwner()->GetActorLocation();
		const float RadiusCm=Hole->GetStellarState().SchwarzschildRadiusM*100.f;
		if(RadiusCm<1.f) continue;
		for(const TWeakObjectPtr<URunePhysicsComponent>& OtherWeak:Components)
		{
			URunePhysicsComponent* Other=OtherWeak.Get();
			if(!Other||Other==Hole||!Other->GetOwner()||Other->GetOwner()->IsHidden()) continue;
			const float DistanceCm=FVector::Dist(Origin,Other->GetOwner()->GetActorLocation());
			StellarCapture::FBody Body; Body.MassKg=Other->GetBodyMassKg();
			if(DistanceCm<RadiusCm&&StellarCapture::CaptureWithinRadius(Hole->StellarState,Body,DistanceCm/100.f))
			{
				Other->GetOwner()->SetActorHiddenInGame(true);
				Other->GetOwner()->SetActorEnableCollision(false);
			}
		}
	}
}

void URunePhysicsWorldSubsystem::StepWorld(float DeltaSeconds)
{
	BroadphaseAge+=DeltaSeconds;
	if(BroadphaseAge>=RunePhysicsTuning::BroadphasePeriodSeconds){BroadphaseAge=0.f;RefreshContacts();}
	for(const TWeakObjectPtr<URunePhysicsComponent>& Weak:Components) if(URunePhysicsComponent* Comp=Weak.Get()) Comp->TickFixedStep(DeltaSeconds,this);
	StepBlackHoles(DeltaSeconds);
	++ExchangeSteps;
	for(const FContactPair& Pair:ContactPairs)
	{
		URunePhysicsComponent* A=Pair.A.Get(); URunePhysicsComponent* B=Pair.B.Get(); if(!A||!B) continue;
		const float Energy=URuneEffectSolver::ComputeHeatExchange(A->Temperature,B->Temperature,A->Profile.GetEffectiveHeatCapacity(),B->Profile.GetEffectiveHeatCapacity(),A->Profile.GetEffectiveConductivity(),B->Profile.GetEffectiveConductivity(),DeltaSeconds);
		if(FMath::Abs(Energy)>=1e-8f)
		{
			A->RecordContactHeatTransfer(Energy); B->RecordContactHeatTransfer(-Energy);
			A->ApplyContactHeatDelta(-Energy/A->Profile.GetEffectiveHeatCapacity()); B->ApplyContactHeatDelta(Energy/B->Profile.GetEffectiveHeatCapacity());
		}
		FMaterialProfile& MatA = A->GetMaterialProfile();
		FMaterialProfile& MatB = B->GetMaterialProfile();
		FMaterialReaction Reaction;
		const float ReactionTemperature = FMath::Max(MatA.Temperature_K, MatB.Temperature_K);
		const float Entropy = FMath::Max(A->GetStellarEntropy(), B->GetStellarEntropy());
		if (MaterialReactions::TryReact(MatA, MatB, ReactionTemperature, Entropy, Reaction))
		{
			MaterialReactions::ApplyContactReaction(MatA, MatB, ReactionTemperature, Entropy);
		}
		for (FMaterialProfile* Material : {&MatA, &MatB})
		{
			MaterialReactions::ApplyOxidation(*Material, Material->Temperature_K, Entropy);
		}
	}
	for(const TWeakObjectPtr<URunePhysicsComponent>& Weak:Components)
	{
		URunePhysicsComponent* Comp=Weak.Get(); if(!Comp||Comp->bAsleep||FMath::Abs(Comp->StoredCharge)<1e-6f) continue;
		TArray<TPair<TWeakObjectPtr<URunePhysicsComponent>,float>> Contacts;
		for(const FContactPair& Pair:ContactPairs) if(Pair.A.Get()==Comp||Pair.B.Get()==Comp)
		{
			URunePhysicsComponent* Neighbor=Pair.A.Get()==Comp?Pair.B.Get():Pair.A.Get();
			if(Neighbor) Contacts.Add(TPair<TWeakObjectPtr<URunePhysicsComponent>,float>(Neighbor,Pair.PairConductivity));
		}
		StepChargeFlow(Comp,Contacts);
	}
}

void URunePhysicsWorldSubsystem::StepChargeFlow(URunePhysicsComponent* Component,const TArray<TPair<TWeakObjectPtr<URunePhysicsComponent>,float>>& Contacts)
{
	float ContactRateSum=0.f; for(const auto& Contact:Contacts) ContactRateSum+=Contact.Value;
	float ContactShare=0.f;
	const float TotalOut=URuneEffectSolver::ComputeChargeOutflow(Component->StoredCharge,ContactRateSum,RunePhysicsTuning::FixedStepSeconds,ContactShare);
	if(FMath::Abs(TotalOut)<1e-8f) return;
	Component->StoredCharge=FMath::Clamp(Component->StoredCharge-TotalOut,-RunePhysicsTuning::ChargeMax,RunePhysicsTuning::ChargeMax);
	if(FMath::Abs(Component->StoredCharge)<RunePhysicsTuning::SleepSnapTolerance) Component->StoredCharge=0.f;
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
