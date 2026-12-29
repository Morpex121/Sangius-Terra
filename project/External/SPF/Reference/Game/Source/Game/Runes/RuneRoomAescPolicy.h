#pragma once

#include "CoreMinimal.h"

namespace RuneRoomAescPolicy
{
constexpr uint32 Version = 1;
constexpr int64 DefaultMembershipLimit = 128ll * 1024 * 1024;
constexpr int64 HardMembershipLimit = 256ll * 1024 * 1024;
constexpr int64 DefaultAggregateLimit = 512ll * 1024 * 1024;
constexpr int64 HardAggregateLimit = 1024ll * 1024 * 1024;

struct FPolicy
{
    uint32 VersionValue = Version;
    int64 MembershipLimit = DefaultMembershipLimit;
    int64 AggregateLimit = DefaultAggregateLimit;

    static FPolicy Defaults() { return {}; }
};

struct FValidatedPolicy
{
    uint32 VersionValue = Version;
    int64 MembershipLimit = DefaultMembershipLimit;
    int64 AggregateLimit = DefaultAggregateLimit;

    bool operator==(const FValidatedPolicy& Other) const
    {
        return VersionValue == Other.VersionValue && MembershipLimit == Other.MembershipLimit &&
            AggregateLimit == Other.AggregateLimit;
    }
};

inline bool Validate(const FPolicy& Candidate, FValidatedPolicy& Out)
{
    if (Candidate.VersionValue != Version || Candidate.MembershipLimit <= 0 ||
        Candidate.MembershipLimit > HardMembershipLimit || Candidate.AggregateLimit <= 0 ||
        Candidate.AggregateLimit > HardAggregateLimit)
    {
        return false;
    }
    Out.VersionValue = Candidate.VersionValue;
    Out.MembershipLimit = Candidate.MembershipLimit;
    Out.AggregateLimit = Candidate.AggregateLimit;
    return true;
}

inline FPolicy AsPolicy(const FValidatedPolicy& Validated)
{
    FPolicy Result;
    Result.VersionValue = Validated.VersionValue;
    Result.MembershipLimit = Validated.MembershipLimit;
    Result.AggregateLimit = Validated.AggregateLimit;
    return Result;
}

inline bool ValidateMembershipRequest(int64 Requested, const FValidatedPolicy& Policy)
{
    return Requested > 0 && Requested <= Policy.MembershipLimit && Requested <= HardMembershipLimit;
}

/** Checked addition used before every bounded aggregate charge or counter increment. */
inline bool TryCharge(int64 Current, int64 Amount, int64 Limit, int64& Out)
{
    if (Current < 0 || Amount < 0 || Limit <= 0 || Current > Limit || Amount > Limit - Current)
    {
        return false;
    }
    Out = Current + Amount;
    return true;
}
}
