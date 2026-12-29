#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

// SMS local structural kernels (SI units: m, kg, s, N, Pa, J, K).
// Research/native source candidate only. No production caller, no global state,
// no Chaos/WMS/SPF/AM ownership. UE boundary conversion belongs to PhysicalUnits.
namespace SmsNative
{
    constexpr double SmsPi = 3.14159265358979323846;
    constexpr double SmsSqrt3 = 1.73205080756887729353;

    struct FVec2
    {
        double X = 0.0;
        double Y = 0.0;
        FVec2() = default;
        FVec2(double InX, double InY) : X(InX), Y(InY) {}
        FVec2 operator+(const FVec2& O) const { return FVec2(X + O.X, Y + O.Y); }
        FVec2 operator-(const FVec2& O) const { return FVec2(X - O.X, Y - O.Y); }
        FVec2 operator*(double S) const { return FVec2(X * S, Y * S); }
        FVec2& operator+=(const FVec2& O) { X += O.X; Y += O.Y; return *this; }
        FVec2& operator-=(const FVec2& O) { X -= O.X; Y -= O.Y; return *this; }
    };

    inline double SmsDot(const FVec2& A, const FVec2& B) { return A.X * B.X + A.Y * B.Y; }
    inline double SmsCross(const FVec2& A, const FVec2& B) { return A.X * B.Y - A.Y * B.X; }
    inline double SmsNorm(const FVec2& A) { return std::sqrt(A.X * A.X + A.Y * A.Y); }
    inline bool SmsFinite(double V) { return std::isfinite(V); }
    inline bool SmsFinite(const FVec2& V) { return SmsFinite(V.X) && SmsFinite(V.Y); }

    struct FSmsMat3
    {
        double M[3][3] = {{0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}};
    };

    inline void SmsMat3Vec(const FSmsMat3& A, const std::array<double, 3>& X, std::array<double, 3>& Y)
    {
        for (int R = 0; R < 3; ++R)
        {
            Y[R] = A.M[R][0] * X[0] + A.M[R][1] * X[1] + A.M[R][2] * X[2];
        }
    }

    struct FSmsMaterial
    {
        double E_Pa = 30.0e9;
        double Nu = 1.0 / 3.0;
        double Rho_Kgm3 = 2500.0;
        double Alpha_1perK = 0.0;
        double Gc_Jm2 = 300.0e3;
        double Sigma0_Pa = 30.0e6;
        double Thickness_m = 1.0;
        double ReferenceTemperature_K = 293.15;
    };

    struct FSmsNode
    {
        std::uint64_t StableId = 0;
        FVec2 X;
        FVec2 V;
        double MassKg = 0.0;
        double Temperature_K = 293.15;
        bool bSupportFixed = false;
        bool bActive = true;
    };

    struct FSmsBond
    {
        std::uint64_t StableId = 0;
        std::int32_t NodeA = -1;
        std::int32_t NodeB = -1;
        double L0_m = 0.0;
        double LPlastic_m = 0.0;
        double K_Nm = 0.0;
        double Damping_Ns_m = 0.0;
        double BreakStrain = 0.0;
        double YieldStrain = 0.0;
        double OrientationRad = 0.0;
        double ThermalStrainEnabled = 0.0;
        bool bActive = true;
        bool bHasBreak = false;
        bool bHasYield = false;
    };

    struct FSmsStructuralProblem
    {
        FSmsMaterial Material;
        std::vector<FSmsNode> Nodes;
        std::vector<FSmsBond> Bonds;
        std::vector<std::int32_t> SupportNodes;
        std::vector<double> NodeDeltaT_K;
        std::uint64_t Revision = 0;
    };

    // Explicit energy ledger. Physical dissipation and numerical residual are never mixed.
    struct FSmsLedger
    {
        double W_ext_J = 0.0;
        double K_J = 0.0;
        double U_el_J = 0.0;
        double E_plast_J = 0.0;
        double E_frac_J = 0.0;
        double E_damp_J = 0.0;
        double E_contact_J = 0.0;
        double E_thermal_J = 0.0; // stored/released thermoelastic work, explicit sign
        double E_num_J = 0.0;     // numerical residual (return-mapping/integrator), separate

        double SumPhysical() const
        {
            return K_J + U_el_J + E_plast_J + E_frac_J + E_damp_J + E_contact_J + E_thermal_J;
        }
    };

    enum class ESmsStatus : std::uint8_t
    {
        Ok = 0,
        RejectedInvalidInput,
        RejectedNonFinite,
        RejectedUnsupported,
        SolverFailed,
        ZeroTangent,
        LimitReached,
        NotReached,
        Blocked,
        ExperimentalUnverified,
        Fail,
        Pass,
        Measured
    };

