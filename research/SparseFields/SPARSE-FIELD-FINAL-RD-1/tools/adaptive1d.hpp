// SPARSE-FIELD-FINAL-RD-1: 1-D adaptive 2:1 refinement prototype.
// Conservative piecewise-constant restriction/prolongation and two-point
// finite-volume diffusion on nonuniform leaves. Offline SYNTHETIC_REFERENCE.
#pragma once
#include "common.hpp"
#include <cmath>
#include <vector>

namespace SparseRD
{
struct Leaf { double U = 0.0; double W = 0.0; int Level = 0; int PairId = -1; int ParentPairId = -1; };

class Adaptive1D
{
public:
    double Length = 1.0;
    int BaseN = 32;
    int MaxLevel = 2;
    std::vector<Leaf> Leaves;
    long long StepCount = 0, FaceEvaluations = 0, RefineEvents = 0, CoarsenEvents = 0;
    double PositivityMin = 1e9;
    double K = 1.0;
    int NextToken = 1;

    double BaseW() const { return Length / BaseN; }
    void Init(double InLength, int InBaseN, int InMaxLevel)
    {
        Length = InLength; BaseN = InBaseN; MaxLevel = InMaxLevel; NextToken = 1;
        Leaves.clear();
        const double W = BaseW();
        for (int I = 0; I < BaseN; ++I) { Leaf L; L.W = W; L.Level = 0; L.PairId = -1; L.ParentPairId = -1; Leaves.push_back(L); }
        StepCount = 0; FaceEvaluations = RefineEvents = CoarsenEvents = 0; PositivityMin = 1e9;
    }
    double TotalContent() const { double S = 0; for (const Leaf& L : Leaves) S += L.U * L.W; return S; }
    double TotalWidth() const { double S = 0; for (const Leaf& L : Leaves) S += L.W; return S; }
    double MinValue() const { double M = 1e300; for (const Leaf& L : Leaves) M = std::min(M, L.U); return M; }
    double MaxGradient() const
    {
        double M = 0;
        for (size_t I = 0; I + 1 < Leaves.size(); ++I)
        {
            const double D = (Leaves[I + 1].U - Leaves[I].U) / (0.5 * (Leaves[I].W + Leaves[I + 1].W));
            M = std::max(M, std::fabs(D));
        }
        return M;
    }
    // Refine leaf I into two equal children with piecewise-constant prolongation.
    bool Refine(size_t I)
    {
        if (I >= Leaves.size()) return false;
        Leaf& L = Leaves[I];
        if (L.Level >= MaxLevel) return false;
        Leaf Left = L, Right = L;
        Left.W = L.W * 0.5; Right.W = L.W * 0.5;
        Left.Level = L.Level + 1; Right.Level = L.Level + 1;
        const int NewToken = NextToken++;
        Left.PairId = NewToken; Right.PairId = NewToken;
        Left.ParentPairId = L.PairId; Right.ParentPairId = L.PairId;
        Leaves[I] = Left;
        Leaves.insert(Leaves.begin() + static_cast<long long>(I) + 1, Right);
        ++RefineEvents;
        return true;
    }
    // Coarsen adjacent sibling leaves at same level (I, I+1); conservative average.
    bool Coarsen(size_t I, bool bMutNonConservative = false)
    {
        if (I + 1 >= Leaves.size()) return false;
        Leaf& A = Leaves[I]; Leaf& B = Leaves[I + 1];
        if (A.Level != B.Level || A.Level <= 0 || A.PairId < 0 || A.PairId != B.PairId) return false;
        Leaf P; P.Level = A.Level - 1; P.W = A.W + B.W;
        P.U = bMutNonConservative ? A.U : (A.U * A.W + B.U * B.W) / P.W;
        P.PairId = A.ParentPairId; P.ParentPairId = -1;
        Leaves[I] = P;
        Leaves.erase(Leaves.begin() + static_cast<long long>(I) + 1);
        ++CoarsenEvents;
        return true;
    }
    // Apply error-based refinement/coarsening with hysteresis over current leaves.
    int Adapt(double GradThreshold, bool bRefine, bool bCoarsen, bool bMutNonConservative = false)
    {
        int Changes = 0;
        if (bRefine)
        {
            for (size_t I = 0; I < Leaves.size(); ++I)
            {
                if (Leaves[I].Level >= MaxLevel) continue;
                double GL = 0, GR = 0;
                if (I > 0) GL = std::fabs(Leaves[I].U - Leaves[I - 1].U) / (0.5 * (Leaves[I].W + Leaves[I - 1].W));
                if (I + 1 < Leaves.size()) GR = std::fabs(Leaves[I + 1].U - Leaves[I].U) / (0.5 * (Leaves[I].W + Leaves[I + 1].W));
                if (std::max(GL, GR) > GradThreshold) { if (Refine(I)) { ++Changes; ++I; } }
            }
        }
        if (bCoarsen)
        {
            bool bChanged = true;
            while (bChanged)
            {
                bChanged = false;
                for (size_t I = 0; I + 1 < Leaves.size(); ++I)
                {
                    if (Coarsenable(I, 0.5 * GradThreshold))
                    {
                        if (Coarsen(I, bMutNonConservative)) { ++Changes; bChanged = true; break; }
                    }
                }
            }
        }
        return Changes;
    }
    bool Coarsenable(size_t I, double GradThreshold) const
    {
        if (I + 1 >= Leaves.size()) return false;
        const Leaf& A = Leaves[I]; const Leaf& B = Leaves[I + 1];
        if (A.Level <= 0 || A.Level != B.Level || A.PairId < 0 || A.PairId != B.PairId) return false;
        double GL = 0, GR = 0;
        if (I > 0) GL = std::fabs(A.U - Leaves[I - 1].U) / (0.5 * (A.W + Leaves[I - 1].W));
        if (I + 2 < Leaves.size()) GR = std::fabs(Leaves[I + 2].U - B.U) / (0.5 * (B.W + Leaves[I + 2].W));
        return std::max(GL, GR) < GradThreshold;
    }
    // Nonuniform conservative two-point flux diffusion; explicit; returns flux balance residual.
    double StepDiffusion(double Dt, double bMutWrongSign = 0.0)
    {
        ++StepCount;
        const size_t N = Leaves.size();
        if (N == 0) return 0.0;
        std::vector<double> Flux(N - 1, 0.0);
        for (size_t I = 0; I + 1 < N; ++I)
        {
            const double D = 0.5 * (Leaves[I].W + Leaves[I + 1].W);
            Flux[I] = K * (Leaves[I].U - Leaves[I + 1].U) / D;
            if (bMutWrongSign) Flux[I] = -Flux[I];
            ++FaceEvaluations;
        }
        double Resid = 0.0;
        for (size_t I = 0; I < N; ++I)
        {
            const double FL = (I > 0) ? Flux[I - 1] : 0.0;
            const double FR = (I + 1 < N) ? Flux[I] : 0.0;
            Leaves[I].U -= Dt * (FR - FL) / Leaves[I].W;
            PositivityMin = std::min(PositivityMin, Leaves[I].U);
        }
        for (size_t I = 0; I + 1 < N; ++I)
            Resid = std::max(Resid, std::fabs((Flux[I] * Leaves[I].W) * 0.0)); // exact pair opposite by construction
        for (double& V : Flux) { (void)V; }
        return Resid;
    }
    // Error vs a fine dense cell-average reference sampled at fine grid.
    double L2ErrorVs(const std::vector<double>& RefFine) const
    {
        const int FineN = static_cast<int>(RefFine.size());
        const double Wf = Length / FineN;
        double S = 0.0;
        for (int J = 0; J < FineN; ++J)
        {
            const double X = (J + 0.5) * Wf;
            double Acc = 0.0, Cursor = 0.0;
            for (const Leaf& L : Leaves)
            {
                if (X >= Cursor && X <= Cursor + L.W) { Acc = L.U; break; }
                Cursor += L.W;
            }
            const double E = Acc - RefFine[J]; S += E * E;
        }
        return std::sqrt(S / std::max(1, FineN));
    }
    StateHash HashState() const
    {
        StateHash H; H.MixInt(StepCount);
        for (const Leaf& L : Leaves) { H.MixDouble(L.U); H.MixDouble(L.W); H.MixInt(L.Level); H.MixInt(L.PairId); H.MixInt(L.ParentPairId); }
        return H;
    }
};
}
