// SPACETIME_FIELDS_CORE.h — source-only candidate (GATE G).
// NOT compiled: BUILD=NOT_RUN, TEST_EXECUTION_CPP=NOT_RUN.
// Independent module, explicit inputs, status/error, bounded iteration, validation
// before mutation, finite checks, epoch/generation, transaction plan/commit/rollback.
// Does NOT create a second authoritative solver and does NOT modify runtime code.
// Units: SI (m, s, kg, J/kg, s^-2). Softening eps is numeric, never a physical radius.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace StSpacetimeFields
{
    struct FVec3
    {
        double X = 0.0, Y = 0.0, Z = 0.0;
        FVec3() = default;
        FVec3(double InX, double InY, double InZ) : X(InX), Y(InY), Z(InZ) {}
        FVec3 operator+=(const FVec3& O) { X += O.X; Y += O.Y; Z += O.Z; return *this; }
        FVec3 operator-=(const FVec3& O) { X -= O.X; Y -= O.Y; Z -= O.Z; return *this; }
    };
    inline FVec3 operator+(FVec3 A, const FVec3& B) { return A += B; }
    inline FVec3 operator-(FVec3 A, const FVec3& B) { return A -= B; }
    inline FVec3 operator*(const FVec3& A, double S) { return FVec3(A.X * S, A.Y * S, A.Z * S); }
    inline double Dot(const FVec3& A, const FVec3& B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
    inline double Length(const FVec3& A) { return std::sqrt(Dot(A, A)); }
    inline FVec3 Cross(const FVec3& A, const FVec3& B)
    {
        return FVec3(A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X);
    }

    struct FMat3
    {
        double M[3][3] = {{1,0,0},{0,1,0},{0,0,1}};
        static FMat3 Identity() { return FMat3(); }
    };
    FMat3 Mul(const FMat3& A, const FMat3& B);
    FVec3 Mul(const FMat3& A, const FVec3& V);
    FMat3 Transpose(const FMat3& A);
    double Determinant(const FMat3& A);

    enum class EStatus : uint8_t { Ok = 0, InvalidInput, NonFinite, Degenerate, StaleGeneration, OutOfOrder, Exhausted };

    struct FFieldSample
    {
        double PotentialJPerKg = 0.0;
        FVec3 AccelerationMPerS2;
        FMat3 TidalTensorPerS2;
        bool bValid = false;
        EStatus Status = EStatus::InvalidInput;
    };

    struct FFieldPrimitive
    {
        enum class EKind : uint8_t { Uniform, SoftenedPoint };
        EKind Kind = EKind::Uniform;
        FVec3 AccelerationMPerS2;     // Uniform
        FVec3 CenterM;                // SoftenedPoint
        double MuM3PerS2 = 0.0;       // SoftenedPoint
        double SofteningM = 0.0;      // SoftenedPoint, must be > 0
    };

    // Superposition of analytic primitives: potential, acceleration, tidal tensor
    // T_ij = d a_i / d x_j = -mu [ delta_ij s^-3/2 - 3 x_i x_j s^-5/2 ].
    FFieldSample EvaluateField(const std::vector<FFieldPrimitive>& Primitives, const FVec3& X);

    // Bounded kick-drift-kick velocity Verlet. Returns EStatus::InvalidInput for dt <= 0
    // or non-finite state; leaves outputs untouched on rejection.
    EStatus VerletStep(const std::function<FVec3(const FVec3&)>& AccelFn,
                       FVec3& InOutX, FVec3& InOutV, double Dt);

    // ----- clock domains (FICTIONAL_LAW_CLOCK_RATE_MAP) -----
    struct FClockDomain
    {
        std::string DomainId;
        double Rate = 1.0;       // d(tau)/d(T), >= 0; 0 = frozen
        double Tau = 0.0;
        uint64_t Generation = 0;
    };
    struct FClockEvent
    {
        uint64_t Id = 0;
        std::string DomainId;
        double TargetTau = 0.0;
        bool bFired = false;
    };
    struct FFiredEvent
    {
        double T = 0.0;
        std::string DomainId;
        uint64_t Id = 0;
    };
    class FClockScheduler
    {
    public:
        EStatus AddDomain(const FClockDomain& Domain);
        EStatus SetRate(const std::string& DomainId, double Rate);
        EStatus ScheduleEvent(const std::string& DomainId, double TargetTau, uint64_t& OutId);
        // Advance global T by Dt: local tau += Rate * Dt analytically (rate constant per
        // step); fires due events in deterministic order (T, DomainId, Id); r=0 domain
        // never advances and never fires. Atomic: state is validated before mutation.
        EStatus Advance(double Dt);
        double GetGlobalT() const { return GlobalT; }
        const std::vector<FClockDomain>& GetDomains() const { return Domains; }
        const std::vector<FFiredEvent>& GetFired() const { return Fired; }
    private:
        double GlobalT = 0.0;
        uint64_t NextEventId = 1;
        std::vector<FClockDomain> Domains;
        std::vector<FClockEvent> Events;
        std::vector<FFiredEvent> Fired;
    };

    // ----- rigid portal (FICTIONAL_LAW_PORTAL) -----
    struct FPortalTransform
    {
        FMat3 R;
        FVec3 T;
        FVec3 FrameVelA;
        FVec3 FrameVelB;
        // Validates orthogonality and det(R)=+1, finite T/V. Rejection leaves *this unchanged.
        EStatus Init(const FMat3& InR, const FVec3& InT, const FVec3& InVA, const FVec3& InVB);
        FVec3 MapPosition(const FVec3& X) const;
        FVec3 InversePosition(const FVec3& XPrime) const;
        FVec3 MapVelocity(const FVec3& V) const;
        FVec3 InverseVelocity(const FVec3& VPrime) const;
        // Work done by the portal source on a body of MassKg crossing with velocity V.
        double KineticDeltaJ(const FVec3& V, double MassKg) const;
    };

    // ----- non-isometric affine chart (NOT gravity) -----
    struct FAffineChart
    {
        FMat3 A;
        FVec3 B;
        double DeterminantValue = 0.0;
        EStatus Init(const FMat3& InA, const FVec3& InB);
        double VolumeScale() const { return std::fabs(DeterminantValue); }
        FVec3 MapPosition(const FVec3& X) const { return Mul(A, X) + B; }
        FVec3 MapGradient(const FVec3& G) const; // A^-T g
        bool Invert(const FVec3& XPrime, FVec3& OutX) const;
    };

    // ----- topology transaction (FICTIONAL_LAW_TOPOLOGY_TRANSACTION) -----
    struct FRegionState
    {
        std::string RegionId;
        double MassKg = 0.0;
    };
    struct FTopologyOp
    {
        enum class EKind : uint8_t { Cut, Connect, Transfer };
        EKind Kind = EKind::Cut;
        std::string A, B;
        double MassKg = 0.0;
    };
    class FTopologyGraph
    {
    public:
        void Init(const std::vector<FRegionState>& InRegions,
                  const std::vector<std::pair<std::string, std::string>>& InEdges);
        // All-or-nothing: validates every op and generation, works on a copy, commits
        // only when all succeed; bumps generation. Stale generation -> EStatus::StaleGeneration.
        EStatus ApplyTransaction(const std::vector<FTopologyOp>& Ops, uint64_t ExpectedGeneration);
        uint64_t GetGeneration() const { return Generation; }
        const std::vector<FRegionState>& GetRegions() const { return Regions; }
        const std::vector<std::pair<std::string, std::string>>& GetEdges() const { return Edges; }
    private:
        std::vector<FRegionState> Regions;
        std::vector<std::pair<std::string, std::string>> Edges;
        uint64_t Generation = 1;
    };

    // ----- exactly-once deposit ledger -----
    class FDepositLedger
    {
    public:
        bool Deposit(uint64_t EventId, double AmountJ);
        size_t GetDoubleDeposits() const { return Deposited.size() - SeenIds.size(); }
    private:
        std::vector<uint64_t> Deposited;
        std::vector<uint64_t> SeenIds;
    };

    // ----- extreme-field capture proxy: transfers mass/energy to reservoir -----
    struct FReservoir
    {
        double MassKg = 0.0;
        double EnergyJ = 0.0;
        uint64_t CapturedCount = 0;
    };
    // Atomic: writes OutReservoir only when both inputs are finite and MassKg >= 0.
    EStatus CaptureToReservoir(double MassKg, double EnergyJ,
                               const FReservoir& InReservoir, FReservoir& OutReservoir);
}
