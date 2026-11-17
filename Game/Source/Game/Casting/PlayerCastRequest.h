#pragma once

#include "CastRequest.h"

class FPlayerCastRequest final : public FCastRequest
{
public:
    FPlayerCastRequest(AActor* Player, const FRuneChain& Chain, ETargetMode Mode,
        const FVector& TargetPoint = FVector::ZeroVector, float EnergyCost = 0.0f)
        : FCastRequest(Player, Mode, Chain, EnergyCost, TargetPoint)
    {
    }

    // Цепочка валидна: от 1 до 5 рун включительно
    bool IsValid() const { return RuneChain.Runes.Num() >= 1 && RuneChain.Runes.Num() <= 5; }
    bool IsPlayerCast() const override { return true; }
};

using PlayerCastRequest = FPlayerCastRequest;
