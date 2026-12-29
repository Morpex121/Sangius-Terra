// R1 RESONANCE-CHANNEL MVP implementation (accounting/validation only).
// See ResonanceComponent.h and Saved/RuneTests/roadmap/RESONANCE_MVP_TESTPLAN.md.
//
// Overload risk effects (damage / rune plague / mutation) have NO design
// formulas yet: TODO / UNIMPLEMENTED by decision - this MVP only accounts
// and records, it never invents effects.

#include "ResonanceComponent.h"
#include "RuneCasterComponent.h"
#include "RunePhysicsTestItem.h"
#include "RunePhysicsTestRoom.h"
#include "GameFramework/Actor.h"

#include "RuneMatrix.h"
#include "TimerManager.h"
#include "Engine/World.h"

namespace
{
	// TESTPLAN section 4: reason must be exactly EMPTY_CHAIN / CHAIN_LENGTH /
	// RUNE_MAGNITUDE (not the reflected enum path).
	const TCHAR* LexToString(EResonanceRejection Reason)
	{
		switch (Reason)
		{
		case EResonanceRejection::ChainLength:
			return TEXT("CHAIN_LENGTH");
		case EResonanceRejection::RuneMagnitude:
			return TEXT("RUNE_MAGNITUDE");
		case EResonanceRejection::EmptyChain:
		default:
			return TEXT("EMPTY_CHAIN");
		}
	}
}

UResonanceComponent::UResonanceComponent()
{
	// Recovery runs on a 1 s looping timer (BALANCE #16), not on tick.
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UResonanceComponent::BeginPlay()
{
	Super::BeginPlay();
    if(RoomPayerEpoch<MAX_uint64) { ++RoomPayerEpoch; bRoomPayerActive=true; }

	// Non-depleting progression counter (owner decision 2026-11-23): resonance
	// starts at BaseCapacity (10, the member default) and only grows +1/rune.
	// BeginPlay deliberately does NOT reset CurrentChannel so test seeds applied
	// before BeginPlay survive. The 1 s timer solely decays Void; no recovery.
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(RecoveryTimerHandle, this,
			&UResonanceComponent::OnRecoveryTimer, 1.0f, /*bLoop=*/true);
	}
}

float UResonanceComponent::ComputeGrowth() const
{
	// Non-depleting counter (owner decision 2026-11-23): the resonance value IS
	// the progression total. No multiplicative formula; it only grows +1/rune.
	return CurrentChannel;
}

float UResonanceComponent::GetAvailableChannel() const
{
	// Resonance is permanent progression, not depleting throughput: available
	// equals the counter. Dragon Blood no longer scales it (mechanic deferred).
	return FreeChannel();
}

FRuneCastLimits UResonanceComponent::GetCastLimits() const
{
	// Limits swing on the throughput the caster can actually push right now, so a
	// drained channel locks the long chains immediately rather than after a delay.
	// See docs/CANON.md section 7 for the threshold table.
	return RuneCastSpeed::MakeLimits(GetAvailableChannel());
}

void UResonanceComponent::AddVoidEnergy(float DeltaVoid)
{
	if (DeltaVoid <= 0.f || !FMath::IsFinite(DeltaVoid))
	{
		return;
	}
	VoidEnergy = FMath::Clamp(VoidEnergy + DeltaVoid, 0.f, RuneTuning::Resonance_VoidMax);
	OnResonanceChanged.Broadcast();
}

void UResonanceComponent::ZeroChannel()
{
	// Non-depleting resonance (owner decision 2026-11-23): a ritual no longer
	// zeroes the counter. Kept as a no-op so the cast path stays unchanged.
}

void UResonanceComponent::RefundChannel(float Amount)
{
	if (!FMath::IsFinite(Amount) || Amount <= 0.f)
	{
		return;
	}
	// A refund restores spent channel; not clamped to recovery capacity (the
	// pre-cast channel may legitimately sit above it). Exactly-once, broadcast.
	CurrentChannel = FMath::Max(0.f, CurrentChannel + Amount);
	OnResonanceChanged.Broadcast();
}

TArray<float> UResonanceComponent::DistributeCost(const TArray<FRune>& Chain) const
{
	// BALANCE #18: per-rune weights M^1.2, the same exponent URuneMatrix::
	// CalculateCost uses, so the sum of contributions is identical to it.
	TArray<float> Contributions;
	Contributions.Reserve(Chain.Num());
	for (const FRune& Rune : Chain)
	{
		Contributions.Add(FMath::Pow(Rune.Magnitude,
			RuneTuning::Resonance_CostExponent));
	}
	return Contributions;
}

