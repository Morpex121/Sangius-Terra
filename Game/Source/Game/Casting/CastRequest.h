#pragma once

#ifdef P5_STANDALONE
#include "P5StandaloneUEStubs.h"
#else
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#endif
#include "../Runes/RuneTypes.h"

enum class ETargetMode : uint8
{
    SELF,
    DIRECTION,
    POINT,
    ACTOR
};

class FCastRequest
{
public:
    FCastRequest(AActor* InCaster, ETargetMode InTargetMode, const FRuneChain& InRuneChain,
        float InEnergyCost, const FDateTime& InTimestamp = FDateTime::UtcNow(),
        FVector InTargetPoint = FVector::ZeroVector, AActor* InTargetActor = nullptr);
    FCastRequest(AActor* InCaster, ETargetMode InTargetMode, const FRuneChain& InRuneChain,
        float InEnergyCost, FVector InTargetPoint, AActor* InTargetActor = nullptr);
    virtual ~FCastRequest() = default;

    AActor* GetCaster() const { return Caster; }
    ETargetMode GetTargetMode() const { return TargetMode; }
    const FRuneChain& GetRuneChain() const { return RuneChain; }
    uint32 GetRuneId() const { return RuneChain.Runes.Num() == 0 ? 0u : static_cast<uint32>(RuneChain.Runes[0].Id); }
    float GetEnergyCost() const { return EnergyCost; }
    const FDateTime& GetTimestamp() const { return Timestamp; }
    const FGuid& GetCastId() const { return CastId; }
    const FVector& GetTargetPoint() const { return TargetPoint; }
    AActor* GetTargetActor() const { return TargetActor; }

    virtual bool IsPlayerCast() const { return false; }
    virtual bool IsNPCCast() const { return false; }

protected:
    AActor* const Caster;
    const ETargetMode TargetMode;
    const FRuneChain RuneChain;
    const float EnergyCost;
    const FDateTime Timestamp;
    const FGuid CastId;
    const FVector TargetPoint;
    AActor* const TargetActor;
};

using CastRequest = FCastRequest;
