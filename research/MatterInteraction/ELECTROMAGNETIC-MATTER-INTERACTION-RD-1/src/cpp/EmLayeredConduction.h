#pragma once
// 1D conservative layered conductor (cell-centred finite volume, Thomas solve).
// Independent of UE; explicit inputs; validates before any output mutation.
// SI: sigma [S/m], lengths [m], area [m^2], potentials [V] -> current [A].

#include "EmTypes.h"
#include <vector>

namespace EmRd1
{
    struct FLayeredConductionInput
    {
        const double* SigmaSm = nullptr;   // n cells, >= 0 (0 allowed = insulator)
        const double* LengthM = nullptr;   // n cells, > 0
        int CellCount = 0;
        double AreaM2 = 0.0;
        double VLeft = 0.0;
        double VRight = 0.0;
        double ContactResistanceOhm = 0.0; // optional series contact at cell 0..1 interface
    };

    struct FLayeredConductionResult
    {
        std::vector<double> NodePotentialV; // n+1 nodes (0 = left)
        std::vector<double> EdgeCurrentA;   // n edges
        double TotalCurrentA = 0.0;
        double ScaledKirchhoffResidual = 0.0;
        double EffectiveResistanceOhm = 0.0; // +inf for insulator
    };

    inline FStatus ValidateLayeredConduction(const FLayeredConductionInput& In)
    {
        if (In.CellCount < 1 || In.SigmaSm == nullptr || In.LengthM == nullptr)
            return FStatus::Fail(EStatus::InvalidArgument, "empty conduction input");
        if (!Finite(In.AreaM2) || In.AreaM2 <= 0.0)
            return FStatus::Fail(EStatus::InvalidArgument, "area must be > 0");
        if (!Finite(In.VLeft) || !Finite(In.VRight))
            return FStatus::Fail(EStatus::InvalidBoundary, "boundary potential non-finite");
        if (!Finite(In.ContactResistanceOhm) || In.ContactResistanceOhm < 0.0)
            return FStatus::Fail(EStatus::InvalidArgument, "negative contact resistance");
        for (int i = 0; i < In.CellCount; ++i)
        {
            if (!Finite(In.SigmaSm[i]) || In.SigmaSm[i] < 0.0)
                return FStatus::Fail(EStatus::InvalidSigma, "sigma < 0 or non-finite");
            if (!Finite(In.LengthM[i]) || In.LengthM[i] <= 0.0)
                return FStatus::Fail(EStatus::InvalidArgument, "length <= 0 or non-finite");
        }
        return FStatus::OkStatus();
    }

    inline double gl_fixed_helper(const std::vector<double>& G, int Index, double VBoundary)
    {
        return G[Index] * VBoundary;
    }
    inline double gr_fixed_helper(const std::vector<double>& G, int Index, double VBoundary)
    {
        return G[Index] * VBoundary;
    }