bool UResonanceComponent::ValidateChain(const TArray<FRune>& Chain,
	EResonanceRejection& OutReason) const
{
	// CANONICAL #2/#4: the ONLY rejections are chain-length and per-rune
	// limits. Insufficient channel never rejects (see TrySpend).
	OutReason = EResonanceRejection::EmptyChain;
	if (Chain.Num() == 0)
	{
		return false;
	}
	if (Chain.Num() > RuneTuning::Resonance_MaxChainLength)
	{
		OutReason = EResonanceRejection::ChainLength;
		return false;
	}
	for (const FRune& Rune : Chain)
	{
		// NaN defeats plain < / > comparisons (both evaluate false), so a
		// NaN magnitude would slip through a range-only check and reach
		// the matrix. FMath::IsFinite is false for NaN and +/-Inf, making
		// the rejection explicit for all non-finite magnitudes.
		if (!FMath::IsFinite(Rune.Magnitude)
			|| Rune.Magnitude < RuneTuning::Resonance_MinMagnitudePerRune
			|| Rune.Magnitude > RuneTuning::Resonance_MaxMagnitudePerRune)
		{
			OutReason = EResonanceRejection::RuneMagnitude;
			return false;
		}
	}
	return true;
}

void UResonanceComponent::ReportInvalidChain(EResonanceRejection Reason) const
{
	UE_LOG(LogTemp, Warning, TEXT("RESONANCE: REJECTED_INVALID reason=%s"),
		LexToString(Reason));
}

bool UResonanceComponent::TrySpend(const TArray<FRune>& Chain)
{
	EResonanceRejection Reason = EResonanceRejection::EmptyChain;
	if (!ValidateChain(Chain, Reason))
	{
		ReportInvalidChain(Reason);
		return false;
	}

	// Non-depleting progression (owner decision 2026-11-23): a valid cast grows
	// resonance +1 per rune and NEVER reduces it. There is no throughput cost,
	// no overload. Void is the only price, flat per cast.
	const int32 RuneCount = Chain.Num();
	CurrentChannel += RuneCount;
	Practice += RuneCount;
	VoidEnergy = FMath::Min(VoidEnergy + VoidGainPerCast, RuneTuning::Resonance_VoidMax);

	UE_LOG(LogTemp, Warning,
		TEXT("RESONANCE: SPENT runes=%d resonance=%.3f practice=%.3f void=%.3f"),
		RuneCount, CurrentChannel, Practice, VoidEnergy);
	OnResonanceChanged.Broadcast();
	return true;
}

void UResonanceComponent::Recover(float DeltaSeconds)
{
	if (DeltaSeconds <= 0.f)
	{
		return;
	}
	// Non-depleting resonance (owner decision 2026-11-23): no channel recovery.
	// Recover solely decays Void proportionally with time constant VoidDecayTau.
	// Split calls compose exactly: exp(-dt1/tau)*exp(-dt2/tau)==exp(-(dt1+dt2)/tau).
	if (VoidEnergy > 0.f && VoidDecayTau > 0.f)
	{
		VoidEnergy *= FMath::Exp(-DeltaSeconds / VoidDecayTau);
	}
	OnResonanceChanged.Broadcast();
}

void UResonanceComponent::SetDragonBloodActive(bool bActive)
{
	bDragonBloodActive = bActive;
	OnResonanceChanged.Broadcast();
	UE_LOG(LogTemp, Warning,
		TEXT("RESONANCE: DRAGON_BLOOD state=%d multiplier=%.3f available=%.3f"),
		bActive ? 1 : 0,
		bActive ? RuneTuning::Resonance_DragonBloodMultiplier : 1.f,
		GetAvailableChannel());
}

bool UResonanceComponent::GetLastOverloadRecord(
	FResonanceOverloadRecord& OutRecord) const
{
	if (!bHasOverloadRecord)
	{
		return false;
	}
	OutRecord = LastOverload;
	return true;
}

