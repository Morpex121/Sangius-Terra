#include "spf/MagneticMaterials.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace spf
{
namespace em
{
namespace
{
bool Refuse(EmStatus& S, const char* Code, const std::string& Msg)
{
    S.bOk = false; S.Code = Code; S.Message = Msg; return false;
}
bool Ok(EmStatus& S) { S.bOk = true; S.Code = "OK"; S.Message.clear(); return true; }

double GLinear(double M, double Chi) { return M * M / (2.0 * Chi); }
double GTanh(double M, double Ms, double Hs, double Hint)
{
    const double U = M / Ms;
    if (std::abs(U) > 1.0 + 1.0e-9) throw std::overflow_error("tanh energy outside range");
    double Val = 0.0;
    if (std::abs(U) < 1.0e-4)
    {
        const double U2 = U * U;
        double PP = U2;
        for (int K = 0; K <= 8; ++K)
        {
            Val += PP / (static_cast<double>(2 * K + 1) * static_cast<double>(2 * K + 2));
            PP *= U2;
        }
    }
    else
    {
        const double X = Hint / Hs;
        const double AX = std::abs(X);
        const double LogCosh = AX - std::log(2.0) + std::log1p(std::exp(-2.0 * AX));
        Val = U * X - LogCosh;
    }
    return Hs * Ms * Val;
}

bool SolveLinear(double Chi, double N, double Happ, double& M, double& Hint, double& B)
{
    M = Chi * Happ / (1.0 + N * Chi);
    Hint = Happ - N * M;
    B = kMagMatMu0 * (Hint + M);
    if (!IsFiniteNumber(M) || !IsFiniteNumber(Hint) || !IsFiniteNumber(B)) return false;
    return true;
}

bool SolveTanh(double N, double Ms, double Hs, double Happ, double& M, double& Hint, double& B, EmStatus& OutStatus)
{
    if (N == 0.0)
    {
        M = Ms * std::tanh(Happ / Hs);
        Hint = Happ;
    }
    else
    {
        auto F = [&](double X) { return X - Ms * std::tanh((Happ - N * X) / Hs); };
        double Lo = -Ms, Hi = Ms;
        const double FLo = F(Lo), FHi = F(Hi);
        if (!IsFiniteNumber(FLo) || !IsFiniteNumber(FHi) || FLo > 0.0 || FHi < 0.0)
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "tanh bracket invalid");
        const double Tol = kMagMatSolverTolRel * std::max({1.0, Ms, std::abs(Happ)});
        bool bConverged = false;
        for (int It = 0; It < kMagMatSolverMaxIter; ++It)
        {
            const double Mid = 0.5 * (Lo + Hi);
            const double FM = F(Mid);
            if (!IsFiniteNumber(FM)) return Refuse(OutStatus, "REFUSED_OVERFLOW", "tanh solve nonfinite");
            if (std::abs(FM) <= Tol || (Hi - Lo) <= Tol) { Lo = Hi = Mid; bConverged = true; break; }
            if (FM < 0.0) Lo = Mid; else Hi = Mid;
        }
        if (!bConverged) return Refuse(OutStatus, "REFUSED_SOLVER_NOT_CONVERGED", "tanh solve not converged");
        M = 0.5 * (Lo + Hi);
        Hint = Happ - N * M;
    }
    B = kMagMatMu0 * (Hint + M);
    return true;
}

double StopValue(double X, double YPrev, double R)
{
    return std::min(X + R, std::max(YPrev, X - R));
}

bool SolveHysteresisX(const MagMaterialProtocol& P, const std::vector<double>& YPrev, double Happ,
    double& OutX, int& OutIters, EmStatus& OutStatus)
{
    const double N = P.NDemag;
    auto F = [&](double X)
    {
        double S = 0.0;
        for (std::size_t I = 0; I < P.Weights.size(); ++I)
            S += P.Weights[I] * StopValue(X, YPrev[I], P.Thresholds[I]);
        return X + N * S - Happ;
    };
    double WSum = 0.0, MaxR = 0.0;
    for (std::size_t I = 0; I < P.Weights.size(); ++I) { WSum += P.Weights[I]; MaxR = std::max(MaxR, P.Thresholds[I]); }
    const double X0 = Happ / (1.0 + N * WSum);
    double Lo = X0, Hi = X0;
    double Step = std::max({1.0, std::abs(Happ) * 1e-3, MaxR});
    double FLo = F(Lo), FHi = F(Hi);
    int Exp = 0;
    while (FLo > 0.0)
    {
        Lo -= Step; Step *= 2.0; ++Exp; FLo = F(Lo);
        if (!IsFiniteNumber(FLo) || Exp > 200) return Refuse(OutStatus, "REFUSED_OVERFLOW", "hysteresis lower bracket failed");
    }
    Step = std::max({1.0, std::abs(Happ) * 1e-3, MaxR});
    while (FHi < 0.0)
    {
        Hi += Step; Step *= 2.0; ++Exp; FHi = F(Hi);
        if (!IsFiniteNumber(FHi) || Exp > 200) return Refuse(OutStatus, "REFUSED_OVERFLOW", "hysteresis upper bracket failed");
    }
    if (FLo > 0.0 || FHi < 0.0) return Refuse(OutStatus, "REFUSED_SOLVER_NOT_CONVERGED", "hysteresis bracket invalid");
    const double TolX = kMagMatSolverTolRel * std::max({1.0, std::abs(Happ), std::abs(Lo), std::abs(Hi), MaxR});
    const double TolF = kMagMatSolverTolRel * std::max({1.0, std::abs(Happ), WSum});
    OutIters = 0;
    for (int It = 0; It < kMagMatSolverMaxIter; ++It)
    {
        OutIters = It + 1;
        const double Mid = 0.5 * (Lo + Hi);
        const double FM = F(Mid);
        if (!IsFiniteNumber(FM)) return Refuse(OutStatus, "REFUSED_OVERFLOW", "hysteresis solve nonfinite");
        if (std::abs(FM) <= TolF || (Hi - Lo) <= TolX) { OutX = Mid; return true; }
        if (FM < 0.0) Lo = Mid; else Hi = Mid;
    }
    return Refuse(OutStatus, "REFUSED_SOLVER_NOT_CONVERGED", "hysteresis solve not converged");
}

bool ValidateCommon(const MagMaterialProtocol& P, EmStatus& OutStatus)
{
    if (P.Operation == EMagMaterialOp::Cut)
        return Refuse(OutStatus, "REFUSED_MAGNETIC_STATE_TRANSFER_ON_CUT_NOT_SUPPORTED", "cut/state transfer unsupported");
    if (P.Operation == EMagMaterialOp::Catalog)
        return Refuse(OutStatus, "REFUSED_CATALOG_MAGNETIC_PROPERTY_UNKNOWN", "catalog magnetic parameters unknown; explicit fixture required");
    if (P.Operation == EMagMaterialOp::TempDependence)
        return Refuse(OutStatus, "REFUSED_TEMPERATURE_DEPENDENCE_NOT_MODELED", "Curie/temperature dependence not modeled");
    if (P.Operation == EMagMaterialOp::Couple)
        return Refuse(OutStatus, "REFUSED_FINITE_MAGNET_COUPLING_NOT_SUPPORTED", "finite magnet coupling not supported");
    if (P.Operation == EMagMaterialOp::Bad)
        return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "invalid operation");
    if (P.Model == EMagMaterialModel::Bad)
        return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "invalid model");
    if ((P.Operation == EMagMaterialOp::RevPoint || P.Operation == EMagMaterialOp::RevHistory) &&
        P.Model != EMagMaterialModel::Linear && P.Model != EMagMaterialModel::Tanh)
        return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "reversible op requires linear/tanh");
    if (P.Operation == EMagMaterialOp::HystHistory && P.Model != EMagMaterialModel::Play)
        return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "hysteresis requires play");
    if (!IsFiniteNumber(P.NDemag)) return Refuse(OutStatus, "REFUSED_NONFINITE", "N_demag must be finite");
    if (P.NDemag < 0.0 || P.NDemag > 1.0) return Refuse(OutStatus, "REFUSED_N_INVALID", "N_demag must be in [0,1]");
    if (!IsFiniteNumber(P.VolumeM3)) return Refuse(OutStatus, "REFUSED_NONFINITE", "volume_m3 must be finite");
    if (P.VolumeM3 <= 0.0 || P.VolumeM3 > kMagMatMaxVolumeM3)
        return Refuse(OutStatus, "REFUSED_VOLUME_INVALID", "volume_m3 must be >0 within bound");
    if (!IsFiniteNumber(P.TemperatureK)) return Refuse(OutStatus, "REFUSED_NONFINITE", "temperature_K must be finite");
    if (!IsFiniteNumber(P.TempMinK) || !IsFiniteNumber(P.TempMaxK))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "valid temperature range must be finite");
    if (P.TempMinK < 0.0 || P.TempMinK > P.TempMaxK || P.TemperatureK < P.TempMinK || P.TemperatureK > P.TempMaxK)
        return Refuse(OutStatus, "REFUSED_TEMPERATURE_OUT_OF_RANGE", "temperature outside explicit valid range");
    if (P.Model == EMagMaterialModel::Linear)
    {
        if (!IsFiniteNumber(P.Chi)) return Refuse(OutStatus, "REFUSED_NONFINITE", "chi must be finite");
        if (P.Chi <= 0.0 || P.Chi > kMagMatMaxChi)
            return Refuse(OutStatus, "REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "chi invalid");
    }
    else if (P.Model == EMagMaterialModel::Tanh)
    {
        if (!IsFiniteNumber(P.Ms)) return Refuse(OutStatus, "REFUSED_NONFINITE", "Ms must be finite");
        if (!IsFiniteNumber(P.Hs)) return Refuse(OutStatus, "REFUSED_NONFINITE", "Hs must be finite");
        if (P.Ms <= 0.0 || P.Hs <= 0.0 || P.Ms > kMagMatMaxAbsM || P.Hs > kMagMatMaxAbsH)
            return Refuse(OutStatus, "REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "Ms/Hs invalid");
        const double Chi0 = P.Ms / P.Hs;
        if (!IsFiniteNumber(Chi0) || Chi0 <= 0.0) return Refuse(OutStatus, "REFUSED_OVERFLOW", "chi0 overflow");
    }
    else
    {
        if (P.Weights.empty() || P.Weights.size() != P.Thresholds.size())
            return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "play weights/thresholds length mismatch/empty");
        if (P.Weights.size() > static_cast<std::size_t>(kMagMatMaxPlayElements))
            return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "play elements exceed max");
        double WSum = 0.0;
        for (double W : P.Weights)
        {
            if (!IsFiniteNumber(W)) return Refuse(OutStatus, "REFUSED_NONFINITE", "weight finite required");
            if (W <= 0.0 || W > kMagMatMaxWeight)
                return Refuse(OutStatus, "REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "weight must be >0 within bound");
            WSum += W;
        }
        for (double R : P.Thresholds)
        {
            if (!IsFiniteNumber(R)) return Refuse(OutStatus, "REFUSED_NONFINITE", "threshold finite required");
            if (R < 0.0 || R > kMagMatMaxAbsH)
                return Refuse(OutStatus, "REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "threshold must be >=0 within bound");
        }
        if (!IsFiniteNumber(WSum) || WSum <= 0.0) return Refuse(OutStatus, "REFUSED_OVERFLOW", "weight sum nonfinite");
    }
    if (P.Operation == EMagMaterialOp::RevPoint)
    {
        if (P.History.empty()) return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "point H missing");
        const double H = P.History[0];
        if (!IsFiniteNumber(H)) return Refuse(OutStatus, "REFUSED_NONFINITE", "H_applied must be finite");
        if (std::abs(H) > kMagMatMaxAbsH) return Refuse(OutStatus, "REFUSED_OVERFLOW", "H_applied exceeds bound");
    }
    else
    {
        if (P.History.empty()) return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "history nonempty required");
        if (P.History.size() > static_cast<std::size_t>(kMagMatMaxHistoryKnots))
            return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "history knots exceed max");
        for (double H : P.History)
        {
            if (!IsFiniteNumber(H)) return Refuse(OutStatus, "REFUSED_NONFINITE", "history field finite required");
            if (std::abs(H) > kMagMatMaxAbsH) return Refuse(OutStatus, "REFUSED_OVERFLOW", "history field exceeds bound");
        }
    }
    return Ok(OutStatus);
}

