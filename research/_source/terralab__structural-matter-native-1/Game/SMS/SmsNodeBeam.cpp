#include "SMS/SmsNodeBeam.h"
#include "SMS/SmsConnectivity.h"

#include <algorithm>
#include <cmath>

namespace SmsNative
{
    void FSmsNodeBeamSystem::Init(const std::vector<FVec2>& InNodes,
        const std::vector<std::pair<int, int>>& InBonds,
        double InK, double NodeMassKg, double InDamping, bool bInBreak, double InBreakStrain,
        bool bInYield, double InYieldStrain, const std::vector<char>* InFixed)
    {
        X = InNodes;
        const std::size_t N = X.size();
        V.assign(N, FVec2(0.0, 0.0));
        Mass.assign(N, NodeMassKg);
        Fixed.assign(N, 0);
        if (InFixed != nullptr && InFixed->size() == N) Fixed = *InFixed;
        BondA.clear(); BondB.clear(); L0.clear();
        for (const std::pair<int, int>& B : InBonds)
        {
            BondA.push_back(B.first);
            BondB.push_back(B.second);
            const FVec2 D = X[static_cast<std::size_t>(B.second)] - X[static_cast<std::size_t>(B.first)];
            L0.push_back(SmsNorm(D));
        }
        LRest = L0;
        Active.assign(BondA.size(), 1);
        K = InK; Damping = InDamping; BreakStrain = InBreakStrain; YieldStrain = InYieldStrain;
        bHasBreak = bInBreak; bHasYield = bInYield;
        E_plast = 0.0; E_frac = 0.0; E_damp = 0.0; W_ext = 0.0;
        BrokenEvents = 0; PlasticEvents = 0;
        FPrev.assign(N, FVec2(0.0, 0.0));
        bInitialized = false;
        LastIntegrator = CanUseYoshida() ? ESmsIntegrator::Yoshida4 : ESmsIntegrator::VelocityVerlet;
    }

    void FSmsNodeBeamSystem::ComputeForces(const std::vector<FVec2>& InX, const std::vector<FVec2>& InV,
        std::vector<FVec2>& OutF, FSmsForceDiag& OutDiag) const
    {
        const std::size_t N = InX.size();
        OutF.assign(N, FVec2(0.0, 0.0));
        OutDiag = FSmsForceDiag();
        double SumExt2 = 0.0, SumDamp = 0.0, MaxStrain = 0.0;
        for (std::size_t Bi = 0; Bi < BondA.size(); ++Bi)
        {
            if (!Active[Bi]) continue;
            const int I = BondA[Bi], J = BondB[Bi];
            const FVec2 D = InX[static_cast<std::size_t>(J)] - InX[static_cast<std::size_t>(I)];
            const double L = SmsNorm(D);
            if (!(L > 0.0)) continue;
            const FVec2 Nv = D * (1.0 / L);
            const double Ext = L - LRest[Bi];
            const FVec2 Vrel2 = InV[static_cast<std::size_t>(J)] - InV[static_cast<std::size_t>(I)];
            const double VRel = SmsDot(Vrel2, Nv);
            const double Fmag = K * Ext + Damping * VRel;
            SumExt2 += 0.5 * K * Ext * Ext;
            SumDamp += Damping * VRel * VRel;
            const FVec2 Fvec = Nv * Fmag;
            OutF[static_cast<std::size_t>(I)] += Fvec;
            OutF[static_cast<std::size_t>(J)] -= Fvec;
            const double Strain = (L - L0[Bi]) / L0[Bi];
            if (Strain > MaxStrain) MaxStrain = Strain;
        }
        for (std::size_t I = 0; I < N; ++I)
        {
            if (Fixed[I]) OutF[I] = FVec2(0.0, 0.0);
        }
        OutDiag.U_el = SumExt2;
        OutDiag.DampRate = SumDamp;
        OutDiag.MaxStrain = MaxStrain;
    }

    void FSmsNodeBeamSystem::SetState(const std::vector<FVec2>& InX, const std::vector<FVec2>& InV)
    {
        X = InX; V = InV;
        FSmsForceDiag Diag;
        ComputeForces(X, V, FPrev, Diag);
        bInitialized = true;
    }