void UResonanceComponent::OnRecoveryTimer()
{
	const float Pre = CurrentChannel;
	// Capture the pre-decay void value: the RECOVERED log's void field is
	// the post-decay value (the caster's current price state), while the
	// void decay itself happens inside Recover alongside channel recovery.
	Recover(1.0f);
	UE_LOG(LogTemp, Log,
		TEXT("RESONANCE: RECOVERED gained=%.3f current=%.3f capacity=%.3f void=%.3f"),
		CurrentChannel - Pre, CurrentChannel, ComputeGrowth(), VoidEnergy);
}

#if WITH_DEV_AUTOMATION_TESTS
void UResonanceComponent::DebugSetStateForTesting(float NewCurrentChannel,
	float NewPractice, bool bNewDragonBlood, float NewVoidEnergy)
{
	CurrentChannel = FMath::Max(0.f, NewCurrentChannel);
	Practice = FMath::Max(0.f, NewPractice);
	bDragonBloodActive = bNewDragonBlood;
	VoidEnergy = FMath::Clamp(NewVoidEnergy, 0.f,
		RuneTuning::Resonance_VoidMax);
	bHasOverloadRecord = false;
	OnResonanceChanged.Broadcast();
}
#endif

float UResonanceComponent::HeldRoomRaw() const
{
 float Held=0;
 for(const auto& Slot:RoomDebits) if(Slot.Id) Held+=Slot.HeldRaw;
 return Held;
}
float UResonanceComponent::FreeChannel() const { return FMath::Max(0.f,CurrentChannel-HeldRoomRaw()); }
uint64 UResonanceComponent::ReserveRoomSpend(URuneCasterComponent& Caster,const TArray<FRune>& Chain)
{
 check(IsInGameThread());
 EResonanceRejection Reason;
 if(!bRoomPayerActive || !IsRegistered() || !HasBegunPlay() || !GetOwner() ||
    GetOwner()->FindComponentByClass<UResonanceComponent>()!=this || !Caster.IsRoomCasterAuthorityActive() ||
    Caster.GetOwner()!=GetOwner() || !ValidateChain(Chain,Reason) || NextRoomDebit==MAX_uint64) return 0;
 FRuneChain Valid; Valid.Runes=Chain;
 const float Cost=URuneMatrix::CalculateCost(Valid),Available=GetAvailableChannel();
 const float Multiplier=bDragonBloodActive?RuneTuning::Resonance_DragonBloodMultiplier:1.f;
 if(!FMath::IsFinite(Cost) || Cost<=0 || !FMath::IsFinite(Available) || Available<0) return 0;
 for(int32 I=0;I<2;++I) if(!RoomDebits[I].Id && !RoomNotifications[I].Id)
 {
  FRoomDebit D; D.Id=++NextRoomDebit; D.Epoch=RoomPayerEpoch; D.Caster=&Caster;
  D.CasterEpoch=Caster.RoomCasterEpoch; D.CastId=Caster.RoomReservationId;
  D.ChainCount=Chain.Num(); for(int32 J=0;J<D.ChainCount;++J) D.Chain[J]=Chain[J];
  D.Cost=Cost; D.Available=Available; D.Multiplier=Multiplier;
  D.HeldRaw=0.f;
  D.Overload=false; RoomDebits[I]=D; return D.Id;
 }
 return 0;
}
bool UResonanceComponent::PrepareRoomDebit(uint64 Id,FRoomPreparedDebit& Out) const
{
 check(IsInGameThread());
 if(!bRoomPayerActive || !IsRegistered() || !HasBegunPlay() || !GetOwner() ||
    GetOwner()->FindComponentByClass<UResonanceComponent>()!=this) return false;
 for(const auto& D:RoomDebits) if(Id && D.Id==Id && D.Epoch==RoomPayerEpoch && D.Caster.IsValid() &&
    D.Caster->IsRoomCasterAuthorityActive() && D.Caster->GetOwner()==GetOwner() &&
    D.CasterEpoch==D.Caster->RoomCasterEpoch && D.CastId==D.Caster->RoomReservationId &&
    D.Caster->ReservedRoom.IsValid() && D.Caster->ReservedItem.IsValid() &&
    D.Caster->RoomReservationMatches(*D.Caster->ReservedRoom.Get(),*D.Caster->ReservedItem.Get()))
 {
  if(D.ChainCount!=D.Caster->ReservedChain.Num()) return false;
  for(int32 J=0;J<D.ChainCount;++J) if(D.Chain[J].Id!=D.Caster->ReservedChain[J].Id || D.Chain[J].Magnitude!=D.Caster->ReservedChain[J].Magnitude) return false;
  FRoomPreparedDebit P; P.Debit=D; P.SlotIndex=int32(&D-RoomDebits);
  P.BeforeChannel=CurrentChannel; P.BeforePractice=Practice; P.BeforeVoid=VoidEnergy;
  P.Channel=CurrentChannel+D.ChainCount;
  P.NextPractice=Practice+D.ChainCount;
  P.NextVoid=FMath::Min(VoidEnergy+VoidGainPerCast,RuneTuning::Resonance_VoidMax);
  if(!FMath::IsFinite(P.Channel) || P.Channel<0 || !FMath::IsFinite(P.NextPractice) || !FMath::IsFinite(P.NextVoid)) return false;
  Out=P; return true;
 }
 return false;
}
void UResonanceComponent::CommitRoomDebitNoNotify(const FRoomPreparedDebit& Prepared)
{
 check(IsInGameThread());
 const int32 I=Prepared.SlotIndex;
 check(I>=0 && I<2 && RoomDebits[I].Id==Prepared.Debit.Id &&
    RoomDebits[I].Epoch==Prepared.Debit.Epoch && CurrentChannel==Prepared.BeforeChannel &&
    Practice==Prepared.BeforePractice && VoidEnergy==Prepared.BeforeVoid);
 // Private prepared token, consumed immediately on the same callback-free GT stack.
 {
  const auto D=RoomDebits[I]; FRoomNotification N; N.Id=D.Id; N.Cost=D.Cost; N.Available=D.Available;
  N.Channel=Prepared.Channel; N.Practice=Prepared.NextPractice; N.Void=Prepared.NextVoid; N.Overload=D.Overload;
  N.Record.Cost=D.Cost; N.Record.Available=D.Available; N.Record.Amount=FMath::Max(0.f,D.Cost-D.Available);
  N.Record.PracticeAtSpend=Prepared.NextPractice;
  CurrentChannel=Prepared.Channel; Practice=Prepared.NextPractice; VoidEnergy=Prepared.NextVoid;
  N.Capacity=ComputeGrowth();
  if(N.Overload) { LastOverload=N.Record; bHasOverloadRecord=true; }
  RoomDebits[I]={}; RoomNotifications[I]=N; return;
 }

}
void UResonanceComponent::CancelRoomSpend(uint64 Id)
{
 for(auto& D:RoomDebits) if(Id && D.Id==Id) { D={}; OnResonanceChanged.Broadcast(); }
}
bool UResonanceComponent::TakeRoomNotification(uint64 Id,FRoomNotification& Out)
{
 for(auto& N:RoomNotifications) if(Id && N.Id==Id) { Out=N; N={}; return true; }
 return false;
}
void UResonanceComponent::EmitRoomNotification(const FRoomNotification& N)
{
 UE_LOG(LogTemp,Warning,TEXT("RESONANCE: SPENT cost=%.3f available=%.3f left=%.3f overload=%d practice=%.3f capacity=%.3f void=%.3f"),
  N.Cost,N.Available,N.Channel,int32(N.Overload),N.Practice,N.Capacity,N.Void);
 if(N.Overload)
 {
  UE_LOG(LogTemp,Warning,TEXT("RESONANCE: OVERLOAD cost=%.3f available=%.3f amount=%.3f practice=%.3f"),N.Cost,N.Available,N.Record.Amount,N.Practice);
  OnOverload.Broadcast(N.Record);
 }
 OnResonanceChanged.Broadcast();
}
void UResonanceComponent::RevokeRoomPayerAuthority()
{
 bRoomPayerActive=false;
 if(RoomPayerEpoch<MAX_uint64) ++RoomPayerEpoch;
 TWeakObjectPtr<URuneCasterComponent> Casters[2];
 for(int32 I=0;I<2;++I) { Casters[I]=RoomDebits[I].Caster; RoomDebits[I]={}; }
 for(auto& N:RoomNotifications) N={};
 for(auto& C:Casters) if(C.IsValid()) C->RevokeRoomCasterAuthority();
}
void UResonanceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
 RevokeRoomPayerAuthority();
 if(GetWorld()) GetWorld()->GetTimerManager().ClearTimer(RecoveryTimerHandle);
 Super::EndPlay(Reason);
}
void UResonanceComponent::OnUnregister()
{
 RevokeRoomPayerAuthority(); Super::OnUnregister();
}
