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

	// R1 SEMANTIC FIX (documented behavior, NOT a change): the stored
	// channel starts at 0 on BeginPlay (CurrentChannel's declared default).
	// The first second of the looping recovery timer below raises it toward
	// the grown capacity, so a fresh component can only overload-cast in
	// its first moments. This is intentional: capacity is grown by practice,
	// never granted up front.
	// BALANCE #16: 1 s looping recovery timer; each fire recovers one
	// second worth and logs RESONANCE: RECOVERED (TESTPLAN section 4).
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(RecoveryTimerHandle, this,
			&UResonanceComponent::OnRecoveryTimer, 1.0f, /*bLoop=*/true);
	}
}

float UResonanceComponent::ComputeGrowth() const
{
	// CANONICAL #3/#9: Base * (1 + Practice)^0.7, no upper bound.
	return BaseCapacity * FMath::Pow(1.f + Practice,
		RuneTuning::Resonance_GrowthExponent);
}

float UResonanceComponent::GetAvailableChannel() const
{
	// CANONICAL #8: Dragon Blood temporarily adds +50% to available
	// throughput (it is a multiplier on availability, not stored channel).
	return FreeChannel() * (bDragonBloodActive
		? RuneTuning::Resonance_DragonBloodMultiplier
		: 1.f);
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
}

void UResonanceComponent::ZeroChannel()
{
	// Ritual aftermath: the caster has nothing left to push until recovery.
	CurrentChannel = 0.f;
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

	// Cost contract: URuneMatrix::CalculateCost (sum of M^1.2, 0 when the
	// chain is invalid - already validated above, so > 0 here).
	FRuneChain AsChain;
	AsChain.Runes = Chain;
	const float Cost = URuneMatrix::CalculateCost(AsChain);
	const float Available = GetAvailableChannel();
	const float Multiplier = bDragonBloodActive
		? RuneTuning::Resonance_DragonBloodMultiplier
		: 1.f;

	// BALANCE #12: practice grows on every valid spend, overload included.
	Practice += PracticePerCast;

	// Mechanic 2 (void price): every valid spend accumulates void energy
	// on the caster. Flat per cast - the magnitude-proportional price is
	// already paid through Cost = sum(M^1.2); overload adds a surcharge.
	const float VoidGain = VoidGainPerCast
		+ (Cost > Available + KINDA_SMALL_NUMBER ? VoidOverloadSurcharge : 0.f);
	VoidEnergy = FMath::Min(VoidEnergy + VoidGain, RuneTuning::Resonance_VoidMax);

	if (Cost <= Available + KINDA_SMALL_NUMBER)
	{
		// Spend within throughput: channel = (Available - Cost) / Multiplier
		// (== CurrentChannel - Cost/Multiplier), floored at 0.
		CurrentChannel = HeldRoomRaw()+FMath::Max(0.f, (Available - Cost) / Multiplier);

		UE_LOG(LogTemp, Warning,
			TEXT("RESONANCE: SPENT cost=%.3f available=%.3f left=%.3f overload=%d practice=%.3f capacity=%.3f void=%.3f"),
			Cost, Available, CurrentChannel, 0, Practice, ComputeGrowth(), VoidEnergy);
		return true;
	}

	// CANONICAL #6 / BALANCE #17: overload is ALLOWED - no hard block.
	// Channel goes to 0 (never negative); the overspend is recorded.
	const float Amount = Cost - Available;
	CurrentChannel = HeldRoomRaw();

	FResonanceOverloadRecord Record;
	Record.Cost = Cost;
	Record.Available = Available;
	Record.Amount = Amount;
	Record.PracticeAtSpend = Practice;
	LastOverload = Record;
	bHasOverloadRecord = true;

	UE_LOG(LogTemp, Warning,
		TEXT("RESONANCE: SPENT cost=%.3f available=%.3f left=%.3f overload=%d practice=%.3f capacity=%.3f void=%.3f"),
		Cost, Available, CurrentChannel, 1, Practice, ComputeGrowth(), VoidEnergy);
	UE_LOG(LogTemp, Warning,
		TEXT("RESONANCE: OVERLOAD cost=%.3f available=%.3f amount=%.3f practice=%.3f"),
		Cost, Available, Amount, Practice);

	// Risk effects of overload (damage / rune plague / mutation) are
	// TODO/UNIMPLEMENTED: no design formulas exist yet, so nothing is
	// applied here beyond the accounting above.
	OnOverload.Broadcast(Record);
	return true;
}

void UResonanceComponent::Recover(float DeltaSeconds)
{
	if (DeltaSeconds <= 0.f)
	{
		return;
	}
	// BALANCE #15: recovery ceiling = grown capacity (x1.5 while DB).
	// This is a ceiling for RECOVERY only, never a cap on spending, and
	// recovery never reduces channel already above the ceiling (e.g. left
	// over after Dragon Blood expires).
	const float Multiplier = bDragonBloodActive
		? RuneTuning::Resonance_DragonBloodMultiplier
		: 1.f;
	const float Capacity = ComputeGrowth() * Multiplier;
	if (CurrentChannel < Capacity)
	{
		CurrentChannel = FMath::Min(
			CurrentChannel + RecoveryPerSecond * DeltaSeconds, Capacity);
	}

	// Mechanic 2 (void price): proportional decay with time constant
	// VoidDecayTau, applied to whatever time slice Recover receives. Split
	// calls compose exactly: exp(-dt1/tau) * exp(-dt2/tau) == exp(-(dt1+dt2)/tau).
	if (VoidEnergy > 0.f && VoidDecayTau > 0.f)
	{
		VoidEnergy *= FMath::Exp(-DeltaSeconds / VoidDecayTau);
	}
}

void UResonanceComponent::SetDragonBloodActive(bool bActive)
{
	bDragonBloodActive = bActive;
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
  D.HeldRaw=FMath::Min(FreeChannel(),Cost/Multiplier);
  D.Overload=Cost>Available+KINDA_SMALL_NUMBER; RoomDebits[I]=D; return D.Id;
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
  P.Channel=CurrentChannel-D.HeldRaw;
  P.NextPractice=Practice+PracticePerCast;
  P.NextVoid=FMath::Min(VoidEnergy+VoidGainPerCast+(D.Overload?VoidOverloadSurcharge:0.f),RuneTuning::Resonance_VoidMax);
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
 for(auto& D:RoomDebits) if(Id && D.Id==Id) D={};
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
