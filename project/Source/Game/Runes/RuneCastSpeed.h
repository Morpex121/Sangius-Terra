#pragma once

#include "CoreMinimal.h"
#include "World/WorldRulesData.h"
#include "RuneCastSpeed.generated.h"

/**
 * How a rune chain is delivered. The speed is not a player choice: it is resolved
 * from the chain length against the resonance limits (see FRuneCastLimits).
 *
 *  Impulse - instant, no animation, 2-3 runes, almost no Void
 *  Cast    - short animation, up to CastMaxChain runes, rune burn on failure
 *  Ritual  - long, out of combat or vulnerable, up to RitualMaxChain, resonance to zero
 */
UENUM(BlueprintType)
enum class ECastSpeed : uint8
{
    /** Not castable: chain longer than any limit the current resonance allows. */
    None    UMETA(DisplayName = "None"),
    Impulse UMETA(DisplayName = "Impulse"),
    Cast    UMETA(DisplayName = "Cast"),
    Ritual  UMETA(DisplayName = "Ritual")
};

/**
 * Chain length limits derived from current resonance throughput.
 *
 * Canon thresholds (docs/CANON.md section 7):
 *   R <  100 : Impulse 3, Cast unavailable
 *   R  100-199: Impulse 4, Cast 5
 *   R  200-399: Impulse 5, Cast 10, Ritual 15, chain menu unlocked
 *   R  400+  : Impulse 6, Cast 12, Ritual 15
 *
 * A zero CastMaxChain means cast is not available at all, which is not an error.
 */
USTRUCT(BlueprintType)
struct GAME_API FRuneCastLimits
{
    GENERATED_BODY()

    /** Longest chain an impulse can carry. */
    UPROPERTY(BlueprintReadOnly, Category = "Cast")
    int32 ImpulseMaxChain = 3;

    /** Longest chain a cast can carry. Zero means cast is locked. */
    UPROPERTY(BlueprintReadOnly, Category = "Cast")
    int32 CastMaxChain = 0;

    /** Longest chain a ritual can carry. Zero means ritual is locked. */
    UPROPERTY(BlueprintReadOnly, Category = "Cast")
    int32 RitualMaxChain = 0;

    /** True when rituals are unlocked at this resonance. */
    UPROPERTY(BlueprintReadOnly, Category = "Cast")
    bool bRitualUnlocked = false;

    /** True when the 5x3 chain builder menu is available. */
    UPROPERTY(BlueprintReadOnly, Category = "Cast")
    bool bChainMenuUnlocked = false;

    /** Absolute ceiling for a chain, whatever the speed. */
    UPROPERTY(BlueprintReadOnly, Category = "Cast")
    int32 AbsoluteMaxChain = 15;

    /** Longest chain that can be accepted at all right now. */
    int32 GetMaxChain() const
    {
        return FMath::Max3(ImpulseMaxChain, CastMaxChain, RitualMaxChain);
    }
};

/**
 * Void cost and side effects of a cast at a given speed.
 * Speed is safe, scale is dangerous: impulses add almost no Void, rituals zero it.
 */
USTRUCT(BlueprintType)
struct GAME_API FCastCost
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Cast")
    ECastSpeed Speed = ECastSpeed::Impulse;

    /** Void added per rune in the chain. */
    UPROPERTY(BlueprintReadOnly, Category = "Cast")
    float VoidPerRune = 0.01f;

    /** True when the whole resonance should be zeroed after the cast. */
    UPROPERTY(BlueprintReadOnly, Category = "Cast")
    bool bZeroesResonance = false;

    /** True when a failed cast can inflict a rune burn. */
    UPROPERTY(BlueprintReadOnly, Category = "Cast")
    bool bCanCauseRuneBurn = false;
};

namespace RuneCastSpeed
{
    /** Thresholds and Void prices live in UWorldRulesData (single home). */
    constexpr float CastUnlockResonance    = WorldRules::CastUnlockResonance;
    constexpr float RitualUnlockResonance  = WorldRules::RitualUnlockResonance;
    constexpr float LongChainResonance     = WorldRules::LongChainResonance;

