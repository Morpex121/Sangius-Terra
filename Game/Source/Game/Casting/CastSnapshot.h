#pragma once

#include "CoreMinimal.h"
#include "CastRequest.h"
#include "TargetResolution.h"

/** Captures cast state and permits one idempotent energy payment. */
class GAME_API FCastSnapshot
{
public:
	FCastSnapshot(const FCastRequest& InRequest, const FTargetResolutionResult& InTarget);
	FCastSnapshot(const FCastRequest& InRequest, AActor* InTargetActor);

	static FCastSnapshot Snapshot(const FCastRequest& InRequest, const FTargetResolutionResult& InTarget)
	{
		return FCastSnapshot(InRequest, InTarget);
	}
	static FCastSnapshot Snapshot(const FCastRequest& InRequest, AActor* InTargetActor = nullptr)
	{
		return FCastSnapshot(InRequest, InTargetActor);
	}

	AActor* GetCaster() const { return Caster; }
	uint32 GetRuneId() const { return RuneId; }
	ETargetMode GetTargetMode() const { return TargetMode; }
	AActor* GetTargetActor() const { return TargetActor; }
	const FVector& GetTargetLocation() const { return TargetLocation; }
	const FGuid& GetCastId() const { return CastId; }
	float GetRemainingEnergy() const { return RemainingEnergy; }
	bool IsPaymentProcessed() const { return bPaymentProcessed; }
	bool IsPaid() const { return bPaymentProcessed; }
	bool Pay(float Amount);
	bool CanExecute(float AvailableEnergy) const;

private:
	AActor* const Caster;
	const uint32 RuneId;
	const ETargetMode TargetMode;
	const FGuid CastId;
	const FDateTime Timestamp;
	AActor* const TargetActor;
	const FVector TargetLocation;
	const float AmountToPay;
	float RemainingEnergy;
	bool bPaymentProcessed;
};