    void FSmsNodeBeamSystem::ApplyEvents(FSmsForceDiag& OutDiag)
    {
        OutDiag.Broken = 0; OutDiag.E_frac_inc = 0.0; OutDiag.E_plast_inc = 0.0; OutDiag.PlasticEvents = 0;
        std::vector<std::size_t> BActive;
        for (std::size_t Bi = 0; Bi < BondA.size(); ++Bi) if (Active[Bi]) BActive.push_back(Bi);
        if (BActive.empty()) return;
        std::vector<double> L(BActive.size(), 0.0), ExtTotal(BActive.size(), 0.0);
        for (std::size_t P = 0; P < BActive.size(); ++P)
        {
            const std::size_t Bi = BActive[P];
            const FVec2 D = X[static_cast<std::size_t>(BondB[Bi])] - X[static_cast<std::size_t>(BondA[Bi])];
            L[P] = SmsNorm(D);
            ExtTotal[P] = L[P] - LRest[Bi];
        }
        if (bHasYield)
        {
            for (std::size_t P = 0; P < BActive.size(); ++P)
            {
                const std::size_t Bi = BActive[P];
                const double Ey = YieldStrain * L0[Bi];
                if (std::fabs(ExtTotal[P]) > Ey)
                {
                    const double Sign = ExtTotal[P] >= 0.0 ? 1.0 : -1.0;
                    const double PlInc = ExtTotal[P] - Sign * Ey;
                    LRest[Bi] += PlInc;
                    E_plast += std::fabs(K * Ey * PlInc);
                    ++PlasticEvents;
                    ++OutDiag.PlasticEvents;
                    OutDiag.E_plast_inc += std::fabs(K * Ey * PlInc);
                }
            }
        }
        if (bHasBreak)
        {
            for (std::size_t P = 0; P < BActive.size(); ++P)
            {
                const std::size_t Bi = BActive[P];
                const double StrainTotal = (L[P] - L0[Bi]) / L0[Bi];
                if (StrainTotal > BreakStrain)
                {
                    const double Ext = L[P] - LRest[Bi];
                    const double Inc = 0.5 * K * Ext * Ext;
                    E_frac += Inc;
                    OutDiag.E_frac_inc += Inc;
                    Active[Bi] = 0;
                    ++BrokenEvents;
                    ++OutDiag.Broken;
                }
            }
        }
    }

    void FSmsNodeBeamSystem::StepVerlet(double Dt, FSmsForceDiag& OutDiag)
    {
        LastIntegrator = ESmsIntegrator::VelocityVerlet;
        const std::size_t N = X.size();
        if (!bInitialized)
        {
            FSmsForceDiag D;
            ComputeForces(X, V, FPrev, D);
            bInitialized = true;
        }
        std::vector<FVec2> VHalf(N);
        for (std::size_t I = 0; I < N; ++I)
        {
            const FVec2 Aprev = FPrev[I] * (1.0 / Mass[I]);
            VHalf[I] = V[I] + Aprev * (0.5 * Dt);
            X[I] += VHalf[I] * Dt;
        }
        std::vector<FVec2> FNew;
        FSmsForceDiag Diag;
        ComputeForces(X, VHalf, FNew, Diag);
        for (std::size_t I = 0; I < N; ++I)
        {
            const FVec2 Anew = FNew[I] * (1.0 / Mass[I]);
            V[I] = VHalf[I] + Anew * (0.5 * Dt);
        }
        E_damp += Diag.DampRate * Dt;
        FSmsForceDiag Ev;
        ApplyEvents(Ev);
        ComputeForces(X, V, FPrev, Diag);
        Diag.Broken = Ev.Broken;
        Diag.E_frac_inc = Ev.E_frac_inc;
        Diag.E_plast_inc = Ev.E_plast_inc;
        Diag.PlasticEvents = Ev.PlasticEvents;
        OutDiag = Diag;
    }

