#include "spf/EddyCurrent.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace spf
{
namespace em
{
namespace
{
constexpr double kSmallX = 0.05;

bool Refuse(EmStatus& OutStatus, const char* Code, const std::string& Message)
{
    OutStatus.bOk = false;
    OutStatus.Code = Code;
    OutStatus.Message = Message;
    return false;
}

bool Ok(EmStatus& OutStatus)
{
    OutStatus.bOk = true;
    OutStatus.Code = "OK";
    OutStatus.Message.clear();
    return true;
}

void SeriesPhiCAvg(double X, double& OutPhi, double& OutCAvg)
{
    double Phi = 0.0;
    double CAvg = 0.0;
    double Sign = 1.0;
    double Power = 1.0;
    double FactN = 1.0;
    for (int N = 0; N < 14; ++N)
    {
        if (N > 0)
        {
            FactN *= static_cast<double>(N);
            Power *= X;
            Sign = -Sign;
        }
        Phi += Sign * Power / (FactN * static_cast<double>(N + 1));
        CAvg += Sign * Power / (FactN * static_cast<double>(N + 1) * static_cast<double>(N + 2));
    }
    OutPhi = Phi;
    OutCAvg = CAvg;
}

void PhiCAvg(double X, double& OutPhi, double& OutCAvg)
{
    if (X < kSmallX)
    {
        SeriesPhiCAvg(X, OutPhi, OutCAvg);
        return;
    }
    const double Alpha = -std::expm1(-X);
    OutPhi = Alpha / X;
    OutCAvg = (X - Alpha) / (X * X);
}

double SeriesQIntegral(double I0, double H, double X)
{
    constexpr int NTerms = 10;
    std::array<double, NTerms + 2> Fact{};
    std::array<double, NTerms + 1> Pw{};
    std::array<double, NTerms + 1> Sign{};
    Fact[0] = 1.0;
    Pw[0] = 1.0;
    Sign[0] = 1.0;
    for (int N = 1; N <= NTerms + 1; ++N)
        Fact[N] = Fact[N - 1] * static_cast<double>(N);
    for (int N = 1; N <= NTerms; ++N)
    {
        Pw[N] = Pw[N - 1] * X;
        Sign[N] = (N % 2 == 0) ? 1.0 : -1.0;
    }
    double J1 = 0.0;
    for (int N = 0; N <= NTerms; ++N)
        J1 += Sign[N] * Pw[N] / (Fact[N + 1] * static_cast<double>(N + 2));
    double J2 = 0.0;
    for (int N = 0; N <= NTerms; ++N)
    {
        const double SN = Sign[N] * Pw[N] / Fact[N + 1];
        for (int M = 0; M <= NTerms; ++M)
        {
            const double SM = Sign[M] * Pw[M] / Fact[M + 1];
            J2 += SN * SM / static_cast<double>(N + M + 3);
        }
    }
    return X * (I0 * I0 + 2.0 * I0 * H * J1 + H * H * J2);
}

double FluxAt(const EddyProtocol& P, double T)
{
    if (P.FluxMode == EEddyFluxMode::Constant) return P.Lambda0Wb;
    if (P.FluxMode == EEddyFluxMode::Ramp) return P.Lambda0Wb + P.LambdaRateWbPerS * T;
    return P.Lambda0Wb + P.LambdaAmpWb * std::sin(P.LambdaOmegaRadS * T + P.LambdaPhaseRad);
}

double EmfMid(const EddyProtocol& P, double TMid)
{
    if (P.FluxMode == EEddyFluxMode::Constant) return 0.0;
    if (P.FluxMode == EEddyFluxMode::Ramp) return -P.LambdaRateWbPerS;
    return -P.LambdaAmpWb * P.LambdaOmegaRadS * std::cos(P.LambdaOmegaRadS * TMid + P.LambdaPhaseRad);
}

double LambdaMotion(const EddyProtocol& P, double Q)
{
    if (P.MotionKind == EEddyMotionKind::Translation) return P.KFluxWbPerUnit * Q;
    return P.LambdaPmWb * std::cos(Q);
}

double DLambdaDqMotion(const EddyProtocol& P, double Q)
{
    if (P.MotionKind == EEddyMotionKind::Translation) return P.KFluxWbPerUnit;
    return -P.LambdaPmWb * std::sin(Q);
}

bool ValidateProtocol(const EddyProtocol& In, EddyProtocol& P, EmStatus& OutStatus)
{
    P = In;
    if (P.bUnsupportedSpatial)
        return Refuse(OutStatus, "REFUSED_UNSUPPORTED_SPATIAL_MODEL",
            "spatial eddy-current/plate/FEM geometry is not modeled; single lumped shorted loop only");
    if (P.Steps < 1 || P.Steps > kEddyMaxSteps)
        return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "steps outside budget [1,max_steps]");
    if (!IsFiniteNumber(P.DtS)) return Refuse(OutStatus, "REFUSED_NONFINITE", "dt_s must be finite");
    if (P.DtS < kEddyDtMinS) return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "dt_s below declared minimum");
    if (P.DtS > kEddyDtMaxS) return Refuse(OutStatus, "REFUSED_DT_STABILITY_LIMIT", "dt_s exceeds declared maximum");
    if (!IsFiniteNumber(P.T0S)) return Refuse(OutStatus, "REFUSED_NONFINITE", "t0_s must be finite");
    if (!IsFiniteNumber(P.LH)) return Refuse(OutStatus, "REFUSED_NONFINITE", "L_H must be finite");
    if (P.LH < kEddyMinInductanceH)
        return Refuse(OutStatus, "REFUSED_INVALID_INDUCTANCE", "L_H must be >= min_inductance_H (near-zero/negative refused)");
    if (P.LH > kEddyMaxAbsInductanceH)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "L_H exceeds declared max");
    if (!IsFiniteNumber(P.RCoilOhm) || !IsFiniteNumber(P.RLoadOhm))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "R_coil_ohm and R_load_ohm must be finite");
    if (P.RCoilOhm < 0.0 || P.RLoadOhm < 0.0)
        return Refuse(OutStatus, "REFUSED_NEGATIVE_RESISTANCE", "R_coil_ohm and R_load_ohm must be >= 0");
    if (P.RCoilOhm > kEddyMaxAbsResistanceOhm || P.RLoadOhm > kEddyMaxAbsResistanceOhm ||
        (P.RCoilOhm + P.RLoadOhm) > 2.0 * kEddyMaxAbsResistanceOhm)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "resistance exceeds declared bound");
    if (!IsFiniteNumber(P.I0)) return Refuse(OutStatus, "REFUSED_NONFINITE", "i0 must be finite");
    if (std::abs(P.I0) > kEddyMaxAbsCurrentA)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "initial current exceeds declared bound");
    const double Wmag0 = 0.5 * P.LH * P.I0 * P.I0;
    if (!IsFiniteNumber(Wmag0) || Wmag0 > kEddyMaxAbsEnergyJ)
        return Refuse(OutStatus, "REFUSED_OVERFLOW", "initial magnetic energy overflow/out of bound");
    if (P.Mode == EEddyMode::TimeFlux)
    {
        if (!IsFiniteNumber(P.Lambda0Wb)) return Refuse(OutStatus, "REFUSED_NONFINITE", "lambda0_Wb must be finite");
        if (std::abs(P.Lambda0Wb) > kEddyMaxAbsFluxWb)
            return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "lambda0_Wb exceeds declared bound");
        if (P.FluxMode == EEddyFluxMode::Ramp)
        {
            if (!IsFiniteNumber(P.LambdaRateWbPerS))
                return Refuse(OutStatus, "REFUSED_NONFINITE", "lambda_rate_Wb_per_s must be finite");
            if (std::abs(P.LambdaRateWbPerS) > kEddyMaxAbsFluxWb)
                return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "lambda_rate exceeds declared bound");
        }
        else if (P.FluxMode == EEddyFluxMode::Sinusoid)
        {
            if (!IsFiniteNumber(P.LambdaAmpWb))
                return Refuse(OutStatus, "REFUSED_NONFINITE", "lambda_amp_Wb must be finite");
            if (std::abs(P.LambdaAmpWb) > kEddyMaxAbsFluxWb)
                return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "lambda_amp exceeds declared bound");
            if (!IsFiniteNumber(P.LambdaOmegaRadS))
                return Refuse(OutStatus, "REFUSED_NONFINITE", "lambda_omega_rad_s must be finite");
            if (std::abs(P.LambdaOmegaRadS) > kEddyMaxAbsOmegaRadS)
                return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "lambda_omega_rad_s exceeds declared bound");
            if (P.DtS * std::abs(P.LambdaOmegaRadS) > kEddySinusoidOmegaDtMax)
                return Refuse(OutStatus, "REFUSED_DT_STABILITY_LIMIT",
                    "dt_s*|omega| exceeds declared sinusoid time-resolution limit");
            if (!IsFiniteNumber(P.LambdaPhaseRad))
                return Refuse(OutStatus, "REFUSED_NONFINITE", "lambda_phase_rad must be finite");
        }
        const double TEnd = P.T0S + static_cast<double>(P.Steps) * P.DtS;
        const double Ts[2] = {P.T0S, TEnd};
        for (double T : Ts)
        {
            const double Lam = FluxAt(P, T);
            if (!IsFiniteNumber(Lam))
                return Refuse(OutStatus, "REFUSED_OVERFLOW", "external flux waveform nonfinite");
            if (std::abs(Lam) > kEddyMaxAbsFluxWb)
                return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "external flux waveform exceeds declared bound");
        }
    }
    else
    {
        if (!IsFiniteNumber(P.Q0)) return Refuse(OutStatus, "REFUSED_NONFINITE", "q0 must be finite");
        if (!IsFiniteNumber(P.QMin) || !IsFiniteNumber(P.QMax) || P.QMin >= P.QMax)
            return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "q_min/q_max finite with q_min < q_max required");
        if (P.Q0 < P.QMin || P.Q0 > P.QMax)
            return Refuse(OutStatus, "REFUSED_OUT_OF_Q_BOUNDS", "initial q0 outside bounds");
        if (!IsFiniteNumber(P.VPrescribed))
            return Refuse(OutStatus, "REFUSED_NONFINITE", "v_prescribed must be finite");
        if (!IsFiniteNumber(P.VMax) || P.VMax <= 0.0)
            return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "v_max must be finite > 0");
        if (std::abs(P.VPrescribed) > P.VMax)
            return Refuse(OutStatus, "REFUSED_SPEED_LIMIT", "prescribed speed exceeds v_max");
        if (P.DtS * std::abs(P.VPrescribed) > kEddyCoordinateStepMax)
            return Refuse(OutStatus, "REFUSED_DT_STABILITY_LIMIT", "dt*|v| exceeds coordinate step bound");
        const double QFinal = P.Q0 + P.VPrescribed * static_cast<double>(P.Steps) * P.DtS;
        if (!IsFiniteNumber(QFinal) || QFinal < P.QMin || QFinal > P.QMax)
            return Refuse(OutStatus, "REFUSED_OUT_OF_Q_BOUNDS", "trajectory leaves declared q bounds");
        if (P.MotionKind == EEddyMotionKind::Translation)
        {
            if (!IsFiniteNumber(P.KFluxWbPerUnit))
                return Refuse(OutStatus, "REFUSED_NONFINITE", "k_flux_Wb_per_unit must be finite");
            if (std::abs(P.KFluxWbPerUnit) > kEddyMaxAbsFluxWb)
                return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "k_flux exceeds declared bound");
            P.LambdaPmWb = 0.0;
        }
        else
        {
            if (!IsFiniteNumber(P.LambdaPmWb))
                return Refuse(OutStatus, "REFUSED_NONFINITE", "lambda_pm_Wb must be finite");
            if (std::abs(P.LambdaPmWb) > kEddyMaxAbsFluxWb)
                return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "lambda_pm exceeds declared bound");
            P.KFluxWbPerUnit = 0.0;
        }
        if (std::abs(LambdaMotion(P, P.Q0)) > kEddyMaxAbsFluxWb ||
            std::abs(LambdaMotion(P, QFinal)) > kEddyMaxAbsFluxWb)
            return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "external motion flux linkage exceeds declared bound");
    }
    return Ok(OutStatus);
}
} // namespace

