#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"

/** Thread safe one hour replay window for cast UUIDs. */
class GAME_API FReplayProtection
{
public:
	static FGuid GenerateCastId();
	static bool RegisterCast(const FGuid& CastId);
	static bool IsValidCast(const FGuid& CastId);
	static FString GetRejectionReason(const FGuid& CastId);
	static FString GetLastRejectionReason();
	static void CleanupOldEntries();
	static void ClearAllCasts();
	static int32 GetTrackedCastCount();

private:
	static bool IsWithinReplayWindow(const FDateTime& Now, const FDateTime& SeenAt);
	static void SetDuplicateRejection(const FGuid& CastId);

	static FCriticalSection Mutex;
	static TMap<FGuid, FDateTime> Registry;
	static FString LastRejection;
	static constexpr int64 WindowTicks = ETimespan::TicksPerHour;
};