    inline const char* SmsStatusName(ESmsStatus S)
    {
        switch (S)
        {
        case ESmsStatus::Ok: return "OK";
        case ESmsStatus::RejectedInvalidInput: return "REJECTED_INVALID_INPUT";
        case ESmsStatus::RejectedNonFinite: return "REJECTED_NON_FINITE";
        case ESmsStatus::RejectedUnsupported: return "REJECTED_UNSUPPORTED";
        case ESmsStatus::SolverFailed: return "SOLVER_FAILED";
        case ESmsStatus::ZeroTangent: return "ZERO_TANGENT";
        case ESmsStatus::LimitReached: return "LIMIT_REACHED";
        case ESmsStatus::NotReached: return "NOT_REACHED";
        case ESmsStatus::Blocked: return "BLOCKED";
        case ESmsStatus::ExperimentalUnverified: return "EXPERIMENTAL_UNVERIFIED";
        case ESmsStatus::Fail: return "FAIL";
        case ESmsStatus::Pass: return "PASS";
        case ESmsStatus::Measured: return "MEASURED";
        }
        return "UNKNOWN";
    }

    enum class ESmsModelKind : std::uint8_t
    {
        NodeBeam = 0,
        QuasiStaticLattice,
        FemCrackBand,
        BondPeridynamics,
        StateBasedPeridynamics,
        VoxelConnectivity
    };

    struct FSmsModelCapability
    {
        ESmsModelKind Kind = ESmsModelKind::NodeBeam;
        bool bElasticVerified = false;
        bool bContinuumElastic = false;
        bool bPoissonRatioFixedOneThird = false;
        bool bBondFractureCandidate = false;
        bool bRuntimeAllowed = false; // no production runtime claim in source-only task
        bool bExperimentalUnverified = false;
        const char* Note = "";
    };

    inline FSmsModelCapability SmsGetModelCapability(ESmsModelKind Kind)
    {
        FSmsModelCapability C;
        C.Kind = Kind;
        C.bRuntimeAllowed = false;
        switch (Kind)
        {
        case ESmsModelKind::NodeBeam:
            C.bElasticVerified = true; C.bContinuumElastic = false;
            C.bPoissonRatioFixedOneThird = true; C.bBondFractureCandidate = true;
            C.bExperimentalUnverified = true; C.Note = "axial network; nu fixed 1/3; dynamic fracture research"; break;
        case ESmsModelKind::QuasiStaticLattice:
            C.bElasticVerified = true; C.bContinuumElastic = false;
            C.bPoissonRatioFixedOneThird = true; C.bBondFractureCandidate = true;
            C.bExperimentalUnverified = true; C.Note = "axial network; nu fixed 1/3; E3 mechanism FAIL preserved"; break;
        case ESmsModelKind::FemCrackBand:
            C.bElasticVerified = true; C.bContinuumElastic = true;
            C.bBondFractureCandidate = true; C.bExperimentalUnverified = true;
            C.Note = "Q4 plane stress elastic verified; V1 local damage E3 FAIL preserved"; break;
        case ESmsModelKind::BondPeridynamics:
            C.bElasticVerified = true; C.bContinuumElastic = true;
            C.bPoissonRatioFixedOneThird = true; C.bBondFractureCandidate = true;
            C.bExperimentalUnverified = true; C.Note = "bond-based PD; nu fixed 1/3"; break;
        case ESmsModelKind::StateBasedPeridynamics:
            C.bElasticVerified = true; C.bContinuumElastic = true;
            C.bExperimentalUnverified = true; C.Note = "affine patch FAIL 14.7% preserved (HIGH-05)"; break;
        case ESmsModelKind::VoxelConnectivity:
            C.bContinuumElastic = false; C.bExperimentalUnverified = false;
            C.Note = "topology only; NOT_APPLICABLE_CONTINUUM"; break;
        }
        return C;
    }

    struct FSmsModelSelection
    {
        bool bAccepted = false;
        ESmsModelKind Selected = ESmsModelKind::NodeBeam;
        std::string Reason;
    };