bool EddyExactConstantEmfStep(double L, double RTotal, double I0, double E, double Dt,
    EddyExactStep& OutStep, EmStatus& OutStatus)
{
    OutStep = EddyExactStep{};
    if (!IsFiniteNumber(L) || !IsFiniteNumber(RTotal) || !IsFiniteNumber(I0) ||
        !IsFiniteNumber(E) || !IsFiniteNumber(Dt) || L <= 0.0 || RTotal < 0.0 || Dt <= 0.0)
        return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "invalid exact step arguments");
    const double F = E * Dt / L;
    if (RTotal == 0.0)
    {
        const double I1 = I0 + F;
        const double Avg = 0.5 * (I0 + I1);
        OutStep.IAfterA = I1;
        OutStep.AverageIA = Avg;
        OutStep.IntegralIDtAs = Avg * Dt;
        OutStep.QTotalJ = 0.0;
        OutStep.XOverTau = 0.0;
        OutStep.Phi = 1.0;
        OutStep.CAvg = 0.5;
        return Ok(OutStatus);
    }
    const double X = RTotal * Dt / L;
    if (!IsFiniteNumber(X)) return Refuse(OutStatus, "REFUSED_OVERFLOW", "R*dt/L overflow");
    const double ExpNeg = std::exp(-X);
    double Phi = 0.0, CAvg = 0.0;
    PhiCAvg(X, Phi, CAvg);
    const double I1 = I0 * ExpNeg + F * Phi;
    const double Avg = I0 * Phi + F * CAvg;
    double QOverL = 0.0;
    if (X < kSmallX)
    {
        const double H = F - X * I0;
        QOverL = SeriesQIntegral(I0, H, X);
    }
    else
    {
        const double Alpha = -std::expm1(-X);
        const double Beta = -std::expm1(-2.0 * X);
        const double IInf = F / X;
        const double G = I0 - IInf;
        QOverL = IInf * IInf * X + 2.0 * IInf * G * Alpha + 0.5 * G * G * Beta;
    }
    OutStep.IAfterA = I1;
    OutStep.AverageIA = Avg;
    OutStep.IntegralIDtAs = Avg * Dt;
    OutStep.QTotalJ = L * QOverL;
    OutStep.XOverTau = X;
    OutStep.Phi = Phi;
    OutStep.CAvg = CAvg;
    if (!IsFiniteNumber(I1) || !IsFiniteNumber(Avg) || !IsFiniteNumber(OutStep.IntegralIDtAs) ||
        !IsFiniteNumber(OutStep.QTotalJ))
        return Refuse(OutStatus, "REFUSED_OVERFLOW", "exact step result nonfinite");
    return Ok(OutStatus);
}

