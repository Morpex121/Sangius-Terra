#include "CastRequest.h"

FCastRequest::FCastRequest(AActor* InCaster, ETargetMode InTargetMode, const FRuneChain& InRuneChain,
    float InEnergyCost, const FDateTime& InTimestamp, FVector InTargetPoint, AActor* InTargetActor)
    : Caster(InCaster), TargetMode(InTargetMode), RuneChain(InRuneChain),
      EnergyCost(FMath::Max(0.0f, InEnergyCost)), Timestamp(InTimestamp), CastId(FGuid::NewGuid()),
      TargetPoint(InTargetPoint), TargetActor(InTargetActor)
{
}

FCastRequest::FCastRequest(AActor* InCaster, ETargetMode InTargetMode, const FRuneChain& InRuneChain,
    float InEnergyCost, FVector InTargetPoint, AActor* InTargetActor)
    : FCastRequest(InCaster, InTargetMode, InRuneChain, InEnergyCost, FDateTime::UtcNow(), InTargetPoint, InTargetActor)
{
}