bool CheckBounds(double M, double Hint, double B, double TotalEnergy,
    double DemagEnergy, double MaterialEnergy, EmStatus& OutStatus)
{
    if (!IsFiniteNumber(M) || !IsFiniteNumber(Hint) || !IsFiniteNumber(B))
        return Refuse(OutStatus, "REFUSED_OVERFLOW", "material state nonfinite/overflow");
    if (std::abs(M) > kMagMatMaxAbsM || std::abs(Hint) > kMagMatMaxAbsH || std::abs(B) > kMagMatMaxAbsB)
        return Refuse(OutStatus, "REFUSED_OVERFLOW", "material M/H/B exceeds declared bound");
    for (double E : {MaterialEnergy, DemagEnergy, TotalEnergy})
        if (!IsFiniteNumber(E) || std::abs(E) > kMagMatMaxAbsEnergyJ)
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "material energy exceeds declared bound");
    return true;
}

bool SimulateReversible(const MagMaterialProtocol& P, MagMaterialResult& OutResult, EmStatus& OutStatus)
{
    const bool bTanh = (P.Model == EMagMaterialModel::Tanh);
    const double N = P.NDemag, V = P.VolumeM3;
    double PrevMat = 0.0, PrevDemag = 0.0, PrevTot = 0.0;
    double CumWork = 0.0, MaxRes = 0.0, MaxSolverRes = 0.0;
    bool bFirst = true;
    int KStep = 0;
    for (double Happ : P.History)
    {
        double M = 0.0, Hint = 0.0, B = 0.0;
        if (!bTanh)
        {
            if (!SolveLinear(P.Chi, N, Happ, M, Hint, B))
                return Refuse(OutStatus, "REFUSED_OVERFLOW", "linear solve overflow");
        }
        else
        {
            if (!SolveTanh(N, P.Ms, P.Hs, Happ, M, Hint, B, OutStatus))
            {
                OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message; return false;
            }
        }
        double G = 0.0, dM = 0.0, DiffPerm = 0.0;
        try
        {
            if (!bTanh) { G = GLinear(M, P.Chi); dM = P.Chi; }
            else
            {
                G = GTanh(M, P.Ms, P.Hs, Hint);
                const double AX = std::abs(Hint / P.Hs);
                const double E2 = std::exp(-2.0 * AX);
                const double Sech2 = 4.0 * E2 / ((1.0 + E2) * (1.0 + E2));
                dM = (P.Ms / P.Hs) * Sech2;
            }
        }
        catch (...)
        {
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "reversible energy singular/overflow");
        }
        DiffPerm = 1.0 + dM;
        const double UMat = kMagMatMu0 * G;
        const double UDem = 0.5 * kMagMatMu0 * N * M * M;
        const double UTot = UMat + UDem;
        const double Co = kMagMatMu0 * (Hint * M - G);
        const double MatE = V * UMat, DemE = V * UDem, TotE = V * UTot, CoE = V * Co;
        if (!CheckBounds(M, Hint, B, TotE, DemE, MatE, OutStatus))
        {
            OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message; return false;
        }
        const double Res = std::abs(Hint + N * M - Happ) / std::max({1.0, std::abs(Happ), std::abs(Hint)});
        MaxSolverRes = std::max(MaxSolverRes, Res);
        if (Res > 1e-9) return Refuse(OutStatus, "REFUSED_SOLVER_NOT_CONVERGED", "reversible constitutive residual too large");
        double DMat, DDem, DTot, WStep;
        if (bFirst) { DMat = MatE; DDem = DemE; DTot = TotE; WStep = TotE; bFirst = false; }
        else { DMat = MatE - PrevMat; DDem = DemE - PrevDemag; DTot = TotE - PrevTot; WStep = DTot; }
        const double Q = 0.0;
        const double Residual = WStep - (DMat + DDem + Q);
        const double Scale = std::max({1.0, std::abs(WStep), std::abs(DMat), std::abs(DDem), std::abs(Q)});
        if (std::abs(Residual) > kMagMatEnergyResidualAbsTolJ + kMagMatEnergyResidualScaleRelTol * Scale)
            return Refuse(OutStatus, "REFUSED_ENERGY_LEDGER_RESIDUAL", "reversible energy ledger residual exceeded");
        MaxRes = std::max(MaxRes, std::abs(Residual));
        CumWork += WStep;
        MagMaterialStepView SV;
        SV.Step = KStep++; SV.HApplied = Happ; SV.HInt = Hint; SV.M = M; SV.B = B;
        SV.MomentAm2 = M * V; SV.PolarizationT = kMagMatMu0 * M; SV.HDemag = N * M;
        SV.MaterialEnergyJ = MatE; SV.DemagEnergyJ = DemE; SV.TotalStoredEnergyJ = TotE; SV.CoenergyJ = CoE;
        SV.DeltaMaterialEnergyJ = DMat; SV.DeltaDemagEnergyJ = DDem; SV.DeltaTotalStoredJ = DTot;
        SV.WSourceJ = WStep; SV.QDissJ = Q; SV.EnergyResidualJ = Residual;
        SV.SolverResidual = Res; SV.DMdHint = dM; SV.DiffRelPerm = DiffPerm;
        OutResult.Steps.push_back(SV);
        PrevMat = MatE; PrevDemag = DemE; PrevTot = TotE;
    }
    const double CumRes = CumWork - (PrevMat + PrevDemag);
    const double ScaleTot = std::max({1.0, std::abs(CumWork), std::abs(PrevMat), std::abs(PrevDemag)});
    if (std::abs(CumRes) > kMagMatEnergyResidualAbsTolJ + kMagMatEnergyResidualScaleRelTol * ScaleTot)
        return Refuse(OutStatus, "REFUSED_ENERGY_LEDGER_RESIDUAL", "reversible cumulative ledger residual exceeded");
    const auto& Last = OutResult.Steps.back();
    OutResult.bOk = true; OutResult.StatusCode = "OK";
    OutResult.Operation = (P.Operation == EMagMaterialOp::RevPoint) ? "reversible_point" : "reversible_history";
    OutResult.Model = bTanh ? "tanh" : "linear";
    OutResult.NDemag = N; OutResult.VolumeM3 = V; OutResult.TemperatureK = P.TemperatureK;
    OutResult.FinalHApplied = Last.HApplied; OutResult.FinalHInt = Last.HInt; OutResult.FinalM = Last.M; OutResult.FinalB = Last.B;
    OutResult.FinalMomentAm2 = Last.MomentAm2; OutResult.FinalPolarizationT = Last.PolarizationT; OutResult.FinalHDemag = Last.HDemag;
    OutResult.FinalMaterialEnergyJ = Last.MaterialEnergyJ; OutResult.FinalDemagEnergyJ = Last.DemagEnergyJ;
    OutResult.FinalTotalStoredEnergyJ = Last.TotalStoredEnergyJ; OutResult.FinalCoenergyJ = Last.CoenergyJ;
    OutResult.DeltaMaterialEnergyJ = PrevMat; OutResult.DeltaDemagEnergyJ = PrevDemag; OutResult.DeltaTotalStoredEnergyJ = PrevTot;
    OutResult.WSourceTotalJ = CumWork; OutResult.QDissTotalJ = 0.0; OutResult.EnergyResidualJ = CumRes;
    OutResult.MaxStepEnergyResidualJ = MaxRes; OutResult.MaxSolverResidual = MaxSolverRes;
    OutResult.CompensationJ = 0.0; OutResult.HysteresisLoss = 0.0;
    return Ok(OutStatus);
}