    // Pure solve; returns status and writes Out only on success.
    inline FStatus SolveLayeredConduction1D(const FLayeredConductionInput& In,
                                            FLayeredConductionResult& Out)
    {
        const FStatus Validation = ValidateLayeredConduction(In);
        if (!Validation.Ok()) return Validation;

        const int N = In.CellCount;
        std::vector<double> G(N);
        for (int i = 0; i < N; ++i)
        {
            // conductance of cell i (A/V)
            const double R = In.LengthM[i] / (In.SigmaSm[i] * In.AreaM2);
            if (!Finite(R)) return FStatus::Fail(EStatus::Overflow, "resistance overflow");
            G[i] = (In.SigmaSm[i] > 0.0) ? (1.0 / R) : 0.0;
        }
        // Optional contact resistance at interface between cell 0 and 1: combine in series.
        if (In.ContactResistanceOhm > 0.0 && N >= 2 && G[0] > 0.0)
        {
            const double R0 = 1.0 / G[0] + In.ContactResistanceOhm;
            if (!Finite(R0) || R0 <= 0.0) return FStatus::Fail(EStatus::Overflow, "contact resistance overflow");
            G[0] = 1.0 / R0;
        }

        // Tridiagonal conductance Laplacian for interior nodes 1..N-1 (node 0 left, node N right).
        const int M = N - 1;
        std::vector<double> A(M), B(M), C(M), D(M);
        for (int k = 0; k < M; ++k)
        {
            const int node = k + 1;
            const double gl = G[node - 1];
            const double gr = G[node];
            A[k] = -gl;
            B[k] = gl + gr;
            C[k] = -gr;
            D[k] = 0.0;
        }
        // An all-zero row means disconnected/insulating segment; keep potential at 0 via gauge.
        bool bNoPath = true;
        for (int i = 0; i < N; ++i) bNoPath = bNoPath && (G[i] <= 0.0);
        if (bNoPath)
        {
            Out.NodePotentialV.assign(N + 1, 0.0);
            Out.EdgeCurrentA.assign(N, 0.0);
            Out.TotalCurrentA = 0.0;
            Out.ScaledKirchhoffResidual = 0.0;
            Out.EffectiveResistanceOhm = std::numeric_limits<double>::infinity();
            return FStatus::OkStatus();
        }
        if (M > 0)
        {
            D[0] += gl_fixed_helper(G, 0, In.VLeft);
            D[M - 1] += gr_fixed_helper(G, N - 1, In.VRight);
            // Thomas with pivoting guard (bounded, M iterations)
            for (int k = 1; k < M; ++k)
            {
                if (!Finite(B[k - 1]) || std::fabs(B[k - 1]) < 1e-300)
                    return FStatus::Fail(EStatus::SingularGraph, "zero pivot");
                const double W = A[k] / B[k - 1];
                B[k] -= W * C[k - 1];
                D[k] -= W * D[k - 1];
                if (!Finite(B[k]) || !Finite(D[k]))
                    return FStatus::Fail(EStatus::Overflow, "nonfinite elimination");
            }
            if (!Finite(B[M - 1]) || std::fabs(B[M - 1]) < 1e-300)
                return FStatus::Fail(EStatus::SingularGraph, "zero pivot");
            std::vector<double> X(M);
            X[M - 1] = D[M - 1] / B[M - 1];
            for (int k = M - 2; k >= 0; --k)
                X[k] = (D[k] - C[k] * X[k + 1]) / B[k];
            Out.NodePotentialV.assign(N + 1, 0.0);
            Out.NodePotentialV[0] = In.VLeft;
            Out.NodePotentialV[N] = In.VRight;
            for (int k = 0; k < M; ++k) Out.NodePotentialV[k + 1] = X[k];
        }
        else
        {
            Out.NodePotentialV = {In.VLeft, In.VRight};
        }
        for (double V : Out.NodePotentialV)
            if (!Finite(V)) return FStatus::Fail(EStatus::NonFinite, "nonfinite potential");
        Out.EdgeCurrentA.assign(N, 0.0);
        double MaxAbsCurrent = 0.0;
        for (int i = 0; i < N; ++i)
        {
            Out.EdgeCurrentA[i] = G[i] * (Out.NodePotentialV[i] - Out.NodePotentialV[i + 1]);
            if (!Finite(Out.EdgeCurrentA[i])) return FStatus::Fail(EStatus::Overflow, "current overflow");
            MaxAbsCurrent = std::fmax(MaxAbsCurrent, std::fabs(Out.EdgeCurrentA[i]));
        }
        Out.TotalCurrentA = Out.EdgeCurrentA.empty() ? 0.0 : Out.EdgeCurrentA[0];
        // scaled Kirchhoff residual on interior nodes
        double MaxResidual = 0.0;
        for (int node = 1; node < N; ++node)
        {
            const double R = G[node - 1] * (Out.NodePotentialV[node] - Out.NodePotentialV[node - 1])
                           + G[node] * (Out.NodePotentialV[node] - Out.NodePotentialV[node + 1]);
            MaxResidual = std::fmax(MaxResidual, std::fabs(R));
        }
        const double Scale = std::fmax(MaxAbsCurrent, 1e-30);
        Out.ScaledKirchhoffResidual = MaxResidual / Scale;
        if (std::fabs(Out.TotalCurrentA) > 1e-30)
            Out.EffectiveResistanceOhm = (In.VLeft - In.VRight) / Out.TotalCurrentA;
        else
            Out.EffectiveResistanceOhm = std::numeric_limits<double>::infinity();
        return FStatus::OkStatus();
    }
}