    void FSmsNodeBeamSystem::StepYoshida(double Dt, FSmsForceDiag& OutDiag)
    {
        LastIntegrator = ESmsIntegrator::Yoshida4;
        const std::size_t N = X.size();
        const double Cbrt2 = std::pow(2.0, 1.0 / 3.0);
        const double W1 = 1.0 / (2.0 - Cbrt2);
        const double W0 = -Cbrt2 / (2.0 - Cbrt2);
        const double C[4] = {0.5 * W1, 0.5 * (W0 + W1), 0.5 * (W0 + W1), 0.5 * W1};
        const double D[3] = {W1, W0, W1};
        for (std::size_t I = 0; I < N; ++I) X[I] += V[I] * (C[0] * Dt);
        FSmsForceDiag DiagLast;
        for (int K = 0; K < 3; ++K)
        {
            std::vector<FVec2> F;
            FSmsForceDiag Diag;
            ComputeForces(X, V, F, Diag);
            for (std::size_t I = 0; I < N; ++I)
            {
                V[I] += F[I] * (D[K] * Dt / Mass[I]);
                X[I] += V[I] * (C[K + 1] * Dt);
            }
            DiagLast = Diag;
        }
        FSmsForceDiag Ev;
        ApplyEvents(Ev);
        std::vector<FVec2> FEnd;
        FSmsForceDiag DiagEnd;
        ComputeForces(X, V, FEnd, DiagEnd);
        FPrev = FEnd;
        DiagLast.Broken = Ev.Broken;
        DiagLast.E_frac_inc = Ev.E_frac_inc;
        DiagLast.E_plast_inc = Ev.E_plast_inc;
        DiagLast.PlasticEvents = Ev.PlasticEvents;
        DiagLast.MaxStrain = DiagEnd.MaxStrain;
        OutDiag = DiagLast;
    }

    void FSmsNodeBeamSystem::Step(double Dt, FSmsForceDiag& OutDiag)
    {
        // Yoshida symmetric composition has negative substeps: it is valid only for the
        // conservative Hamiltonian (no damping force). Irreversible plastic/break events
        // are handled at the step boundary, never inside a negative substep.
        if (CanUseYoshida()) StepYoshida(Dt, OutDiag);
        else StepVerlet(Dt, OutDiag);
    }

    FSmsNodeBeamState FSmsNodeBeamSystem::EnergyState() const
    {
        FSmsNodeBeamState S;
        double U = 0.0;
        for (std::size_t Bi = 0; Bi < BondA.size(); ++Bi)
        {
            if (!Active[Bi]) continue;
            const FVec2 D = X[static_cast<std::size_t>(BondB[Bi])] - X[static_cast<std::size_t>(BondA[Bi])];
            const double Ext = SmsNorm(D) - LRest[Bi];
            U += 0.5 * K * Ext * Ext;
        }
        double Kin = 0.0, Px = 0.0, Py = 0.0;
        for (std::size_t I = 0; I < X.size(); ++I)
        {
            Kin += 0.5 * Mass[I] * SmsDot(V[I], V[I]);
            Px += Mass[I] * V[I].X; Py += Mass[I] * V[I].Y;
        }
        S.K = Kin; S.U_el = U; S.W_ext = W_ext; S.E_plast = E_plast;
        S.E_frac = E_frac; S.E_damp = E_damp; S.MomentumX = Px; S.MomentumY = Py;
        return S;
    }

    double FSmsNodeBeamSystem::TotalEnergy() const
    {
        const FSmsNodeBeamState S = EnergyState();
        return S.K + S.U_el + S.E_plast + S.E_frac + S.E_damp;
    }

    int FSmsNodeBeamSystem::NFragments() const
    {
        std::vector<std::pair<int, int>> ActiveEdges;
        for (std::size_t Bi = 0; Bi < BondA.size(); ++Bi)
        {
            if (Active[Bi]) ActiveEdges.push_back(std::make_pair(BondA[Bi], BondB[Bi]));
        }
        std::vector<int> Labels;
        int NComp = 0;
        SmsComponentsFull(static_cast<int>(X.size()), ActiveEdges, Labels, NComp);
        return NComp;
    }
}
