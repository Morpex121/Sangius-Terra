// CROSS-SYSTEM-COUPLING-NATIVE-1 — D1 common typed contracts.
// Isolated C++17 DTO/adapters. No UE headers, no production edits, default OFF.
// Baseline: 7abb51be6d543091abc9835c6a63f0f2b225ccae
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace CrossSystemCoupling
{
inline constexpr const char* kSchemaVersion = "cross-system-coupling-native-1.cpp.v1";
inline constexpr int32_t kMaxRunes = 44;

enum class EStatus : uint8_t
{
    Ok = 0,
    InvalidInput,
    NonFinite,
    Overflow,
    UnknownMaterial,
    StaleEpoch,
    StaleGeneration,
    OwnerConflict,
    AlreadyReserved,
    ReservationMissing,
    RollbackInvariant,
    InvalidDt,
    UnknownPolicy,
    NonlinearSuperposition,
    Unsupported,
    BudgetExhausted,
    NotRun
};

inline const char* StatusName(EStatus S)
{
    switch (S)
    {
    case EStatus::Ok: return "Ok";
    case EStatus::InvalidInput: return "InvalidInput";
    case EStatus::NonFinite: return "NonFinite";
    case EStatus::Overflow: return "Overflow";
    case EStatus::UnknownMaterial: return "UnknownMaterial";
    case EStatus::StaleEpoch: return "StaleEpoch";
    case EStatus::StaleGeneration: return "StaleGeneration";
    case EStatus::OwnerConflict: return "OwnerConflict";
    case EStatus::AlreadyReserved: return "AlreadyReserved";
    case EStatus::ReservationMissing: return "ReservationMissing";
    case EStatus::RollbackInvariant: return "RollbackInvariant";
    case EStatus::InvalidDt: return "InvalidDt";
    case EStatus::UnknownPolicy: return "UnknownPolicy";
    case EStatus::NonlinearSuperposition: return "NonlinearSuperposition";
    case EStatus::Unsupported: return "Unsupported";
    case EStatus::BudgetExhausted: return "BudgetExhausted";
    default: return "NotRun";
    }
}

using ObjectId = std::string;   // stable namespaced id, never pointer
using EventId = std::string;
using OwnerId = std::string;

struct FVec3d
{
    double X = 0.0;
    double Y = 0.0;
    double Z = 0.0;
};

inline bool IsFinite(double V)
{
    return std::isfinite(V) != 0;
}

inline bool IsFinite(const FVec3d& V)
{
    return IsFinite(V.X) && IsFinite(V.Y) && IsFinite(V.Z);
}

inline bool CheckFinite(double V, EStatus& Out)
{
    if (!IsFinite(V))
    {
        Out = EStatus::NonFinite;
        return false;
    }
    Out = EStatus::Ok;
    return true;
}

inline double CmToM(double Cm, EStatus& Out)
{
    if (!IsFinite(Cm)) { Out = EStatus::NonFinite; return 0.0; }
    Out = EStatus::Ok;
    return Cm * 0.01;
}

inline double MToCm(double M, EStatus& Out)
{
    if (!IsFinite(M)) { Out = EStatus::NonFinite; return 0.0; }
    Out = EStatus::Ok;
    return M * 100.0;
}

inline bool ValidateDt(double Dt, EStatus& Out)
{
    if (!IsFinite(Dt)) { Out = EStatus::NonFinite; return false; }
    if (Dt <= 0.0 || Dt > 1.0e6) { Out = EStatus::InvalidDt; return false; }
    Out = EStatus::Ok;
    return true;
}

inline double RequireFiniteAfterMul(double A, double B, EStatus& Out)
{
    if (!IsFinite(A) || !IsFinite(B)) { Out = EStatus::NonFinite; return 0.0; }
    const double R = A * B;
    if (!IsFinite(R)) { Out = EStatus::Overflow; return 0.0; }
    Out = EStatus::Ok;
    return R;
}

struct FIdGeneration
{
    ObjectId Id;
    uint64_t Generation = 0;
    uint64_t Epoch = 0;
    uint32_t Schema = 1;
};

inline bool IsValidId(const ObjectId& Id)
{
    return !Id.empty() && Id.find('\0') == std::string::npos;
}

// Canonical ordering: ids sorted ascending, stable across platforms.
inline bool CanonicalLess(const FIdGeneration& A, const FIdGeneration& B)
{
    if (A.Id != B.Id) return A.Id < B.Id;
    if (A.Generation != B.Generation) return A.Generation < B.Generation;
    return A.Epoch < B.Epoch;
}

struct FMaterialProps
{
    ObjectId MaterialId;
    double DensityKgM3 = 0.0;
    double CpJKgK = 0.0;
};

// Single lookup table authority remains the project catalog; this DTO only
// carries a resolved row. Unknown material fails closed.
struct FMaterialResolver
{
    static bool Lookup(const ObjectId& MaterialId, FMaterialProps& Out)
    {
        if (MaterialId == "water")
        {
            Out = {MaterialId, 1000.0, 4182.0};
            return true;
        }
        return false;
    }
};

// FNV-1a 64 utility used only for deterministic test/fixture digests; ledger
// cryptographic durability belongs to WMS/journal layer, not this DTO.
inline uint64_t Fnv1a64(const std::string& Text)
{
    uint64_t H = 1469598103934665603ULL;
    for (unsigned char C : Text)
    {
        H ^= static_cast<uint64_t>(C);
        H *= 1099511628211ULL;
    }
    return H;
}

} // namespace CrossSystemCoupling
