#pragma once

#include "CoreMinimal.h"
#include "CastRequest.h"

struct GAME_API FTargetResolutionResult
{
	bool bSuccess = false;
	FHitResult HitResult;
	AActor* TargetActor = nullptr;
	FVector TargetLocation = FVector::ZeroVector;
};

class GAME_API FTargetResolution
{
public:
	static bool ResolveTarget(const FCastRequest& Request, FTargetResolutionResult& OutResult,
		float MaxDistance = 10000.0f, ECollisionChannel TraceChannel = ECC_Visibility);
	static bool ResolveTarget(const FCastRequest* Request, FTargetResolutionResult& OutResult,
		float MaxDistance = 10000.0f, ECollisionChannel TraceChannel = ECC_Visibility);
};
using FTargetResolver = FTargetResolution;
