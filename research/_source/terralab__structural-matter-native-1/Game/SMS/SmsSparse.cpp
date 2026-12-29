#include "SMS/SmsSparse.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace SmsNative
{
    namespace
    {
        // Reverse Cuthill-McKee ordering of a connected/disconnected adjacency graph.
        void SmsRcmOrder(const std::vector<std::vector<int>>& Adj, std::vector<int>& OutOrder)
        {
            const int N = static_cast<int>(Adj.size());
            OutOrder.clear();
            std::vector<char> Visited(static_cast<std::size_t>(N), 0);
            std::vector<int> Deg(static_cast<std::size_t>(N), 0);
            for (int I = 0; I < N; ++I) Deg[I] = static_cast<int>(Adj[I].size());
            for (int StartSeed = 0; StartSeed < N; ++StartSeed)
            {
                int Start = -1;
                for (int I = 0; I < N; ++I)
                {
                    if (!Visited[I] && (Start < 0 || Deg[I] < Deg[Start])) Start = I;
                }
                if (Start < 0) break;
                std::vector<int> Q;
                Q.push_back(Start);
                Visited[Start] = 1;
                std::size_t Head = 0;
                while (Head < Q.size())
                {
                    const int U = Q[Head++];
                    OutOrder.push_back(U);
                    std::vector<int> Nbrs;
                    for (int V : Adj[U])
                    {
                        if (!Visited[V]) Nbrs.push_back(V);
                    }
                    std::sort(Nbrs.begin(), Nbrs.end(), [&Deg](int A, int B)
                    {
                        if (Deg[A] != Deg[B]) return Deg[A] < Deg[B];
                        return A < B;
                    });
                    Nbrs.erase(std::unique(Nbrs.begin(), Nbrs.end()), Nbrs.end());
                    for (int V : Nbrs)
                    {
                        if (!Visited[V])
                        {
                            Visited[V] = 1;
                            Q.push_back(V);
                        }
                    }
                }
            }
            std::reverse(OutOrder.begin(), OutOrder.end());
        }

        inline std::size_t SmsSkyIdx(const std::vector<std::size_t>& Off, const std::vector<int>& First,
            int Row, int Col)
        {
            return Off[static_cast<std::size_t>(Row)] + static_cast<std::size_t>(Col - First[static_cast<std::size_t>(Row)]);
        }
    }

    bool SmsSolveDirichlet(const FSmsSymMatrix& K, const std::vector<double>& F,
        const std::vector<char>& Fixed, const std::vector<double>& FixedVals,
        double RegDiag, double RelativePivotTol, std::vector<double>& OutU,
        FSmsSolveOutcome& OutOutcome)
    {
        OutOutcome = FSmsSolveOutcome();
        const int N = K.N;
        if (N <= 0 || static_cast<int>(F.size()) != N ||
            static_cast<int>(Fixed.size()) != N || static_cast<int>(FixedVals.size()) != N ||
            !std::isfinite(RegDiag) || RegDiag < 0.0 || !std::isfinite(RelativePivotTol) || RelativePivotTol < 0.0)
        {
            OutOutcome.Code = "REJECTED_INVALID_INPUT";
            return false;
        }
        std::vector<double> UFixed(static_cast<std::size_t>(N), 0.0);
        for (int I = 0; I < N; ++I)
        {
            if (Fixed[I])
            {
                if (!std::isfinite(FixedVals[I])) { OutOutcome.Code = "REJECTED_NON_FINITE"; return false; }
                UFixed[I] = FixedVals[I];
            }
            if (!std::isfinite(F[I])) { OutOutcome.Code = "REJECTED_NON_FINITE"; return false; }
        }
        std::vector<double> Ku;
        K.Apply(UFixed, Ku);
        std::vector<int> G2L(static_cast<std::size_t>(N), -1);
        std::vector<int> FreeDofs;
        for (int I = 0; I < N; ++I)
        {
            if (!Fixed[I])
            {
                G2L[I] = static_cast<int>(FreeDofs.size());
                FreeDofs.push_back(I);
            }
        }
        const int NF = static_cast<int>(FreeDofs.size());
        OutOutcome.FreeDofs = NF;
        if (NF == 0)
        {
            OutU = UFixed;
            OutOutcome.bOk = true;
            OutOutcome.Code = "OK";
            return true;
        }
        std::vector<double> Rhs(static_cast<std::size_t>(NF), 0.0);
        for (int L = 0; L < NF; ++L)
        {
            const int G = FreeDofs[static_cast<std::size_t>(L)];
            Rhs[static_cast<std::size_t>(L)] = F[static_cast<std::size_t>(G)] - Ku[static_cast<std::size_t>(G)];
            if (!std::isfinite(Rhs[static_cast<std::size_t>(L)])) { OutOutcome.Code = "NON_FINITE_RHS"; return false; }
        }
        std::vector<std::vector<int>> Adj(static_cast<std::size_t>(NF));
        struct FReduced { int I; int J; double V; };
        std::vector<FReduced> Red;
        Red.reserve(K.Entries.size());
        for (const FSmsTriplet& E : K.Entries)
        {
            const int LI = G2L[static_cast<std::size_t>(E.I)];
            const int LJ = G2L[static_cast<std::size_t>(E.J)];
            if (LI < 0 || LJ < 0) continue;
            if (!std::isfinite(E.V)) { OutOutcome.Code = "NON_FINITE_MATRIX"; return false; }
            FReduced R; R.I = LI; R.J = LJ; R.V = E.V;
            if (R.I > R.J) { const int T = R.I; R.I = R.J; R.J = T; }
            Red.push_back(R);
            if (R.I != R.J)
            {
                Adj[static_cast<std::size_t>(R.I)].push_back(R.J);
                Adj[static_cast<std::size_t>(R.J)].push_back(R.I);
            }
        }
        std::vector<int> NewToOld;
        SmsRcmOrder(Adj, NewToOld);
        if (static_cast<int>(NewToOld.size()) != NF) { OutOutcome.Code = "RCM_INCOMPLETE"; return false; }
        std::vector<int> OldToNew(static_cast<std::size_t>(NF), -1);
        for (int R = 0; R < NF; ++R) OldToNew[static_cast<std::size_t>(NewToOld[static_cast<std::size_t>(R)])] = R;
        std::vector<int> First(static_cast<std::size_t>(NF), 0);
        for (int R = 0; R < NF; ++R) First[static_cast<std::size_t>(R)] = R;
        for (const FReduced& E : Red)
        {
            const int NA = OldToNew[static_cast<std::size_t>(E.I)];
            const int NB = OldToNew[static_cast<std::size_t>(E.J)];
            const int R = NA > NB ? NA : NB;
            const int C = NA > NB ? NB : NA;
            if (C < First[static_cast<std::size_t>(R)]) First[static_cast<std::size_t>(R)] = C;
        }
        std::vector<std::size_t> Off(static_cast<std::size_t>(NF), 0);
        for (int R = 1; R < NF; ++R)
        {
            const std::size_t PrevLen = static_cast<std::size_t>(R - First[static_cast<std::size_t>(R - 1)]);
            Off[static_cast<std::size_t>(R)] = Off[static_cast<std::size_t>(R - 1)] + PrevLen;
        }
        const std::size_t Total = Off[static_cast<std::size_t>(NF - 1)] +
            static_cast<std::size_t>(NF - First[static_cast<std::size_t>(NF - 1)]);
        OutOutcome.ProfileEntries = Total;
        if (Total == 0 || Total > 400000000u) { OutOutcome.Code = "PROFILE_LIMIT"; return false; }
        std::vector<double> Sky(Total, 0.0);
        for (const FReduced& E : Red)
        {
            int NA = OldToNew[static_cast<std::size_t>(E.I)];
            int NB = OldToNew[static_cast<std::size_t>(E.J)];
            if (NA < NB) { const int T = NA; NA = NB; NB = T; }
            Sky[SmsSkyIdx(Off, First, NA, NB)] += E.V;
        }
        double MaxAbsDiag = 0.0;
        for (int R = 0; R < NF; ++R)
        {
            const std::size_t Idx = SmsSkyIdx(Off, First, R, R);
            Sky[Idx] += RegDiag;
            const double A = std::fabs(Sky[Idx]);
            if (A > MaxAbsDiag) MaxAbsDiag = A;
        }
        if (!(MaxAbsDiag > 0.0) || !std::isfinite(MaxAbsDiag))
        {
            OutOutcome.Code = "DEGENERATE_DIAGONAL";
            OutOutcome.bSingular = true;
            return false;
        }
        const double PivotTol = MaxAbsDiag * RelativePivotTol;
        OutOutcome.MaxPivot = 0.0;
        OutOutcome.MinPivot = MaxAbsDiag;
        for (int R = 0; R < NF; ++R)
        {
            const int StartC = First[static_cast<std::size_t>(R)];
            for (int C = StartC; C <= R; ++C)
            {
                const std::size_t IdxRC = Off[static_cast<std::size_t>(R)] +
                    static_cast<std::size_t>(C - StartC);
                double Sum = Sky[IdxRC];
                const int FirstC = First[static_cast<std::size_t>(C)];
                const int KStart = StartC > FirstC ? StartC : FirstC;
                for (int K = KStart; K < C; ++K)
                {
                    const double Lrk = Sky[SmsSkyIdx(Off, First, R, K)];
                    const double Lck = Sky[SmsSkyIdx(Off, First, C, K)];
                    Sum -= Lrk * Lck;
                }
                if (!std::isfinite(Sum))
                {
                    OutOutcome.Code = "NON_FINITE_FACTOR";
                    OutOutcome.bSingular = true;
                    return false;
                }
                if (C == R)
                {
                    if (!(Sum > PivotTol))
                    {
                        OutOutcome.Code = "SINGULAR_OR_NEGATIVE_PIVOT";
                        OutOutcome.bSingular = true;
                        return false;
                    }
                    const double Piv = std::sqrt(Sum);
                    Sky[IdxRC] = Piv;
                    if (Piv > OutOutcome.MaxPivot) OutOutcome.MaxPivot = Piv;
                    if (Piv < OutOutcome.MinPivot) OutOutcome.MinPivot = Piv;
                }
                else
                {
                    const double Lcc = Sky[SmsSkyIdx(Off, First, C, C)];
                    Sky[IdxRC] = Sum / Lcc;
                }
            }
        }
        std::vector<std::vector<int>> ColRows(static_cast<std::size_t>(NF));
        for (int R = 0; R < NF; ++R)
        {
            const int StartC = First[static_cast<std::size_t>(R)];
            for (int C = StartC; C < R; ++C) ColRows[static_cast<std::size_t>(C)].push_back(R);
        }
        std::vector<double> Y(static_cast<std::size_t>(NF), 0.0);
        std::vector<double> RNew(static_cast<std::size_t>(NF), 0.0);
        for (int Old = 0; Old < NF; ++Old)
        {
            RNew[static_cast<std::size_t>(OldToNew[static_cast<std::size_t>(Old)])] = Rhs[static_cast<std::size_t>(Old)];
        }
        for (int R = 0; R < NF; ++R)
        {
            double Sum = RNew[static_cast<std::size_t>(R)];
            const int StartC = First[static_cast<std::size_t>(R)];
            for (int C = StartC; C < R; ++C)
            {
                Sum -= Sky[SmsSkyIdx(Off, First, R, C)] * Y[static_cast<std::size_t>(C)];
            }
            Y[static_cast<std::size_t>(R)] = Sum / Sky[SmsSkyIdx(Off, First, R, R)];
        }
        std::vector<double> XNew(static_cast<std::size_t>(NF), 0.0);
        for (int R = NF - 1; R >= 0; --R)
        {
            double Sum = Y[static_cast<std::size_t>(R)];
            for (int Row : ColRows[static_cast<std::size_t>(R)])
            {
                Sum -= Sky[SmsSkyIdx(Off, First, Row, R)] * XNew[static_cast<std::size_t>(Row)];
            }
            XNew[static_cast<std::size_t>(R)] = Sum / Sky[SmsSkyIdx(Off, First, R, R)];
            if (!std::isfinite(XNew[static_cast<std::size_t>(R)]))
            {
                OutOutcome.Code = "NON_FINITE_SOLUTION";
                return false;
            }
        }
        std::vector<double> U = UFixed;
        for (int Old = 0; Old < NF; ++Old)
        {
            const int NewIdx = OldToNew[static_cast<std::size_t>(Old)];
            U[static_cast<std::size_t>(FreeDofs[static_cast<std::size_t>(Old)])] = XNew[static_cast<std::size_t>(NewIdx)];
        }
        OutU = U;
        OutOutcome.bOk = true;
        OutOutcome.Code = "OK";
        return true;
    }
}
