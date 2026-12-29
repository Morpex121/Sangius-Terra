#pragma once
// Inductive transient (RL with imposed Faraday emf) and 1D magnetic diffusion CN.
// SI: L [H], R [ohm], emf [V], current [A], dt [s]; diffusion D = 1/(mu0*sigma) [m^2/s].

#include "EmTypes.h"
#include <vector>

namespace EmRd1
{
    struct FRLState
    {
        double CurrentA = 0.0;
        double StoredMagneticJ = 0.0;
    };

    // Backward Euler step of L dI/dt + R I = Emf; validates before mutation.
    inline EStatus AdvanceRLBackwardEuler(FRLState& State, double ResistanceOhm, double InductanceH,
                                          double EmfV, double DtS, double& OutHeatJ)
    {
        if (!CheckDt(DtS)) return EStatus::InvalidDt;
        if (!Finite(ResistanceOhm) || ResistanceOhm < 0.0 || !Finite(InductanceH) || InductanceH <= 0.0)
            return EStatus::InvalidArgument;
        if (!Finite(EmfV) || !Finite(State.CurrentA)) return EStatus::NonFinite;
        const double Den = 1.0 + DtS * ResistanceOhm / InductanceH;
        if (!Finite(Den) || Den <= 0.0) return EStatus::Overflow;
        const double NewI = (State.CurrentA + DtS * EmfV / InductanceH) / Den;
        if (!Finite(NewI)) return EStatus::NonFinite;
        OutHeatJ = ResistanceOhm * NewI * NewI * DtS;
        State.CurrentA = NewI;
        State.StoredMagneticJ = 0.5 * InductanceH * NewI * NewI;
        return EStatus::Ok;
    }

    struct FDiffusionInput
    {
        double SigmaSPerM = 1.0e6;
        double LengthM = 1.0;
        double OmegaRadPerS = 2.0 * kPi * 50.0;
        double B0T = 1.0;
        int Cells = 200;
        int Steps = 400;
        double DtS = 1.0;
    };

    // 1D CN magnetic diffusion: dB/dt = D d2B/dx2, B(0,t)=B0 sin(omega t), far boundary analytic.
    // Returns max relative error vs analytic skin-depth solution and status.
    inline EStatus RunMagneticDiffusion1D(const FDiffusionInput& In, double& OutMaxRelError)
    {
        if (!CheckDt(In.DtS) || !CheckSigma(In.SigmaSPerM) || In.SigmaSPerM <= 0.0)
            return EStatus::InvalidSigma;
        if (In.Cells < 4 || In.Steps < 1 || !Finite(In.LengthM) || In.LengthM <= 0.0 ||
            !Finite(In.OmegaRadPerS) || In.OmegaRadPerS <= 0.0 || !Finite(In.B0T))
            return EStatus::InvalidArgument;
        const double D = 1.0 / (kMu0 * In.SigmaSPerM);
        const double Delta = std::sqrt(2.0 * D / In.OmegaRadPerS);
        if (!Finite(D) || !Finite(Delta) || Delta <= 0.0) return EStatus::Overflow;
        const int N = In.Cells;
        const double Dx = In.LengthM / N;
        const double Lambda = D * In.DtS / (Dx * Dx);
        if (!Finite(Lambda)) return EStatus::Overflow;
        auto Exact = [&](double X, double T)
        {
            return std::exp(-X / Delta) * std::sin(In.OmegaRadPerS * T - X / Delta);
        };
        std::vector<double> B(N + 1);
        for (int i = 0; i <= N; ++i) B[i] = Exact(i * Dx, 0.0);
        const int Mask = std::min(N, static_cast<int>(std::ceil(3.0 * Delta / Dx)));
        double T = 0.0;
        // bounded: Steps iterations of tridiagonal CN (Thomas)
        std::vector<double> A(N - 1), Diag(N - 1), C(N - 1), R(N - 1), X(N - 1);
        for (int step = 0; step < In.Steps; ++step)
        {
            T += In.DtS;
            for (int k = 0; k < N - 1; ++k) Diag[k] = 1.0 + Lambda;
            for (int k = 0; k < N - 1; ++k) { A[k] = -0.5 * Lambda; C[k] = -0.5 * Lambda; }
            for (int k = 0; k < N - 1; ++k)
            {
                const int i = k + 1;
                R[k] = 0.5 * Lambda * B[i - 1] + (1.0 - Lambda) * B[i] + 0.5 * Lambda * B[i + 1];
            }
            R[0] += 0.5 * Lambda * Exact(0.0, T);
            R[N - 2] += 0.5 * Lambda * Exact(In.LengthM, T);
            for (int k = 1; k < N - 1; ++k)
            {
                const double W = A[k] / Diag[k - 1];
                Diag[k] -= W * C[k - 1];
                R[k] -= W * R[k - 1];
            }
            X[N - 2] = R[N - 2] / Diag[N - 2];
            for (int k = N - 3; k >= 0; --k) X[k] = (R[k] - C[k] * X[k + 1]) / Diag[k];
            B[0] = Exact(0.0, T);
            B[N] = Exact(In.LengthM, T);
            for (int k = 0; k < N - 1; ++k) B[k + 1] = X[k];
        }
        double MaxErr = 0.0;
        for (int i = 0; i <= Mask; ++i)
        {
            const double Err = std::fabs(B[i] - Exact(i * Dx, T));
            MaxErr = std::fmax(MaxErr, Err);
        }
        OutMaxRelError = MaxErr / std::fabs(In.B0T);
        return Finite(OutMaxRelError) ? EStatus::Ok : EStatus::NonFinite;
    }
}
