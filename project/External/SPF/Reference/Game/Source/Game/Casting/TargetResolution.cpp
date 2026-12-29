#include "TargetResolution.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
	bool Trace(AActor* Caster, const FVector& Start, const FVector& End, FHitResult& OutHit,
		ECollisionChannel Channel)
	{
		UWorld* World = IsValid(Caster) ? Caster->GetWorld() : nullptr;
		if (!World)
		{
			return false;
		}
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CastTargetResolution), true);
		Params.AddIgnoredActor(Caster);
		return World->LineTraceSingleByChannel(OutHit, Start, End, Channel, Params);
	}
}

bool FTargetResolution::ResolveTarget(const FCastRequest& Request, FTargetResolutionResult& OutResult,
	float MaxDistance, ECollisionChannel TraceChannel)
{
	OutResult = FTargetResolutionResult();
	AActor* Caster = Request.GetCaster();
	if (!IsValid(Caster) || !FMath::IsFinite(MaxDistance) || MaxDistance <= 0.0f)
	{
		return false;
	}
	const FVector Origin = Caster->GetActorLocation();
	switch (Request.GetTargetMode())
	{
	case ETargetMode::SELF:
		OutResult.bSuccess = true;
		OutResult.TargetActor = Caster;
		OutResult.TargetLocation = Origin;
		OutResult.HitResult.HitObjectHandle = FActorInstanceHandle(Caster);
		OutResult.HitResult.Location = Origin;
		OutResult.HitResult.ImpactPoint = Origin;
		return true;
	case ETargetMode::DIRECTION:
		if (!Trace(Caster, Origin, Origin + Caster->GetActorForwardVector() * MaxDistance,
			OutResult.HitResult, TraceChannel)) return false;
		OutResult.bSuccess = true;
		OutResult.TargetActor = OutResult.HitResult.GetActor();
		OutResult.TargetLocation = OutResult.HitResult.ImpactPoint;
		return true;
	case ETargetMode::POINT:
		OutResult.bSuccess = true;
		OutResult.TargetLocation = Request.GetTargetPoint();
		OutResult.HitResult.Location = OutResult.TargetLocation;
		OutResult.HitResult.ImpactPoint = OutResult.TargetLocation;
		return true;
	case ETargetMode::ACTOR:
		if (!IsValid(Request.GetTargetActor())) return false;
		OutResult.bSuccess = true;
		OutResult.TargetActor = Request.GetTargetActor();
		OutResult.TargetLocation = OutResult.TargetActor->GetActorLocation();
		OutResult.HitResult.HitObjectHandle = FActorInstanceHandle(OutResult.TargetActor);
		OutResult.HitResult.Location = OutResult.TargetLocation;
		OutResult.HitResult.ImpactPoint = OutResult.TargetLocation;
		return true;
	default:
		return false;
	}
}

bool FTargetResolution::ResolveTarget(const FCastRequest* Request, FTargetResolutionResult& OutResult,
	float MaxDistance, ECollisionChannel TraceChannel)
{
	return Request && ResolveTarget(*Request, OutResult, MaxDistance, TraceChannel);
}
