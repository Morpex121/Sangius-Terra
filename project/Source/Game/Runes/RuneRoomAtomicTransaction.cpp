#include "RuneRoomAtomicTransaction.h"

namespace RuneRoomAtomicTransaction
{
bool FTransaction::Begin(FState& InOutLive)
{
	if (IsActive())
	{
		return false;
	}

	Live = &InOutLive;
	Before = InOutLive;
	Staged = Before;
	Result = EResult::Active;
	return true;
}

bool FTransaction::Stage(const TFunction<void(FState&)>& Mutation,
	const FFailureInjector& InjectFailure)
{
	if (!IsActive() || Mutation == nullptr)
	{
		Result = EResult::Invalid;
		return false;
	}

	// Never expose the live object to a participant callback.  This also makes
	// an injector that fires after Mutation unable to leak a partial update.
	FState CandidateState = Staged;
	Mutation(CandidateState);
	if (InjectFailure && InjectFailure())
	{
		Rollback();
		Result = EResult::InjectedFailure;
		return false;
	}

	Staged = MoveTemp(CandidateState);
	return true;
}

bool FTransaction::Commit(const FValidator& Validate)
{
	if (!IsActive() || Live == nullptr)
	{
		Result = EResult::Invalid;
		return false;
	}

	// Validation is deliberately before the sole live-state write.
	if (Validate && !Validate(Staged))
	{
		Rollback();
		Result = EResult::ValidationFailed;
		return false;
	}

	*Live = Staged;
	Live = nullptr;
	Before = FState();
	Result = EResult::Committed;
	return true;
}

void FTransaction::Rollback()
{
	if (!IsActive())
	{
		return;
	}

	if (Live != nullptr)
	{
		*Live = Before;
	}
	Live = nullptr;
	Staged = Before;
	Result = EResult::RolledBack;
}
}