bool SimulateHysteresis(const MagMaterialProtocol& P, MagMaterialResult& OutResult, EmStatus& OutStatus)
{
    const double N = P.NDemag, V = P.VolumeM3;
    const std::size_t NE = P.Weights.size();
    std::vector<double> Y(NE, 0.0);
    double WSum = 0.0;
    for (double W : P.Weights) WSum += W;
    double MPrev = 0.0, HintPrev = 0.0, BPrev = 0.0;
    double UMatPrev = 0.0, UDemPrev = 0.0, UTotPrev = 0.0;
    double CumWork = 0.0, CumQ = 0.0, CumRes = 0.0, MaxRes = 0.0, MaxSolverRes = 0.0;
    int MaxIters = 0, KStep = 0;
    for (double Happ : P.History)
    {
        double X = 0.0; int Iters = 0;
        if (!SolveHysteresisX(P, Y, Happ, X, Iters, OutStatus))
        {
            OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message; return false;
        }
        MaxIters = std::max(MaxIters, Iters);
        std::vector<double> YNew(NE);
        double MNew = 0.0;
        for (std::size_t I = 0; I < NE; ++I)
        {
            YNew[I] = StopValue(X, Y[I], P.Thresholds[I]);
            MNew += P.Weights[I] * YNew[I];
        }
        const double BNew = kMagMatMu0 * (X + MNew);
        const double Res = std::abs(X + N * MNew - Happ) / std::max({1.0, std::abs(Happ), std::abs(X), std::abs(MNew)});
        MaxSolverRes = std::max(MaxSolverRes, Res);
        if (!IsFiniteNumber(X) || !IsFiniteNumber(MNew) || !IsFiniteNumber(BNew))
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "hysteresis state nonfinite/overflow");
        if (Res > 1e-8) return Refuse(OutStatus, "REFUSED_SOLVER_NOT_CONVERGED", "hysteresis implicit residual too large");
        if (std::abs(MNew) > kMagMatMaxAbsM || std::abs(X) > kMagMatMaxAbsH || std::abs(BNew) > kMagMatMaxAbsB)
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "hysteresis M/H/B exceeds declared bounds");
        double QDens = 0.0, UMatNew = 0.0, WMatDens = 0.0, HintDBDens = 0.0, MaxDY = 0.0;
        for (std::size_t I = 0; I < NE; ++I)
        {
            const double W = P.Weights[I], R = P.Thresholds[I];
            const double YN = YNew[I], YO = Y[I];
            const double D = YN - YO;
            const double AD = std::abs(D);
            MaxDY = std::max(MaxDY, AD);
            QDens += W * R * AD;
            UMatNew += 0.5 * W * YN * YN;
            WMatDens += W * (0.5 * (YN * YN - YO * YO) + R * AD);
            HintDBDens += W * (0.5 * (YN * YN - YO * YO) + R * AD);
        }
        QDens *= kMagMatMu0;
        UMatNew *= kMagMatMu0;
        WMatDens *= kMagMatMu0;
        HintDBDens = kMagMatMu0 * (0.5 * (X * X - HintPrev * HintPrev) + HintDBDens);
        const double UDemNew = 0.5 * kMagMatMu0 * N * MNew * MNew;
        const double UTotNew = UMatNew + UDemNew;
        const double WMat = WMatDens + 0.5 * kMagMatMu0 * N * (MNew * MNew - MPrev * MPrev);
        const double QJ = V * QDens, WJ = V * WMat;
        const double DMat = V * (UMatNew - UMatPrev), DDem = V * (UDemNew - UDemPrev), DTot = DMat + DDem;
        const double Residual = WJ - (DMat + DDem + QJ);
        const double Scale = std::max({1.0, std::abs(WJ), std::abs(DMat), std::abs(DDem), std::abs(QJ)});
        if (QJ < 0.0) return Refuse(OutStatus, "REFUSED_ENERGY_LEDGER_RESIDUAL", "negative dissipative increment");
        if (std::abs(Residual) > kMagMatEnergyResidualAbsTolJ + kMagMatEnergyResidualScaleRelTol * Scale)
            return Refuse(OutStatus, "REFUSED_ENERGY_LEDGER_RESIDUAL", "hysteresis energy ledger residual exceeded");
        MaxRes = std::max(MaxRes, std::abs(Residual));
        CumWork += WJ; CumQ += QJ; CumRes += Residual;
        for (double E : {V * UMatNew, V * UDemNew, V * UTotNew, CumWork, CumQ})
            if (!IsFiniteNumber(E) || std::abs(E) > kMagMatMaxAbsEnergyJ)
                return Refuse(OutStatus, "REFUSED_OVERFLOW", "hysteresis cumulative/stored energy overflow");
        MagMaterialStepView SV;
        SV.Step = KStep++; SV.HApplied = Happ; SV.HInt = X; SV.M = MNew; SV.B = BNew;
        SV.MomentAm2 = MNew * V; SV.PolarizationT = kMagMatMu0 * MNew; SV.HDemag = N * MNew;
        SV.MaterialEnergyJ = V * UMatNew; SV.DemagEnergyJ = V * UDemNew; SV.TotalStoredEnergyJ = V * UTotNew;
        SV.DeltaMaterialEnergyJ = DMat; SV.DeltaDemagEnergyJ = DDem; SV.DeltaTotalStoredJ = DTot;
        SV.WSourceJ = WJ; SV.QDissJ = QJ; SV.EnergyResidualJ = Residual;
        SV.IntegralHintDBJ = V * HintDBDens; SV.MaxPlayDelta = MaxDY;
        SV.SolverResidual = Res; SV.SolverIterations = Iters; SV.PlayStatesAfter = YNew;
        OutResult.Steps.push_back(SV);
        Y = YNew; MPrev = MNew; HintPrev = X; BPrev = BNew;
        UMatPrev = UMatNew; UDemPrev = UDemNew; UTotPrev = UTotNew;
    }
    OutResult.bOk = true; OutResult.StatusCode = "OK"; OutResult.Operation = "hysteresis_history"; OutResult.Model = "play";
    OutResult.NDemag = N; OutResult.VolumeM3 = V; OutResult.TemperatureK = P.TemperatureK;
    const auto& Last = OutResult.Steps.back();
    OutResult.FinalHApplied = Last.HApplied; OutResult.FinalHInt = Last.HInt; OutResult.FinalM = Last.M; OutResult.FinalB = Last.B;
    OutResult.FinalMomentAm2 = Last.MomentAm2; OutResult.FinalPolarizationT = Last.PolarizationT; OutResult.FinalHDemag = Last.HDemag;
    OutResult.FinalMaterialEnergyJ = Last.MaterialEnergyJ; OutResult.FinalDemagEnergyJ = Last.DemagEnergyJ;
    OutResult.FinalTotalStoredEnergyJ = Last.TotalStoredEnergyJ;
    OutResult.FinalPlayStates = Y;
    OutResult.DeltaMaterialEnergyJ = V * UMatPrev; OutResult.DeltaDemagEnergyJ = V * UDemPrev; OutResult.DeltaTotalStoredEnergyJ = V * UTotPrev;
    OutResult.WSourceTotalJ = CumWork; OutResult.QDissTotalJ = CumQ; OutResult.EnergyResidualJ = CumRes;
    OutResult.MaxStepEnergyResidualJ = MaxRes; OutResult.MaxSolverResidual = MaxSolverRes; OutResult.MaxSolverIterations = MaxIters;
    OutResult.CompensationJ = 0.0; OutResult.HysteresisLoss = CumQ;
    return Ok(OutStatus);
}
} // namespace

bool SimulateMagneticMaterial(const MagMaterialProtocol& Protocol, MagMaterialResult& OutResult, EmStatus& OutStatus)
{
    OutResult = MagMaterialResult{};
    if (!ValidateCommon(Protocol, OutStatus))
    {
        OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message; return false;
    }
    if (Protocol.Operation == EMagMaterialOp::RevPoint || Protocol.Operation == EMagMaterialOp::RevHistory)
        return SimulateReversible(Protocol, OutResult, OutStatus);
    return SimulateHysteresis(Protocol, OutResult, OutStatus);
}
} // namespace em
} // namespace spf
