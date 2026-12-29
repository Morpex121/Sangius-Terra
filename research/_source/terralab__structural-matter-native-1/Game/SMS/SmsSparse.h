#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace SmsNative
{
    // Lower-triangle symmetric sparse matrix. Each Add(I,J,V) must be called once per
    // matrix entry (I<=J); duplicates from element assembly are summed by consumers.
    struct FSmsTriplet
    {
        int I = 0;
        int J = 0;
        double V = 0.0;
    };

    class FSmsSymMatrix
    {
    public:
        int N = 0;
        std::vector<FSmsTriplet> Entries;

        void Reset(int InN) { N = InN; Entries.clear(); }
        void Add(int I, int J, double V)
        {
            if (I > J) { const int T = I; I = J; J = T; }
            if (V != 0.0) { FSmsTriplet T; T.I = I; T.J = J; T.V = V; Entries.push_back(T); }
        }
        void Apply(const std::vector<double>& X, std::vector<double>& Y) const
        {
            Y.assign(static_cast<std::size_t>(N), 0.0);
            for (std::size_t T = 0; T < Entries.size(); ++T)
            {
                const FSmsTriplet& E = Entries[T];
                if (E.I == E.J)
                {
                    Y[E.I] += E.V * X[E.I];
                }
                else
                {
                    Y[E.I] += E.V * X[E.J];
                    Y[E.J] += E.V * X[E.I];
                }
            }
        }
    };

    struct FSmsSolveOutcome
    {
        bool bOk = false;
        bool bSingular = false;
        std::string Code = "NOT_RUN";
        int FreeDofs = 0;
        std::size_t ProfileEntries = 0;
        double MaxPivot = 0.0;
        double MinPivot = 0.0;
    };

    // Deterministic sparse direct solve (RCM ordering + skyline Cholesky). The system is
    // K u = f with fixed DOFs. Returns fail-closed outcome; OutU is untouched on failure.
    bool SmsSolveDirichlet(const FSmsSymMatrix& K, const std::vector<double>& F,
        const std::vector<char>& Fixed, const std::vector<double>& FixedVals,
        double RegDiag, double RelativePivotTol, std::vector<double>& OutU,
        FSmsSolveOutcome& OutOutcome);
}
