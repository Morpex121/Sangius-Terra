#pragma once

#include "CoreMinimal.h"
#include "RunePhysicsRoomSI.h"
#include "RuneRoomRigidBody.h"

/**
 * Value-only transaction boundary for a rune room operation.
 *
 * The room adapter owns the mapping from its private participants to FState.  A
 * transaction never calls a room, UObject, ledger, source, or renderer API;
 * it snapshots FState, mutates a private candidate, validates that candidate,
 * and publishes it in one value assignment only after validation succeeds.
 */
namespace RuneRoomAtomicTransaction
{
struct FThermalState
{
	double TemperatureK = 293.15;
	double HeatCapacityJPerK = 0.0;
	double PendingHeatJ = 0.0;
};

struct FChargeState
{
	double GameplayCharge = 0.0;
	double ReservedCharge = 0.0;
	double PendingDelta = 0.0;
};

/** Source checkpoint plus the fields needed to reject stale publication. */
struct FSourceStatus
{
	uint64 Generation = 0;
	uint8 State = 0;
	uint8 Failure = 0;
	bool bValid = false;
};

/** Render/source publication checkpoint; publication is represented as data. */
struct FVisualPublicationState
{
	uint64 Revision = 0;
	uint64 TransactionId = 0;
	uint8 State = 0;
	bool bVisible = false;
};

/** Explicit snapshot of every participant owned by this transaction boundary. */
struct FState
{
	RuneRoomRigidBody::FBody Rigid;
	FThermalState Thermal;
	FChargeState Charge;
	FRuneRoomLedger Ledger;
	FSourceStatus Source;
	FVisualPublicationState Visual;
};

using FValidator = TFunction<bool(const FState&)>;
using FFailureInjector = TFunction<bool()>;

enum class EResult : uint8
{
	None,
	Active,
	Committed,
	RolledBack,
	Invalid,
	ValidationFailed,
	InjectedFailure
};

class GAME_API FTransaction
{
public:
	/** Captures all participants. InOutLive is not changed by Begin or Stage. */
	bool Begin(FState& InOutLive);

	/** Applies Mutation to a private candidate. Failure always restores the snapshot. */
	bool Stage(const TFunction<void(FState&)>& Mutation,
		const FFailureInjector& InjectFailure = {});

	/** Validates the private candidate, then publishes it; validation runs first. */
	bool Commit(const FValidator& Validate = {});

	/** Restores the captured snapshot and ends the transaction. */
	void Rollback();

	bool IsActive() const { return Result == EResult::Active; }
	EResult GetResult() const { return Result; }
	const FState& Candidate() const { return Staged; }

private:
	FState* Live = nullptr;
	FState Before;
	FState Staged;
	EResult Result = EResult::None;
};
}