    // Common solver-selection boundary. No universality claim; fracture candidates are
    // never selected for runtime here (bRuntimeAllowed is false in source-only mode).
    inline FSmsModelSelection SmsSelectModel(ESmsModelKind Requested, bool bRequireContinuum,
        bool bRequireArbitraryPoisson, bool bRequireFracture)
    {
        FSmsModelSelection Out;
        Out.Selected = Requested;
        const FSmsModelCapability C = SmsGetModelCapability(Requested);
        if (Requested == ESmsModelKind::VoxelConnectivity)
        {
            Out.Reason = "voxel connectivity is not a continuum solver";
            return Out;
        }
        if (bRequireContinuum && !C.bContinuumElastic)
        {
            Out.Reason = "requested model is not continuum elastic";
            return Out;
        }
        if (bRequireArbitraryPoisson && C.bPoissonRatioFixedOneThird)
        {
            Out.Reason = "model fixes Poisson ratio to 1/3";
            return Out;
        }
        if (bRequireFracture && C.bExperimentalUnverified)
        {
            Out.Reason = "fracture candidate is EXPERIMENTAL_UNVERIFIED/BLOCKED for runtime";
            return Out;
        }
        if (!C.bRuntimeAllowed)
        {
            Out.bAccepted = true;
            Out.Reason = "elastic/test-only selection accepted; runtime activation disabled";
            return Out;
        }
        Out.bAccepted = true;
        Out.Reason = "accepted";
        return Out;
    }

    // Explicit structural input validation; reject before mutating state.
    inline bool SmsValidateProblem(const FSmsStructuralProblem& P, std::string& OutReason)
    {
        if (!SmsFinite(P.Material.E_Pa) || P.Material.E_Pa <= 0.0 ||
            !SmsFinite(P.Material.Nu) || P.Material.Nu <= -1.0 || P.Material.Nu >= 0.5 ||
            !SmsFinite(P.Material.Rho_Kgm3) || P.Material.Rho_Kgm3 <= 0.0 ||
            !SmsFinite(P.Material.Thickness_m) || P.Material.Thickness_m <= 0.0 ||
            !SmsFinite(P.Material.Gc_Jm2) || P.Material.Gc_Jm2 < 0.0 ||
            !SmsFinite(P.Material.Sigma0_Pa) || P.Material.Sigma0_Pa < 0.0)
        {
            OutReason = "material properties finite/range check failed"; return false;
        }
        if (!P.NodeDeltaT_K.empty() && P.NodeDeltaT_K.size() != P.Nodes.size())
        {
            OutReason = "NodeDeltaT_K size mismatch"; return false;
        }
        const std::size_t N = P.Nodes.size();
        if (N == 0)
        {
            OutReason = "empty node set"; return false;
        }
        for (std::size_t I = 0; I < N; ++I)
        {
            const FSmsNode& Nd = P.Nodes[I];
            if (!SmsFinite(Nd.X) || !SmsFinite(Nd.V) || !SmsFinite(Nd.MassKg) ||
                !SmsFinite(Nd.Temperature_K))
            {
                OutReason = "non-finite node field"; return false;
            }
            if (Nd.MassKg <= 0.0 || Nd.Temperature_K <= 0.0)
            {
                OutReason = "node mass/temperature range check failed"; return false;
            }
            if (Nd.StableId == 0)
            {
                OutReason = "node StableId must be non-zero"; return false;
            }
            for (std::size_t J = 0; J < I; ++J)
            {
                if (P.Nodes[J].StableId == Nd.StableId)
                {
                    OutReason = "duplicate node StableId"; return false;
                }
            }
        }
        for (std::size_t I = 0; I < P.Bonds.size(); ++I)
        {
            const FSmsBond& B = P.Bonds[I];
            if (B.StableId == 0)
            {
                OutReason = "bond StableId must be non-zero"; return false;
            }
            if (B.NodeA < 0 || B.NodeB < 0 ||
                static_cast<std::size_t>(B.NodeA) >= N || static_cast<std::size_t>(B.NodeB) >= N ||
                B.NodeA == B.NodeB)
            {
                OutReason = "bond node index invalid"; return false;
            }
            if (!SmsFinite(B.L0_m) || B.L0_m <= 0.0 || !SmsFinite(B.K_Nm) || B.K_Nm <= 0.0 ||
                !SmsFinite(B.Damping_Ns_m) || B.Damping_Ns_m < 0.0 ||
                !SmsFinite(B.OrientationRad) || !SmsFinite(B.BreakStrain) || !SmsFinite(B.YieldStrain))
            {
                OutReason = "bond geometry/stiffness/range check failed"; return false;
            }
            if (B.bHasBreak && B.BreakStrain <= 0.0)
            {
                OutReason = "break strain must be positive"; return false;
            }
            for (std::size_t J = 0; J < I; ++J)
            {
                if (P.Bonds[J].StableId == B.StableId)
                {
                    OutReason = "duplicate bond StableId"; return false;
                }
            }
        }
        for (std::int32_t S : P.SupportNodes)
        {
            if (S < 0 || static_cast<std::size_t>(S) >= N)
            {
                OutReason = "support node index invalid"; return false;
            }
        }
        return true;
    }
}
