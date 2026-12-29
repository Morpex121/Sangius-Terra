// SPACETIME_FIELDS_CORE.cpp — source-only candidate (GATE G). NOT compiled.
#include "SPACETIME_FIELDS_CORE.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace StSpacetimeFields
{
    namespace
    {
        bool IsFinite(double V) { return std::isfinite(V); }
        bool IsFinite(const FVec3& V) { return IsFinite(V.X) && IsFinite(V.Y) && IsFinite(V.Z); }
        bool IsFinite(const FMat3& M)
        {
            for (int I = 0; I < 3; ++I) for (int J = 0; J < 3; ++J)
                if (!IsFinite(M.M[I][J])) return false;
            return true;
        }
    }

    FMat3 Mul(const FMat3& A, const FMat3& B)
    {
        FMat3 C;
        for (int I = 0; I < 3; ++I)
            for (int J = 0; J < 3; ++J)
            {
                double S = 0.0;
                for (int K = 0; K < 3; ++K) S += A.M[I][K] * B.M[K][J];
                C.M[I][J] = S;
            }
        return C;
    }

    FVec3 Mul(const FMat3& A, const FVec3& V)
    {
        return FVec3(A.M[0][0] * V.X + A.M[0][1] * V.Y + A.M[0][2] * V.Z,
                     A.M[1][0] * V.X + A.M[1][1] * V.Y + A.M[1][2] * V.Z,
                     A.M[2][0] * V.X + A.M[2][1] * V.Y + A.M[2][2] * V.Z);
    }

    FMat3 Transpose(const FMat3& A)
    {
        FMat3 T;
        for (int I = 0; I < 3; ++I) for (int J = 0; J < 3; ++J) T.M[I][J] = A.M[J][I];
        return T;
    }

    double Determinant(const FMat3& A)
    {
        return A.M[0][0] * (A.M[1][1] * A.M[2][2] - A.M[1][2] * A.M[2][1])
             - A.M[0][1] * (A.M[1][0] * A.M[2][2] - A.M[1][2] * A.M[2][0])
             + A.M[0][2] * (A.M[1][0] * A.M[2][1] - A.M[1][1] * A.M[2][0]);
    }

    FFieldSample EvaluateField(const std::vector<FFieldPrimitive>& Primitives, const FVec3& X)
    {
        FFieldSample Out;
        if (!IsFinite(X)) { Out.Status = EStatus::NonFinite; return Out; }
        double Phi = 0.0;
        FVec3 Acc;
        FMat3 T; // zero-init
        for (int I = 0; I < 3; ++I) for (int J = 0; J < 3; ++J) T.M[I][J] = 0.0;
        for (const FFieldPrimitive& P : Primitives)
        {
            if (P.Kind == FFieldPrimitive::EKind::Uniform)
            {
                if (!IsFinite(P.AccelerationMPerS2)) { Out.Status = EStatus::NonFinite; return Out; }
                Acc += P.AccelerationMPerS2;
            }
            else
            {
                if (!IsFinite(P.CenterM) || !IsFinite(P.MuM3PerS2) || !IsFinite(P.SofteningM)
                    || P.MuM3PerS2 < 0.0 || P.SofteningM <= 0.0)
                {
                    Out.Status = EStatus::InvalidInput;
                    return Out;
                }
                const FVec3 R = X - P.CenterM;
                const double S = Dot(R, R) + P.SofteningM * P.SofteningM;
                const double InvSqrt = 1.0 / std::sqrt(S);
                const double InvS15 = InvSqrt / S;
                const double InvS25 = InvS15 / S;
                Phi += -P.MuM3PerS2 * InvSqrt;
                Acc += R * (-P.MuM3PerS2 * InvS15);
                for (int I = 0; I < 3; ++I)
                    for (int J = 0; J < 3; ++J)
                    {
                        const double Delta = (I == J) ? 1.0 : 0.0;
                        const double R1 = (I == 0) ? R.X : (I == 1) ? R.Y : R.Z;
                        const double R2 = (J == 0) ? R.X : (J == 1) ? R.Y : R.Z;
                        T.M[I][J] += -P.MuM3PerS2 * (Delta * InvS15 - 3.0 * R1 * R2 * InvS25);
                    }
            }
        }
        if (!IsFinite(Phi) || !IsFinite(Acc) || !IsFinite(T)) { Out.Status = EStatus::NonFinite; return Out; }
        Out.PotentialJPerKg = Phi;
        Out.AccelerationMPerS2 = Acc;
        Out.TidalTensorPerS2 = T;
        Out.bValid = true;
        Out.Status = EStatus::Ok;
        return Out;
    }

    EStatus VerletStep(const std::function<FVec3(const FVec3&)>& AccelFn,
                       FVec3& InOutX, FVec3& InOutV, double Dt)
    {
        if (!IsFinite(Dt) || Dt <= 0.0 || !AccelFn) return EStatus::InvalidInput;
        if (!IsFinite(InOutX) || !IsFinite(InOutV)) return EStatus::NonFinite;
        const FVec3 A0 = AccelFn(InOutX);
        if (!IsFinite(A0)) return EStatus::NonFinite;
        const FVec3 VHalf = InOutV + A0 * (0.5 * Dt);
        const FVec3 X1 = InOutX + VHalf * Dt;
        const FVec3 A1 = AccelFn(X1);
        if (!IsFinite(A1)) return EStatus::NonFinite;
        const FVec3 V1 = VHalf + A1 * (0.5 * Dt);
        if (!IsFinite(X1) || !IsFinite(V1)) return EStatus::NonFinite;
        InOutX = X1;
        InOutV = V1;
        return EStatus::Ok;
    }

    EStatus FClockScheduler::AddDomain(const FClockDomain& Domain)
    {
        if (Domain.DomainId.empty() || !IsFinite(Domain.Rate) || Domain.Rate < 0.0
            || !IsFinite(Domain.Tau) || Domain.Tau < 0.0)
            return EStatus::InvalidInput;
        for (const FClockDomain& D : Domains)
            if (D.DomainId == Domain.DomainId) return EStatus::InvalidInput;
        Domains.push_back(Domain);
        return EStatus::Ok;
    }

    EStatus FClockScheduler::SetRate(const std::string& DomainId, double Rate)
    {
        if (DomainId.empty() || !IsFinite(Rate) || Rate < 0.0) return EStatus::InvalidInput;
        for (FClockDomain& D : Domains)
            if (D.DomainId == DomainId) { D.Rate = Rate; ++D.Generation; return EStatus::Ok; }
        return EStatus::InvalidInput;
    }

    EStatus FClockScheduler::ScheduleEvent(const std::string& DomainId, double TargetTau, uint64_t& OutId)
    {
        if (DomainId.empty() || !IsFinite(TargetTau) || TargetTau < 0.0) return EStatus::InvalidInput;
        bool bFound = false;
        for (const FClockDomain& D : Domains) if (D.DomainId == DomainId) { bFound = true; break; }
        if (!bFound) return EStatus::InvalidInput;
        FClockEvent E;
        E.Id = NextEventId++;
        E.DomainId = DomainId;
        E.TargetTau = TargetTau;
        Events.push_back(E);
        OutId = E.Id;
        return EStatus::Ok;
    }

    EStatus FClockScheduler::Advance(double Dt)
    {
        if (!IsFinite(Dt) || Dt <= 0.0) return EStatus::InvalidInput;
        if (!IsFinite(GlobalT)) return EStatus::NonFinite;
        // Validation before mutation
        for (const FClockDomain& D : Domains)
            if (!IsFinite(D.Rate) || D.Rate < 0.0 || !IsFinite(D.Tau) || D.Tau < 0.0)
                return EStatus::InvalidInput;
        const double T0 = GlobalT;
        const double T1 = T0 + Dt;
        if (!IsFinite(T1) || T1 <= T0) return EStatus::NonFinite;
        std::vector<FFiredEvent> LocalFired;
        std::vector<double> NewTau(Domains.size(), 0.0);
        for (size_t I = 0; I < Domains.size(); ++I)
        {
            const FClockDomain& D = Domains[I];
            const double NewTau = D.Tau + D.Rate * Dt;
            if (!IsFinite(NewTau) || NewTau < 0.0) return EStatus::NonFinite;
            NewTau[I] = NewTau;
            if (D.Rate <= 0.0) continue; // frozen domain never advances/fires
            for (const FClockEvent& E : Events)
            {
                if (E.bFired || E.DomainId != D.DomainId) continue;
                if (D.Tau < E.TargetTau && E.TargetTau <= NewTau)
                {
                    const double Frac = (E.TargetTau - D.Tau) / (D.Rate * Dt);
                    const double TEv = T0 + std::min(std::max(Frac, 0.0), 1.0) * Dt;
                    LocalFired.push_back({TEv, D.DomainId, E.Id});
                }
            }
        }
        std::sort(LocalFired.begin(), LocalFired.end(),
                  [](const FFiredEvent& A, const FFiredEvent& B)
                  {
                      if (A.T != B.T) return A.T < B.T;
                      if (A.DomainId != B.DomainId) return A.DomainId < B.DomainId;
                      return A.Id < B.Id;
                  });
        // Commit
        for (size_t I = 0; I < Domains.size(); ++I) Domains[I].Tau = NewTau[I];
        for (const FFiredEvent& F : LocalFired)
        {
            for (FClockEvent& E : Events)
                if (E.Id == F.Id) { E.bFired = true; break; }
            Fired.push_back(F);
        }
        GlobalT = T1;
        return EStatus::Ok;
    }

    EStatus FPortalTransform::Init(const FMat3& InR, const FVec3& InT, const FVec3& InVA, const FVec3& InVB)
    {
        if (!IsFinite(InR) || !IsFinite(InT) || !IsFinite(InVA) || !IsFinite(InVB))
            return EStatus::NonFinite;
        const FMat3 RtR = Mul(Transpose(InR), InR);
        for (int I = 0; I < 3; ++I) for (int J = 0; J < 3; ++J)
        {
            const double Expected = (I == J) ? 1.0 : 0.0;
            if (std::fabs(RtR.M[I][J] - Expected) > 1e-9) return EStatus::InvalidInput;
        }
        const double Det = Determinant(InR);
        if (std::fabs(Det - 1.0) > 1e-9) return EStatus::InvalidInput; // mirror det=-1 rejected
        R = InR; T = InT; FrameVelA = InVA; FrameVelB = InVB;
        return EStatus::Ok;
    }

    FVec3 FPortalTransform::MapPosition(const FVec3& X) const { return Mul(R, X) + T; }
    FVec3 FPortalTransform::InversePosition(const FVec3& XPrime) const { return Mul(Transpose(R), XPrime - T); }
    FVec3 FPortalTransform::MapVelocity(const FVec3& V) const
    {
        return Mul(R, V - FrameVelA) + FrameVelB;
    }
    FVec3 FPortalTransform::InverseVelocity(const FVec3& VPrime) const
    {
        return Mul(Transpose(R), VPrime - FrameVelB) + FrameVelA;
    }
    double FPortalTransform::KineticDeltaJ(const FVec3& V, double MassKg) const
    {
        if (!IsFinite(MassKg) || MassKg <= 0.0) return 0.0;
        const FVec3 Vp = MapVelocity(V);
        return 0.5 * MassKg * (Dot(Vp, Vp) - Dot(V, V));
    }

    EStatus FAffineChart::Init(const FMat3& InA, const FVec3& InB)
    {
        if (!IsFinite(InA) || !IsFinite(InB)) return EStatus::NonFinite;
        const double Det = Determinant(InA);
        if (!IsFinite(Det) || std::fabs(Det) <= 1e-12) return EStatus::Degenerate;
        A = InA; B = InB; DeterminantValue = Det;
        return EStatus::Ok;
    }

    FVec3 FAffineChart::MapGradient(const FVec3& G) const
    {
        // Solve A^T * Out = G by explicit cofactor inverse (3x3)
        const FMat3 At = Transpose(A);
        const double Det = Determinant(At);
        if (!IsFinite(Det) || std::fabs(Det) <= 1e-30) return FVec3();
        FMat3 C;
        C.M[0][0] = At.M[1][1] * At.M[2][2] - At.M[1][2] * At.M[2][1];
        C.M[0][1] = -(At.M[1][0] * At.M[2][2] - At.M[1][2] * At.M[2][0]);
        C.M[0][2] = At.M[1][0] * At.M[2][1] - At.M[1][1] * At.M[2][0];
        C.M[1][0] = -(At.M[0][1] * At.M[2][2] - At.M[0][2] * At.M[2][1]);
        C.M[1][1] = At.M[0][0] * At.M[2][2] - At.M[0][2] * At.M[2][0];
        C.M[1][2] = -(At.M[0][0] * At.M[2][1] - At.M[0][1] * At.M[2][0]);
        C.M[2][0] = At.M[0][1] * At.M[1][2] - At.M[0][2] * At.M[1][1];
        C.M[2][1] = -(At.M[0][0] * At.M[1][2] - At.M[0][2] * At.M[1][0]);
        C.M[2][2] = At.M[0][0] * At.M[1][1] - At.M[0][1] * At.M[1][0];
        // inverse = adj / det = transpose(cofactor)/det; adj(A) = C^T -> inverse = C^T/det
        const FVec3 Out = Mul(Transpose(C), G) * (1.0 / Det);
        return Out;
    }

    bool FAffineChart::Invert(const FVec3& XPrime, FVec3& OutX) const
    {
        // Solve A x = XPrime - B by Cramer's rule
        const double Det = DeterminantValue;
        if (!IsFinite(Det) || std::fabs(Det) <= 1e-30) return false;
        const FVec3 R = XPrime - B;
        const double Dx = R.X * (A.M[1][1] * A.M[2][2] - A.M[1][2] * A.M[2][1])
                        - A.M[0][1] * (R.Y * A.M[2][2] - A.M[1][2] * R.Z)
                        + A.M[0][2] * (R.Y * A.M[2][1] - A.M[1][1] * R.Z);
        const double Dy = A.M[0][0] * (R.Y * A.M[2][2] - A.M[1][2] * R.Z)
                        - R.X * (A.M[1][0] * A.M[2][2] - A.M[1][2] * A.M[2][0])
                        + A.M[0][2] * (A.M[1][0] * R.Z - R.Y * A.M[2][0]);
        const double Dz = A.M[0][0] * (A.M[1][1] * R.Z - R.Y * A.M[2][1])
                        - A.M[0][1] * (A.M[1][0] * R.Z - R.Y * A.M[2][0])
                        + R.X * (A.M[1][0] * A.M[2][1] - A.M[1][1] * A.M[2][0]);
        const FVec3 Out(Dx / Det, Dy / Det, Dz / Det);
        if (!IsFinite(Out)) return false;
        OutX = Out;
        return true;
    }

    void FTopologyGraph::Init(const std::vector<FRegionState>& InRegions,
                              const std::vector<std::pair<std::string, std::string>>& InEdges)
    {
        Regions = InRegions;
        Edges.clear();
        for (const auto& E : InEdges)
        {
            if (E.first == E.second || E.first.empty() || E.second.empty()) continue;
            Edges.push_back(E.first < E.second ? E : std::make_pair(E.second, E.first));
        }
        std::sort(Edges.begin(), Edges.end());
        Edges.erase(std::unique(Edges.begin(), Edges.end()), Edges.end());
        Generation = 1;
    }

    EStatus FTopologyGraph::ApplyTransaction(const std::vector<FTopologyOp>& Ops, uint64_t ExpectedGeneration)
    {
        if (ExpectedGeneration != Generation) return EStatus::StaleGeneration;
        std::vector<FRegionState> WorkRegions = Regions;
        std::vector<std::pair<std::string, std::string>> WorkEdges = Edges;
        auto FindRegion = [&WorkRegions](const std::string& Id) -> FRegionState*
        {
            for (FRegionState& R : WorkRegions) if (R.RegionId == Id) return &R;
            return nullptr;
        };
        auto EdgeOf = [](std::string A, std::string B)
        {
            return A < B ? std::make_pair(A, B) : std::make_pair(B, A);
        };
        for (const FTopologyOp& Op : Ops)
        {
            if (!IsFinite(Op.MassKg) || Op.MassKg < 0.0) return EStatus::InvalidInput;
            FRegionState* Ra = FindRegion(Op.A);
            FRegionState* Rb = FindRegion(Op.B);
            if (!Ra || !Rb || Op.A == Op.B) return EStatus::InvalidInput;
            const auto Edge = EdgeOf(Op.A, Op.B);
            if (Op.Kind == FTopologyOp::EKind::Cut)
            {
                auto It = std::find(WorkEdges.begin(), WorkEdges.end(), Edge);
                if (It == WorkEdges.end()) return EStatus::InvalidInput;
                WorkEdges.erase(It);
            }
            else if (Op.Kind == FTopologyOp::EKind::Connect)
            {
                if (std::find(WorkEdges.begin(), WorkEdges.end(), Edge) == WorkEdges.end())
                    WorkEdges.push_back(Edge);
            }
            else
            {
                if (Ra->MassKg + 1e-12 < Op.MassKg) return EStatus::InvalidInput;
                Ra->MassKg -= Op.MassKg;
                Rb->MassKg += Op.MassKg;
            }
        }
        std::sort(WorkEdges.begin(), WorkEdges.end());
        Regions = std::move(WorkRegions);
        Edges = std::move(WorkEdges);
        ++Generation;
        return EStatus::Ok;
    }

    bool FDepositLedger::Deposit(uint64_t EventId, double AmountJ)
    {
        if (!IsFinite(AmountJ)) return false;
        if (std::find(SeenIds.begin(), SeenIds.end(), EventId) != SeenIds.end()) return false;
        SeenIds.push_back(EventId);
        Deposited.push_back(EventId);
        return true;
    }

    EStatus CaptureToReservoir(double MassKg, double EnergyJ,
                               const FReservoir& InReservoir, FReservoir& OutReservoir)
    {
        if (!IsFinite(MassKg) || !IsFinite(EnergyJ) || MassKg < 0.0) return EStatus::InvalidInput;
        if (!IsFinite(InReservoir.MassKg) || !IsFinite(InReservoir.EnergyJ)) return EStatus::NonFinite;
        FReservoir Out;
        Out.MassKg = InReservoir.MassKg + MassKg;
        Out.EnergyJ = InReservoir.EnergyJ + EnergyJ;
        Out.CapturedCount = InReservoir.CapturedCount + 1;
        if (!IsFinite(Out.MassKg) || !IsFinite(Out.EnergyJ)) return EStatus::NonFinite;
        OutReservoir = Out;
        return EStatus::Ok;
    }
}