    /** Impulse Void cost per rune. */
    constexpr float ImpulseVoidPerRune = WorldRules::ImpulseVoidPerRune;
    /** Cast Void cost per rune. */
    constexpr float CastVoidPerRune    = WorldRules::CastVoidPerRune;
    /** Ritual Void cost per rune. */
    constexpr float RitualVoidPerRune  = WorldRules::RitualVoidPerRune;

    /** Resolve limits from current resonance throughput. */
    inline FRuneCastLimits MakeLimits(float Resonance)
    {
        FRuneCastLimits L;
        if (Resonance < CastUnlockResonance)
        {
            L.ImpulseMaxChain = 3;
            L.CastMaxChain = 0;
            L.RitualMaxChain = 0;
            L.bRitualUnlocked = false;
            L.bChainMenuUnlocked = false;
        }
        else if (Resonance < RitualUnlockResonance)
        {
            L.ImpulseMaxChain = 4;
            L.CastMaxChain = 5;
            L.RitualMaxChain = 0;
            L.bRitualUnlocked = false;
            L.bChainMenuUnlocked = false;
        }
        else if (Resonance < LongChainResonance)
        {
            L.ImpulseMaxChain = 5;
            L.CastMaxChain = 10;
            L.RitualMaxChain = 15;
            L.bRitualUnlocked = true;
            L.bChainMenuUnlocked = true;
        }
        else
        {
            L.ImpulseMaxChain = 6;
            L.CastMaxChain = 12;
            L.RitualMaxChain = 15;
            L.bRitualUnlocked = true;
            L.bChainMenuUnlocked = true;
        }
        return L;
    }

    /**
     * Resolve the speed for a chain of the given length.
     * Rules: an impulse is chosen when the chain fits inside ImpulseMaxChain, because
     * shorter chains are always faster. Cast and ritual only when the chain is longer.
     */
    inline ECastSpeed ResolveSpeed(int32 ChainLength, const FRuneCastLimits& Limits)
    {
        if (ChainLength <= 0)
        {
            return ECastSpeed::None;
        }
        if (ChainLength > Limits.GetMaxChain())
        {
            return ECastSpeed::None;
        }
        if (ChainLength <= Limits.ImpulseMaxChain)
        {
            return ECastSpeed::Impulse;
        }
        if (Limits.CastMaxChain > 0 && ChainLength <= Limits.CastMaxChain)
        {
            return ECastSpeed::Cast;
        }
        if (Limits.bRitualUnlocked && ChainLength <= Limits.RitualMaxChain)
        {
            return ECastSpeed::Ritual;
        }
        return ECastSpeed::None;
    }

    /** Explicit ritual request (owner decision 22.11): honoured only when ritual is
     *  unlocked and the chain fits RitualMaxChain; otherwise table-based auto speed. */
    inline ECastSpeed ResolveSpeedWithRequest(int32 ChainLength, const FRuneCastLimits& Limits, bool bRequestRitual)
    {
        if (bRequestRitual && Limits.bRitualUnlocked && ChainLength > 0 && ChainLength <= Limits.RitualMaxChain)
        {
            return ECastSpeed::Ritual;
        }
        return ResolveSpeed(ChainLength, Limits);
    }

    /** Cost table for a resolved speed. */
    inline FCastCost MakeCost(ECastSpeed Speed)
    {
        FCastCost C;
        C.Speed = Speed;
        switch (Speed)
        {
        case ECastSpeed::Impulse:
            C.VoidPerRune = ImpulseVoidPerRune;
            break;
        case ECastSpeed::Cast:
            C.VoidPerRune = CastVoidPerRune;
            C.bCanCauseRuneBurn = true;
            break;
        case ECastSpeed::Ritual:
            C.VoidPerRune = RitualVoidPerRune;
            C.bZeroesResonance = true;
            C.bCanCauseRuneBurn = true;
            break;
        default:
            C.VoidPerRune = 0.f;
            break;
        }
        return C;
    }
}