bool SimulateEddyCurrent(const EddyProtocol& ProtocolIn, EddyResult& OutResult, EmStatus& OutStatus)
{
    OutResult = EddyResult{};
    EddyProtocol P;
    if (!ValidateProtocol(ProtocolIn, P, OutStatus))
    {
        OutResult.StatusCode = OutStatus.Code;
        OutResult.Reason = OutStatus.Message;
        return false;
    }
    const double L = P.LH, Rc = P.RCoilOhm, Rl = P.RLoadOhm, Rt = Rc + Rl;
    const double Dt = P.DtS;
    const int Steps = P.Steps;
    double I = P.I0;
    double Q = (P.Mode == EEddyMode::PrescribedMotion) ? P.Q0 : 0.0;
    double Tau = P.T0S;
    double WmagPrev = 0.5 * L * I * I;
    const double Wmag0 = WmagPrev;
    double CumQc = 0.0, CumQl = 0.0, CumWsrc = 0.0, CumWmech = 0.0;
    double CumDWmag = 0.0, CumImp = 0.0, MaxStepRes = 0.0;
    int ActiveSteps = 0, IdleSteps = 0;
    for (int K = 0; K < Steps; ++K)
    {
        const double TStart = Tau;
        const double TEnd = Tau + Dt;
        const double TMid = Tau + 0.5 * Dt;
        double E = 0.0, LamBefore = 0.0, LamAfter = 0.0, QB = 0.0, QA = 0.0, DLamDq = 0.0;
        if (P.Mode == EEddyMode::TimeFlux)
        {
            E = EmfMid(P, TMid);
            LamBefore = FluxAt(P, TStart);
            LamAfter = FluxAt(P, TEnd);
        }
        else
        {
            QB = Q;
            const double QMid = Q + 0.5 * P.VPrescribed * Dt;
            QA = Q + P.VPrescribed * Dt;
            if (QA < P.QMin || QA > P.QMax)
            {
                OutResult.StatusCode = "REFUSED_OUT_OF_Q_BOUNDS";
                return Refuse(OutStatus, "REFUSED_OUT_OF_Q_BOUNDS", "prescribed coordinate left declared bounds");
            }
            DLamDq = DLambdaDqMotion(P, QMid);
            E = -DLamDq * P.VPrescribed;
            LamBefore = LambdaMotion(P, QB);
            LamAfter = LambdaMotion(P, QA);
        }
        if (!IsFiniteNumber(E) || !IsFiniteNumber(LamBefore) || !IsFiniteNumber(LamAfter))
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "step excitation evaluation nonfinite");
        }
        if (std::abs(LamBefore) > kEddyMaxAbsFluxWb || std::abs(LamAfter) > kEddyMaxAbsFluxWb)
        {
            OutResult.StatusCode = "REFUSED_NUMERIC_DOMAIN";
            return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "external flux exceeds declared bound");
        }
        EddyExactStep St;
        if (!EddyExactConstantEmfStep(L, Rt, I, E, Dt, St, OutStatus))
        {
            OutResult.StatusCode = OutStatus.Code;
            OutResult.Reason = OutStatus.Message;
            return false;
        }
        const double INew = St.IAfterA, AvgI = St.AverageIA, IntIDt = St.IntegralIDtAs;
        if (std::abs(INew) > kEddyMaxAbsCurrentA)
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "current exceeded declared bound");
        }
        if (St.QTotalJ < 0.0)
        {
            OutResult.StatusCode = "REFUSED_NUMERIC_DOMAIN";
            return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "exact Joule integral became negative");
        }
        const double WmagNew = 0.5 * L * INew * INew;
        if (!IsFiniteNumber(WmagNew) || std::abs(WmagNew) > kEddyMaxAbsEnergyJ)
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "magnetic energy overflow/out of bound");
        }
        const double DWmag = WmagNew - WmagPrev;
        double Qc = 0.0, Ql = 0.0;
        if (Rt != 0.0)
        {
            Qc = St.QTotalJ * (Rc / Rt);
            Ql = St.QTotalJ * (Rl / Rt);
            if (Rc == 0.0) Qc = 0.0;
            if (Rl == 0.0) Ql = 0.0;
        }
        const double WExt = E * IntIDt;
        double Wsrc = 0.0, Wmech = 0.0, ForceEm = 0.0, Impulse = 0.0;
        if (P.Mode == EEddyMode::TimeFlux)
        {
            Wsrc = WExt;
        }
        else
        {
            Wmech = WExt;
            ForceEm = DLamDq * AvgI;
            Impulse = DLamDq * IntIDt;
        }
        const double Residual = Wsrc + Wmech - (DWmag + Qc + Ql);
        const double Scale = std::max({1.0, std::abs(Wsrc), std::abs(Wmech), std::abs(DWmag),
            std::abs(Qc), std::abs(Ql)});
        const double Tol = kEddyEnergyResidualAbsTolJ + kEddyEnergyResidualScaleRelTol * Scale;
        for (double X : {Qc, Ql, Wsrc, Wmech, Residual, DWmag, Impulse, ForceEm})
            if (!IsFiniteNumber(X))
            {
                OutResult.StatusCode = "REFUSED_OVERFLOW";
                return Refuse(OutStatus, "REFUSED_OVERFLOW", "energy ledger overflowed");
            }
        if (std::abs(Residual) > Tol)
        {
            OutResult.StatusCode = "REFUSED_ENERGY_LEDGER_RESIDUAL";
            return Refuse(OutStatus, "REFUSED_ENERGY_LEDGER_RESIDUAL", "per-step energy ledger residual exceeded tolerance");
        }
        MaxStepRes = std::max(MaxStepRes, std::abs(Residual));
        CumQc += Qc; CumQl += Ql; CumWsrc += Wsrc; CumWmech += Wmech;
        CumDWmag += DWmag; CumImp += Impulse;
        for (double V : {CumQc, CumQl, CumWsrc, CumWmech, CumDWmag})
            if (!IsFiniteNumber(V) || std::abs(V) > kEddyMaxAbsEnergyJ)
            {
                OutResult.StatusCode = "REFUSED_OVERFLOW";
                return Refuse(OutStatus, "REFUSED_OVERFLOW", "cumulative ledger overflow/out of bound");
            }
        if (!IsFiniteNumber(CumImp))
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "cumulative impulse overflow");
        }
        const double LamTotal = L * INew + LamAfter;
        if (!IsFiniteNumber(LamTotal) || std::abs(LamTotal) > kEddyMaxAbsFluxWb)
        {
            OutResult.StatusCode = "REFUSED_NUMERIC_DOMAIN";
            return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "total flux linkage exceeds declared bound");
        }
        const bool Active = (I != 0.0 || INew != 0.0 || E != 0.0 ||
            (P.Mode == EEddyMode::PrescribedMotion && P.VPrescribed != 0.0 && DLamDq != 0.0));
        if (Active) ++ActiveSteps; else ++IdleSteps;
        EddyStepView SV;
        SV.Step = K; SV.TStartS = TStart; SV.TEndS = TEnd;
        SV.EmfUsedV = E; SV.AverageCurrentA = AvgI;
        SV.IBeforeA = I; SV.IAfterA = INew;
        SV.LambdaExtBeforeWb = LamBefore; SV.LambdaExtAfterWb = LamAfter;
        SV.QBefore = QB; SV.QAfter = QA;
        SV.WmagBeforeJ = WmagPrev; SV.WmagAfterJ = WmagNew;
        SV.DeltaWmagJ = DWmag; SV.QCoilJ = Qc; SV.QLoadJ = Ql; SV.QTotalJ = Qc + Ql;
        SV.WSourceJ = Wsrc; SV.ExternalMechanicalWorkInputJ = Wmech;
        SV.ExternalMechanicalWorkOutputJ = -Wmech;
        SV.ForceEm = ForceEm; SV.ImpulseEm = Impulse;
        SV.EnergyResidualJ = Residual; SV.FluxLinkageTotalWb = LamTotal;
        SV.XOverTau = St.XOverTau; SV.bActiveEvent = Active;
        OutResult.Steps.push_back(SV);
        I = INew;
        if (P.Mode == EEddyMode::PrescribedMotion) Q = QA;
        WmagPrev = WmagNew;
        Tau = TEnd;
    }
    const double DeltaWmagTot = WmagPrev - Wmag0;
    const double CumResidual = CumWsrc + CumWmech - (DeltaWmagTot + CumQc + CumQl);
    const double ScaleTot = std::max({1.0, std::abs(CumWsrc), std::abs(CumWmech),
        std::abs(DeltaWmagTot), std::abs(CumQc), std::abs(CumQl)});
    if (std::abs(CumResidual) > kEddyEnergyResidualAbsTolJ + kEddyEnergyResidualScaleRelTol * ScaleTot)
    {
        OutResult.StatusCode = "REFUSED_ENERGY_LEDGER_RESIDUAL";
        return Refuse(OutStatus, "REFUSED_ENERGY_LEDGER_RESIDUAL", "cumulative energy ledger residual exceeded tolerance");
    }
    const double LamExtFinal = (P.Mode == EEddyMode::TimeFlux) ? FluxAt(P, Tau) : LambdaMotion(P, Q);
    OutResult.bOk = true;
    OutResult.StatusCode = "OK";
    OutResult.StepsCompleted = Steps;
    OutResult.TFinalS = Tau;
    OutResult.FinalCurrentA = I;
    OutResult.FinalQ = Q;
    OutResult.FinalVelocity = (P.Mode == EEddyMode::PrescribedMotion) ? P.VPrescribed : 0.0;
    OutResult.FinalLambdaExtWb = LamExtFinal;
    OutResult.FinalFluxLinkageTotalWb = L * I + LamExtFinal;
    OutResult.FinalWmagJ = WmagPrev;
    OutResult.DeltaWmagJ = DeltaWmagTot;
    OutResult.QCoilTotalJ = CumQc;
    OutResult.QLoadTotalJ = CumQl;
    OutResult.QTotalLossJ = CumQc + CumQl;
    OutResult.WSourceTotalJ = CumWsrc;
    OutResult.WFieldSourceTotalJ = CumWsrc;
    OutResult.ExternalMechanicalWorkInputJ = CumWmech;
    OutResult.ExternalMechanicalWorkOutputJ = -CumWmech;
    OutResult.WMechOutByFieldTotalJ = -CumWmech;
    OutResult.EnergyResidualJ = CumResidual;
    OutResult.MaxStepEnergyResidualJ = MaxStepRes;
    OutResult.CompensationJ = 0.0;
    OutResult.ImpulseEmTotal = CumImp;
    OutResult.ExternalActuatorConstraintImpulse = (P.Mode == EEddyMode::PrescribedMotion) ? -CumImp : 0.0;
    OutResult.AnchoredFieldHolderReactionImpulse = (P.Mode == EEddyMode::PrescribedMotion) ? -CumImp : 0.0;
    OutResult.bLosslessR0 = (Rc == 0.0 && Rl == 0.0);
    OutResult.bQCoilExactZeroR0 = (Rc == 0.0);
    OutResult.bQLoadExactZeroR0 = (Rl == 0.0);
    OutResult.bClosedIsolatedSystem = false;
    OutResult.bClosedIsolatedAngularMomentumClaimed = false;
    OutResult.ActiveSteps = ActiveSteps;
    OutResult.IdleSteps = IdleSteps;
    return Ok(OutStatus);
}
} // namespace em
} // namespace spf
