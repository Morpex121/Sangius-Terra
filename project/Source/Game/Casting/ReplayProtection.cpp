#include "ReplayProtection.h"

#include "HAL/CriticalSection.h"
#include "Misc/ScopeLock.h"

FCriticalSection FReplayProtection::Mutex;
TMap<FGuid, FDateTime> FReplayProtection::Registry;
FString FReplayProtection::LastRejection;

FGuid FReplayProtection::GenerateCastId()
{
	return FGuid::NewGuid();
}

bool FReplayProtection::IsWithinReplayWindow(const FDateTime& Now, const FDateTime& SeenAt)
{
	return (Now - SeenAt).GetTicks() >= 0 && (Now - SeenAt).GetTicks() < WindowTicks;
}

void FReplayProtection::SetDuplicateRejection(const FGuid& CastId)
{
	LastRejection = FString::Printf(TEXT("Duplicate cast_id rejected within one hour: %s"), *CastId.ToString());
}

bool FReplayProtection::RegisterCast(const FGuid& CastId)
{
	FScopeLock Lock(&Mutex);
	const FDateTime Now = FDateTime::UtcNow();
	if (!CastId.IsValid())
	{
		LastRejection = TEXT("Invalid cast_id rejected");
		return false;
	}
	if (const FDateTime* SeenAt = Registry.Find(CastId))
	{
		if (IsWithinReplayWindow(Now, *SeenAt))
		{
			SetDuplicateRejection(CastId);
			return false;
		}
	}
	// Casting in the live world is continuous. Age out expired IDs under the same lock.
	if (Registry.Num() >= 256 && Registry.Num() % 256 == 0)
	{
		for (auto It = Registry.CreateIterator(); It; ++It)
			if ((Now - It.Value()).GetTicks() >= WindowTicks) It.RemoveCurrent();
	}
	Registry.Add(CastId, Now);
	LastRejection.Reset();
	return true;
}

bool FReplayProtection::IsValidCast(const FGuid& CastId)
{
	FScopeLock Lock(&Mutex);
	if (!CastId.IsValid())
	{
		LastRejection = TEXT("Invalid cast_id rejected");
		return false;
	}
	if (const FDateTime* SeenAt = Registry.Find(CastId))
	{
		if (IsWithinReplayWindow(FDateTime::UtcNow(), *SeenAt))
		{
			SetDuplicateRejection(CastId);
			return false;
		}
	}
	return true;
}

FString FReplayProtection::GetRejectionReason(const FGuid& CastId)
{
	FScopeLock Lock(&Mutex);
	return LastRejection.Contains(CastId.ToString()) ? LastRejection : FString();
}

FString FReplayProtection::GetLastRejectionReason()
{
	FScopeLock Lock(&Mutex);
	return LastRejection;
}

void FReplayProtection::CleanupOldEntries()
{
	FScopeLock Lock(&Mutex);
	const FDateTime Now = FDateTime::UtcNow();
	for (auto It = Registry.CreateIterator(); It; ++It)
	{
		if (!IsWithinReplayWindow(Now, It.Value()))
		{
			It.RemoveCurrent();
		}
	}
}

void FReplayProtection::ClearAllCasts()
{
	FScopeLock Lock(&Mutex);
	Registry.Empty();
	LastRejection.Reset();
}

int32 FReplayProtection::GetTrackedCastCount()
{
	FScopeLock Lock(&Mutex);
	return Registry.Num();
}
