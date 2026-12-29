#pragma once
// ELECTROMAGNETIC-MATTER-INTERACTION-RD-1: standalone C++17 candidate module.
// Source-only candidate; NOT integrated into the UE module, BUILD=NOT_RUN.
// Explicit inputs, validation before mutation, finite checks, bounded iteration.

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

namespace EmRd1
{
    constexpr double kEps0 = 8.8541878128e-12;   // F/m (SI)
    constexpr double kMu0 = 1.25663706212e-6;    // H/m (SI)
    constexpr double kC0 = 299792458.0;          // m/s
    constexpr double kPi = 3.14159265358979323846;

    enum class EStatus : std::uint8_t
    {
        Ok = 0,
        InvalidArgument,
        NonFinite,
        InvalidDt,
        InvalidSigma,
        InvalidPermittivity,
        InvalidBoundary,
        SingularGraph,
        NotConverged,
        Duplicate,
        StaleGeneration,
        UnitMismatch,
        Overflow
    };

    inline const char* StatusName(EStatus S)
    {
        switch (S)
        {
        case EStatus::Ok: return "OK";
        case EStatus::InvalidArgument: return "INVALID_ARGUMENT";
        case EStatus::NonFinite: return "NONFINITE";
        case EStatus::InvalidDt: return "INVALID_DT";
        case EStatus::InvalidSigma: return "INVALID_SIGMA";
        case EStatus::InvalidPermittivity: return "INVALID_PERMITTIVITY";
        case EStatus::InvalidBoundary: return "INVALID_BOUNDARY";
        case EStatus::SingularGraph: return "SINGULAR_GRAPH";
        case EStatus::NotConverged: return "NOT_CONVERGED";
        case EStatus::Duplicate: return "DUPLICATE";
        case EStatus::StaleGeneration: return "STALE_GENERATION";
        case EStatus::UnitMismatch: return "UNIT_MISMATCH";
        case EStatus::Overflow: return "OVERFLOW";
        }
        return "UNKNOWN";
    }

    inline bool Finite(double V)
    {
        return std::isfinite(V) != 0;
    }

    inline bool Finite3(const double V[3])
    {
        return Finite(V[0]) && Finite(V[1]) && Finite(V[2]);
    }

    inline bool CheckDt(double Dt)
    {
        return Finite(Dt) && Dt > 0.0;
    }

    inline bool CheckSigma(double Sigma)
    {
        return Finite(Sigma) && Sigma >= 0.0;
    }

    inline bool CheckPermittivity(double Eps)
    {
        return Finite(Eps) && Eps > 0.0;
    }

    // Stable event identity: (source id, source generation, simulation step).
    struct FEventKey
    {
        std::uint64_t SourceId = 0;
        std::uint32_t Generation = 0;
        std::uint32_t Step = 0;

        bool operator==(const FEventKey& O) const
        {
            return SourceId == O.SourceId && Generation == O.Generation && Step == O.Step;
        }
        bool operator<(const FEventKey& O) const
        {
            if (SourceId != O.SourceId) return SourceId < O.SourceId;
            if (Generation != O.Generation) return Generation < O.Generation;
            return Step < O.Step;
        }
    };

    struct FStatus
    {
        EStatus Code = EStatus::Ok;
        std::string Detail;
        bool Ok() const { return Code == EStatus::Ok; }
        static FStatus OkStatus() { return FStatus{}; }
        static FStatus Fail(EStatus InCode, const char* InDetail = "")
        {
            FStatus R;
            R.Code = InCode;
            R.Detail = InDetail;
            return R;
        }
    };

    // UE boundary: cm -> m (divide by 100), m^2 -> cm^2 (multiply by 1e4).
    inline bool CmToM(double Cm, double& OutM)
    {
        if (!Finite(Cm)) return false;
        OutM = Cm * 0.01;
        return Finite(OutM);
    }
    inline bool MToCm(double M, double& OutCm)
    {
        if (!Finite(M)) return false;
        OutCm = M * 100.0;
        return Finite(OutCm);
    }
    inline bool JouleToUeEnergy(double J, double& OutUe)
    {
        if (!Finite(J)) return false;
        OutUe = J * 1.0e4;
        return Finite(OutUe);
    }
}
