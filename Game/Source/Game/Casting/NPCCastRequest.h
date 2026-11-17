#pragma once
#include "CastRequest.h"

// Вспомогательная функция — создать цепочку из одной руны
inline FRuneChain MakeSingleRuneChain(ERuneId Id, float Magnitude)
{
    FRuneChain Chain;
    Chain.Runes.Add(FRune{Id, Magnitude, FVector::ZeroVector});
    return Chain;
}

class GAME_API FNPCCastRequest : public FCastRequest
{
public:
    // Authored паттерн — одна основная руна, без LLM
    FNPCCastRequest(AActor* NPC, ERuneId PrimaryRune, float Magnitude, ETargetMode Mode)
        : FCastRequest(NPC, Mode, MakeSingleRuneChain(PrimaryRune, Magnitude), 0.0f)
    {
    }

    // Обратная совместимость с legacy uint32 RuneId
    FNPCCastRequest(AActor* NPC, ETargetMode Mode, uint32 LegacyRuneId, float EnergyCost)
        : FCastRequest(NPC, Mode,
            MakeSingleRuneChain(static_cast<ERuneId>(LegacyRuneId), 1.0f),
            EnergyCost)
    {
    }

    virtual bool IsNPCCast() const override { return true; }
};
