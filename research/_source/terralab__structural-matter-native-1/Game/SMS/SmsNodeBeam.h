#pragma once

#include "SMS/SmsTypes.h"

#include <utility>
#include <vector>

namespace SmsNative
{
    struct FSmsForceDiag
    {
        double U_el = 0.0;
        double DampRate = 0.0;
        double MaxStrain = 0.0;
        int Broken = 0;
        double E_frac_inc = 0.0;
        double E_plast_inc = 0.0;
        int PlasticEvents = 0;
    };

    struct FSmsNodeBeamState
    {
        double K = 0.0;
        double U_el = 0.0;
        double W_ext = 0.0;
        double E_plast = 0.0;
        double E_frac = 0.0;
        double E_damp = 0.0;
        double MomentumX = 0.0;
        double MomentumY = 0.0;
    };

    enum class ESmsIntegrator : std::uint8_t
    {
        Yoshida4 = 0,
        VelocityVerlet = 1
    };

    class FSmsNodeBeamSystem
    {
    public:
        std::vector<FVec2> X;
        std::vector<FVec2> V;
        std::vector<double> Mass;
        std::vector<char> Fixed;
        std::vector<int> BondA;
        std::vector<int> BondB;
        std::vector<double> L0;
        std::vector<double> LRest;
        std::vector<char> Active;
        double K = 0.0;
        double Damping = 0.0;
        double BreakStrain = 0.0;
        double YieldStrain = 0.0;
        bool bHasBreak = false;
        bool bHasYield = false;
        double E_plast = 0.0;
        double E_frac = 0.0;
        double E_damp = 0.0;
        double W_ext = 0.0;
        int BrokenEvents = 0;
        int PlasticEvents = 0;
        ESmsIntegrator LastIntegrator = ESmsIntegrator::Yoshida4;

        void Init(const std::vector<FVec2>& InNodes, const std::vector<std::pair<int, int>>& InBonds,
            double InK, double NodeMassKg, double InDamping, bool bInBreak, double InBreakStrain,
            bool bInYield, double InYieldStrain, const std::vector<char>* InFixed = nullptr);
        void SetState(const std::vector<FVec2>& InX, const std::vector<FVec2>& InV);
        void ComputeForces(const std::vector<FVec2>& InX, const std::vector<FVec2>& InV,
            std::vector<FVec2>& OutF, FSmsForceDiag& OutDiag) const;
        void ApplyEvents(FSmsForceDiag& OutDiag);
        void StepVerlet(double Dt, FSmsForceDiag& OutDiag);
        void StepYoshida(double Dt, FSmsForceDiag& OutDiag);
        void Step(double Dt, FSmsForceDiag& OutDiag);
        bool CanUseYoshida() const { return Damping == 0.0; }
        FSmsNodeBeamState EnergyState() const;
        double TotalEnergy() const;
        int NFragments() const;

    private:
        std::vector<FVec2> FPrev;
        bool bInitialized = false;
    };

    struct FSmsImpactResult
    {
        bool bOk = false;
        double A_m = 0.0;
        double Dt_s = 0.0;
        double DtFactor = 0.0;
        int Steps = 0;
        double TSim_s = 0.0;
        double VImpact = 0.0;
        double BreakStrain = 0.0;
        double YieldStrain = 0.0;
        double Damping = 0.0;
        int NNodes = 0;
        int NBondsInitial = 0;
        int BondsBroken = 0;
        int PlasticEvents = 0;
        int Fragments = 0;
        std::vector<int> FragmentSizes;
        double E0_J = 0.0;
        double K_J = 0.0;
        double U_el_J = 0.0;
        double E_plast_J = 0.0;
        double E_frac_J = 0.0;
        double E_damp_J = 0.0;
        double E_num_residual_J = 0.0;
        double ClosureRel = 0.0;
        double E_num_over_E0 = 0.0;
        double MomentumXInitial = 0.0;
        double MomentumXFinal = 0.0;
        double MomentumRelError = 0.0;
        double MaxStrain = 0.0;
        std::vector<FVec2> FinalX;
        std::vector<FVec2> FinalV;
        std::vector<double> FinalMass;
        std::vector<std::pair<int, int>> ActiveBonds;
        ESmsIntegrator UsedIntegrator = ESmsIntegrator::Yoshida4;
    };

    FSmsImpactResult SmsRunImpact(double A = 0.02, double VImpact = 150.0, double DtFactor = 1.0,
        int NSteps = 400, double BreakStrain = 0.02, bool bHasYield = false,
        double YieldStrain = 0.005, double Damping = 0.0, double L = 0.4, double H = 0.04,
        double E = 30.0e9, double Rho = 2500.0, double Thickness = 1.0,
        double StrikerFrac = 0.25);
}
