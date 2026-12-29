// MATTER-INTERACTION-NATIVE-1: local pure-math kernel types (namespace MatterNative).
// Source-only candidate: not called by any production subsystem/timer. SI units at
// this boundary (m, m^3, kg, s, K, J, W, mol, Pa). No UObject, no exceptions, no std.
#pragma once

#include "CoreMinimal.h"
#include "HAL/UnrealMemory.h"

namespace MatterNative
{
inline constexpr double MatterNativePi = 3.141592653589793238462643383279502884;
inline constexpr uint64 MatterNativeFnvOffset = 14695981039346656037ULL;
inline constexpr uint64 MatterNativeFnvPrime = 1099511628211ULL;

enum class EMatterRefusal : uint8
{
    None = 0,
    InvalidArgument,
    NonFiniteInput,
    NegativeInput,
    NegativeMass,
    NegativeEnthalpy,
    NegativeTemperature,
    InvalidTarget,
    InvalidVolume,
    StaleEvent,
    DuplicateEvent,
    InvalidThermalGraph,
    InvalidCapacity,
    InvalidMaterial,
    QueueFull,
    OutOfOrder,
    Unsupported
};

inline const TCHAR* MatterNativeRefusalName(EMatterRefusal Code)
{
    switch (Code)
    {
    case EMatterRefusal::None: return TEXT("NONE");
    case EMatterRefusal::InvalidArgument: return TEXT("INVALID_ARGUMENT");
    case EMatterRefusal::NonFiniteInput: return TEXT("NONFINITE_INPUT");
    case EMatterRefusal::NegativeInput: return TEXT("NEGATIVE_INPUT");
    case EMatterRefusal::NegativeMass: return TEXT("NEGATIVE_MASS");
    case EMatterRefusal::NegativeEnthalpy: return TEXT("NEGATIVE_ENTHALPY");
    case EMatterRefusal::NegativeTemperature: return TEXT("NEGATIVE_TEMPERATURE");
    case EMatterRefusal::InvalidTarget: return TEXT("INVALID_TARGET");
    case EMatterRefusal::InvalidVolume: return TEXT("INVALID_GAS_VOLUME");
    case EMatterRefusal::StaleEvent: return TEXT("STALE_EVENT");
    case EMatterRefusal::DuplicateEvent: return TEXT("DUPLICATE_EVENT");
    case EMatterRefusal::InvalidThermalGraph: return TEXT("INVALID_THERMAL_GRAPH");
    case EMatterRefusal::InvalidCapacity: return TEXT("INVALID_CAPACITY");
    case EMatterRefusal::InvalidMaterial: return TEXT("INVALID_MATERIAL");
    case EMatterRefusal::QueueFull: return TEXT("QUEUE_FULL");
    case EMatterRefusal::OutOfOrder: return TEXT("OUT_OF_ORDER");
    case EMatterRefusal::Unsupported: return TEXT("UNSUPPORTED");
    default: return TEXT("UNKNOWN");
    }
}

struct FMatterResult
{
    EMatterRefusal Code = EMatterRefusal::None;
    FString Detail;

    bool IsOk() const { return Code == EMatterRefusal::None; }

    static FMatterResult Ok()
    {
        return FMatterResult();
    }

    static FMatterResult Refuse(EMatterRefusal InCode, const TCHAR* InDetail = TEXT(""))
    {
        FMatterResult Out;
        Out.Code = InCode;
        Out.Detail = InDetail;
        return Out;
    }
};

inline bool MatterNativeFinite(double Value)
{
    return FMath::IsFinite(Value);
}

inline double MatterNativeNormalizeZero(double Value)
{
    return Value == 0.0 ? 0.0 : Value;
}

inline double MatterNativeRelError(double Got, double Expected)
{
    return FMath::Abs(Got - Expected) / FMath::Max(FMath::Abs(Expected), 1e-30);
}

// Positive-value ceiling without relying on a float overload; caller bounds the range.
inline int32 MatterNativeCeilToInt(double Value)
{
    if (Value <= 0.0)
    {
        return 0;
    }
    const int64 Truncated = static_cast<int64>(Value);
    return static_cast<int32>(static_cast<double>(Truncated) < Value ? Truncated + 1 : Truncated);
}

// One named scalar amount (species moles, element atoms, etc.). Ordered TArray is
// used everywhere instead of map iteration so ordering is explicit and stable.
struct FMatterNamedAmount
{
    FName Name;
    double Amount = 0.0;
};

inline FMatterNamedAmount MatterNativeNamedAmount(FName InName, double InAmount)
{
    FMatterNamedAmount Out;
    Out.Name = InName;
    Out.Amount = InAmount;
    return Out;
}

inline double* MatterNativeFindAmount(TArray<FMatterNamedAmount>& Items, FName Name)
{
    for (FMatterNamedAmount& Item : Items)
    {
        if (Item.Name == Name)
        {
            return &Item.Amount;
        }
    }
    return nullptr;
}

inline const double* MatterNativeFindAmount(const TArray<FMatterNamedAmount>& Items, FName Name)
{
    for (const FMatterNamedAmount& Item : Items)
    {
        if (Item.Name == Name)
        {
            return &Item.Amount;
        }
    }
    return nullptr;
}

inline double MatterNativeGetAmount(const TArray<FMatterNamedAmount>& Items, FName Name)
{
    const double* Found = MatterNativeFindAmount(Items, Name);
    return Found ? *Found : 0.0;
}

inline void MatterNativeSetAmount(TArray<FMatterNamedAmount>& Items, FName Name, double Amount)
{
    if (double* Found = MatterNativeFindAmount(Items, Name))
    {
        *Found = Amount;
        return;
    }
    Items.Add(MatterNativeNamedAmount(Name, Amount));
}

// Deterministic state hash: FNV-1a over IEEE-754 double bits in a fixed field order
// supplied by the caller. Zero is normalized to +0.0; callers reject non-finite
// inputs before hashing (hash itself hashes whatever bits, never used as validator).
struct FMatterStateHash
{
    uint64 Value = MatterNativeFnvOffset;

    void MixUInt64(uint64 InValue)
    {
        for (int32 ByteIndex = 0; ByteIndex < 8; ++ByteIndex)
        {
            const uint8 Byte = static_cast<uint8>((InValue >> (ByteIndex * 8)) & 0xFFULL);
            Value ^= static_cast<uint64>(Byte);
            Value *= MatterNativeFnvPrime;
        }
    }

    void MixDouble(double InValue)
    {
        const double Normalized = MatterNativeNormalizeZero(InValue);
        uint64 Bits = 0;
        FMemory::Memcpy(&Bits, &Normalized, sizeof(double));
        MixUInt64(Bits);
    }

    void MixInt64(int64 InValue)
    {
        MixUInt64(static_cast<uint64>(InValue));
    }

    void MixBool(bool bInValue)
    {
        MixUInt64(bInValue ? 1ULL : 0ULL);
    }

    uint64 Finish() const { return Value; }
};

// Test-only mutation hook, default None. Production callers must leave it None;
// automation tests exercise actual mutant paths and prove their predicates fail.
enum class EMatterMutantMode : uint8
{
    None = 0,
    NegativeMassAccept,
    StaleEventApply,
    DoubleHeat,
    PhaseWithoutLatent,
    ReactionWithoutElements,
    CoarseDropRemainder,
    OrderInplace,
    ActiveDropBoundary
};
} // namespace MatterNative
