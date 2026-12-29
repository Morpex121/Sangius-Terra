#include "CastSnapshot.h"

#include "GameFramework/Actor.h"

FCastSnapshot::FCastSnapshot(const FCastRequest& InRequest, const FTargetResolutionResult& InTarget)
	: Caster(InRequest.GetCaster())
	, RuneId(InRequest.GetRuneId())
	, TargetMode(InRequest.GetTargetMode())
	, CastId(InRequest.GetCastId())
	, Timestamp(InRequest.GetTimestamp())
	, TargetActor(InTarget.TargetActor)
	, TargetLocation(InTarget.TargetLocation)
	, AmountToPay(FMath::Max(0.0f, InRequest.GetEnergyCost()))
	, RemainingEnergy(0.0f)
	, bPaymentProcessed(false)
{
}

FCastSnapshot::FCastSnapshot(const FCastRequest& InRequest, AActor* InTargetActor)
	: Caster(InRequest.GetCaster())
	, RuneId(InRequest.GetRuneId())
	, TargetMode(InRequest.GetTargetMode())
	, CastId(InRequest.GetCastId())
	, Timestamp(InRequest.GetTimestamp())
	, TargetActor(InTargetActor)
	, TargetLocation(IsValid(InTargetActor) ? InTargetActor->GetActorLocation() : FVector::ZeroVector)
	, AmountToPay(FMath::Max(0.0f, InRequest.GetEnergyCost()))
	, RemainingEnergy(0.0f)
	, bPaymentProcessed(false)
{
}

bool FCastSnapshot::Pay(float Amount)
{
	if (bPaymentProcessed)
	{
		return true;
	}
	if (!FMath::IsFinite(Amount) || Amount < AmountToPay)
	{
		return false;
	}
	RemainingEnergy = Amount - AmountToPay;
	bPaymentProcessed = true;
	return true;
}

bool FCastSnapshot::CanExecute(float AvailableEnergy) const
{
	return !bPaymentProcessed && FMath::IsFinite(AvailableEnergy) && AvailableEnergy >= AmountToPay;
}
