#include "spf/Induction.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace spf
{
namespace em
{
namespace
{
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

double Dot(const std::vector<double>& A, const std::vector<double>& B)
{
    double S = 0.0;
    for (std::size_t I = 0; I < A.size(); ++I) S += A[I] * B[I];
    return S;
}

std::vector<double> MatVec(const std::vector<std::vector<double>>& A, const std::vector<double>& X)
{
    const std::size_t N = X.size();
    std::vector<double> Y(N, 0.0);
    for (std::size_t I = 0; I < N; ++I)
        for (std::size_t J = 0; J < N; ++J) Y[I] += A[I][J] * X[J];
    return Y;
}

std::vector<std::vector<double>> MatAdd(const std::vector<std::vector<double>>& A,
    const std::vector<std::vector<double>>& B, double ScaleB = 1.0)
{
    const std::size_t N = A.size();
    std::vector<std::vector<double>> C = A;
    for (std::size_t I = 0; I < N; ++I)
        for (std::size_t J = 0; J < N; ++J) C[I][J] += ScaleB * B[I][J];
    return C;
}

std::vector<std::vector<double>> MatScale(const std::vector<std::vector<double>>& A, double S)
{
    const std::size_t N = A.size();
    std::vector<std::vector<double>> C = A;
    for (std::size_t I = 0; I < N; ++I)
        for (std::size_t J = 0; J < N; ++J) C[I][J] *= S;
    return C;
}

bool AllFinite(const std::vector<double>& V)
{
    for (double X : V) if (!IsFiniteNumber(X)) return false;
    return true;
}

bool AllFiniteMat(const std::vector<std::vector<double>>& A)
{
    for (const auto& Row : A) if (!AllFinite(Row)) return false;
    return true;
}

std::vector<double> EvaluateLambda(const InductionProtocol& P, double LocalTau)
{
    const std::size_t N = P.Lambda0.size();
    std::vector<double> Lam(N, 0.0);
    for (std::size_t I = 0; I < N; ++I)
    {
        if (P.LambdaMode == EInductionLambdaMode::Constant) Lam[I] = P.Lambda0[I];
        else if (P.LambdaMode == EInductionLambdaMode::Ramp) Lam[I] = P.Lambda0[I] + P.LambdaRate[I] * LocalTau;
        else Lam[I] = P.Lambda0[I] + P.LambdaAmp[I] * std::sin(P.LambdaOmegaRadS * LocalTau + P.LambdaPhase[I]);
    }
    return Lam;
}

bool ValidateProtocol(const InductionProtocol& P, InductionProtocol& OutP, InductionMatrixInfo& OutInfo,
    EmStatus& OutStatus)
{
    OutP = P;
    if (P.L0.empty()) return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "L0 matrix required");
    const int N = static_cast<int>(P.L0.size());
    if (N > kInductionMaxCoils) return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "coil count exceeds max_coils");
    if (P.Steps < 1 || P.Steps > kInductionMaxSteps)
        return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "steps outside budget [1,max_steps]");
    if (!IsFiniteNumber(P.DtS)) return Refuse(OutStatus, "REFUSED_NONFINITE", "dt_s must be finite");
    if (P.DtS < kInductionDtMinS || P.DtS > kInductionDtMaxS)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "dt_s outside declared range");
    if (!IsFiniteNumber(P.T0S)) return Refuse(OutStatus, "REFUSED_NONFINITE", "t0_s must be finite");
    if (!ValidateInductanceMatrix(P.L0, OutInfo, OutStatus)) return false;
    if (P.DLdt.empty())
    {
        OutP.DLdt.assign(static_cast<std::size_t>(N), std::vector<double>(static_cast<std::size_t>(N), 0.0));
    }
    else
    {
        if (static_cast<int>(P.DLdt.size()) != N)
            return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "dLdt must be n x n");
        for (const auto& Row : P.DLdt)
            if (static_cast<int>(Row.size()) != N)
                return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "dLdt must be n x n");
        if (!AllFiniteMat(P.DLdt)) return Refuse(OutStatus, "REFUSED_NONFINITE", "dLdt entries must be finite");
    }
    double MaxDL = 0.0;
    for (const auto& Row : OutP.DLdt) for (double X : Row) MaxDL = std::max(MaxDL, std::abs(X));
    if (MaxDL > kInductionMaxAbsInductanceH)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "dLdt exceeds declared bound");
    const double SymTolDL = kInductionSymmetryTolRel * std::max(1.0, MaxDL);
    for (int I = 0; I < N; ++I)
        for (int J = I + 1; J < N; ++J)
            if (std::abs(OutP.DLdt[I][J] - OutP.DLdt[J][I]) > SymTolDL)
                return Refuse(OutStatus, "REFUSED_NONSYMMETRIC_INDUCTANCE", "dLdt matrix is not symmetric");
    if (MaxDL > 0.0)
    {
        const double TEnd = static_cast<double>(P.Steps) * P.DtS;
        const auto LEnd = MatAdd(P.L0, MatScale(OutP.DLdt, TEnd));
        InductionMatrixInfo EndInfo;
        if (!ValidateInductanceMatrix(LEnd, EndInfo, OutStatus)) return false;
    }
    auto CheckVec = [&](const std::vector<double>& V, const char*, bool& bShapeOk) -> bool
    {
        if (static_cast<int>(V.size()) != N) { bShapeOk = false; return false; }
        bShapeOk = true;
        if (!AllFinite(V)) return false;
        return true;
    };
    bool Shape = true;
    if (!CheckVec(OutP.Rdiag, "Rdiag", Shape))
        return Refuse(OutStatus, Shape ? "REFUSED_NONFINITE" : "REFUSED_INVALID_PROTOCOL", "R_diag invalid");
    if (!CheckVec(OutP.I0, "i0", Shape))
        return Refuse(OutStatus, Shape ? "REFUSED_NONFINITE" : "REFUSED_INVALID_PROTOCOL", "i0 invalid");
    if (OutP.Vconst.empty()) OutP.Vconst.assign(static_cast<std::size_t>(N), 0.0);
    if (!CheckVec(OutP.Vconst, "v", Shape))
        return Refuse(OutStatus, Shape ? "REFUSED_NONFINITE" : "REFUSED_INVALID_PROTOCOL", "v_const invalid");
    if (OutP.Lambda0.empty()) OutP.Lambda0.assign(static_cast<std::size_t>(N), 0.0);
    if (!CheckVec(OutP.Lambda0, "lambda0", Shape))
        return Refuse(OutStatus, Shape ? "REFUSED_NONFINITE" : "REFUSED_INVALID_PROTOCOL", "lambda0 invalid");
    for (double R : OutP.Rdiag)
        if (R < 0.0) return Refuse(OutStatus, "REFUSED_NEGATIVE_RESISTANCE", "R_diag entries must be >= 0");
    for (double R : OutP.Rdiag)
        if (R > kInductionMaxAbsResistanceOhm)
            return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "R_diag exceeds declared max");
    for (double I : OutP.I0)
        if (std::abs(I) > kInductionMaxAbsCurrentA)
            return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "initial current exceeds declared bound");
    for (double V : OutP.Vconst)
        if (std::abs(V) > kInductionMaxAbsVoltageV)
            return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "voltage exceeds declared bound");
    for (double L : OutP.Lambda0)
        if (std::abs(L) > kInductionMaxAbsFluxWb)
            return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "lambda0 exceeds declared bound");
    if (OutP.LambdaMode == EInductionLambdaMode::Ramp)
    {
        if (static_cast<int>(OutP.LambdaRate.size()) != N)
            return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "lambda_rate invalid");
        if (!AllFinite(OutP.LambdaRate)) return Refuse(OutStatus, "REFUSED_NONFINITE", "lambda_rate must be finite");
        for (double X : OutP.LambdaRate)
            if (std::abs(X) > kInductionMaxAbsFluxWb)
                return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "lambda_rate out of bound");
    }
    else if (OutP.LambdaMode == EInductionLambdaMode::Sinusoid)
    {
        if (static_cast<int>(OutP.LambdaAmp.size()) != N)
            return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "lambda_amp invalid");
        if (!AllFinite(OutP.LambdaAmp)) return Refuse(OutStatus, "REFUSED_NONFINITE", "lambda_amp must be finite");
        if (!IsFiniteNumber(OutP.LambdaOmegaRadS))
            return Refuse(OutStatus, "REFUSED_NONFINITE", "lambda_omega_rad_s must be finite");
        if (OutP.LambdaPhase.empty()) OutP.LambdaPhase.assign(static_cast<std::size_t>(N), 0.0);
        if (static_cast<int>(OutP.LambdaPhase.size()) != N)
            return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "lambda_phase invalid");
        if (!AllFinite(OutP.LambdaPhase)) return Refuse(OutStatus, "REFUSED_NONFINITE", "lambda_phase must be finite");
        for (double X : OutP.LambdaAmp)
            if (std::abs(X) > kInductionMaxAbsFluxWb)
                return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "sinusoid amplitude out of bound");
    }
    (void)OutInfo;
    return Ok(OutStatus);
}

bool SolveDense(std::vector<std::vector<double>> A, std::vector<double> B,
    std::vector<double>& OutX, double& OutResidual, EmStatus& OutStatus)
{
    const std::size_t N = B.size();
    std::vector<std::vector<double>> M(N, std::vector<double>(N + 1, 0.0));
    double MaxA = 0.0;
    for (std::size_t I = 0; I < N; ++I)
    {
        for (std::size_t J = 0; J < N; ++J)
        {
            M[I][J] = A[I][J];
            MaxA = std::max(MaxA, std::abs(A[I][J]));
        }
        M[I][N] = B[I];
    }
    const double PivotTol = kInductionStepPivotRelTol * std::max(1.0, MaxA);
    double MaxRhs = 0.0;
    for (double X : B) MaxRhs = std::max(MaxRhs, std::abs(X));
    for (std::size_t Col = 0; Col < N; ++Col)
    {
        std::size_t Piv = Col;
        double Best = std::abs(M[Col][Col]);
        for (std::size_t R = Col + 1; R < N; ++R)
        {
            const double V = std::abs(M[R][Col]);
            if (V > Best) { Best = V; Piv = R; }
        }
        if (Best <= PivotTol)
            return Refuse(OutStatus, "REFUSED_SINGULAR_STEP_MATRIX", "step matrix singular");
        if (Piv != Col) std::swap(M[Col], M[Piv]);
        const double Pv = M[Col][Col];
        for (std::size_t R = Col + 1; R < N; ++R)
        {
            const double Factor = M[R][Col] / Pv;
            if (Factor == 0.0) continue;
            for (std::size_t C = Col; C <= N; ++C) M[R][C] -= Factor * M[Col][C];
        }
    }
    OutX.assign(N, 0.0);
    for (std::size_t R = N; R-- > 0;)
    {
        double S = M[R][N];
        for (std::size_t C = R + 1; C < N; ++C) S -= M[R][C] * OutX[C];
        OutX[R] = S / M[R][R];
        if (!IsFiniteNumber(OutX[R]))
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "linear solution overflowed");
    }
    OutResidual = 0.0;
    for (std::size_t R = 0; R < N; ++R)
    {
        double S = 0.0;
        for (std::size_t C = 0; C < N; ++C) S += A[R][C] * OutX[C];
        OutResidual = std::max(OutResidual, std::abs(S - B[R]));
    }
    double MaxX = 0.0;
    for (double X : OutX) MaxX = std::max(MaxX, std::abs(X));
    const double Scale = std::max(1.0, std::max(MaxRhs, MaxA * MaxX));
    if (OutResidual > kInductionSolverResidualRelTol * Scale)
        return Refuse(OutStatus, "REFUSED_NUMERICAL_RESIDUAL", "linear solver residual exceeded");
    return Ok(OutStatus);
}
} // namespace

std::vector<double> SymmetricEigenvaluesJacobi(const std::vector<std::vector<double>>& A)
{
    const std::size_t N = A.size();
    if (N == 0) return {};
    std::vector<std::vector<double>> M = A;
    double Scale = 0.0;
    for (const auto& Row : M) for (double X : Row) Scale = std::max(Scale, std::abs(X));
    if (Scale == 0.0) return std::vector<double>(N, 0.0);
    if (N == 1) return {M[0][0]};
    for (int Sweep = 0; Sweep < 100; ++Sweep)
    {
        std::size_t P = 0, Q = 1;
        double MaxOff = 0.0;
        for (std::size_t I = 0; I < N; ++I)
            for (std::size_t J = I + 1; J < N; ++J)
                if (std::abs(M[I][J]) > MaxOff) { MaxOff = std::abs(M[I][J]); P = I; Q = J; }
        if (MaxOff <= 1.0e-15 * Scale) break;
        const double App = M[P][P], Aqq = M[Q][Q], Apq = M[P][Q];
        if (!IsFiniteNumber(App) || !IsFiniteNumber(Aqq) || !IsFiniteNumber(Apq))
            return std::vector<double>(N, std::numeric_limits<double>::quiet_NaN());
        const double Tau = (Aqq - App) / (2.0 * Apq);
        double T;
        if (Tau == 0.0) T = 1.0;
        else T = (Tau >= 0.0 ? 1.0 : -1.0) / (std::abs(Tau) + std::sqrt(1.0 + Tau * Tau));
        const double C = 1.0 / std::sqrt(1.0 + T * T);
        const double S = T * C;
        for (std::size_t K = 0; K < N; ++K)
        {
            if (K == P || K == Q) continue;
            const double Mkp = M[K][P], Mkq = M[K][Q];
            M[K][P] = M[P][K] = C * Mkp - S * Mkq;
            M[K][Q] = M[Q][K] = S * Mkp + C * Mkq;
        }
        M[P][P] = C * C * App - 2.0 * S * C * Apq + S * S * Aqq;
        M[Q][Q] = S * S * App + 2.0 * S * C * Apq + C * C * Aqq;
        M[P][Q] = M[Q][P] = 0.0;
        for (std::size_t I = 0; I < N; ++I)
            if (!IsFiniteNumber(M[I][I])) return std::vector<double>(N, std::numeric_limits<double>::quiet_NaN());
    }
    std::vector<double> Out(N, 0.0);
    for (std::size_t I = 0; I < N; ++I) Out[I] = M[I][I];
    std::sort(Out.begin(), Out.end(), std::greater<double>());
    return Out;
}

bool ValidateInductanceMatrix(const std::vector<std::vector<double>>& L,
    InductionMatrixInfo& OutInfo, EmStatus& OutStatus)
{
    OutInfo = InductionMatrixInfo{};
    if (L.empty()) return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "inductance matrix must be nonempty");
    const int N = static_cast<int>(L.size());
    if (N > kInductionMaxCoils) return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "coil count exceeds max_coils");
    for (const auto& Row : L)
        if (static_cast<int>(Row.size()) != N)
            return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "L must be n x n");
    if (!AllFiniteMat(L)) return Refuse(OutStatus, "REFUSED_NONFINITE", "inductance entries must be finite");
    double MaxAbs = 0.0;
    for (const auto& Row : L) for (double X : Row) MaxAbs = std::max(MaxAbs, std::abs(X));
    if (MaxAbs > kInductionMaxAbsInductanceH)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "inductance exceeds declared max");
    const double SymTol = kInductionSymmetryTolRel * std::max(1.0, MaxAbs);
    for (int I = 0; I < N; ++I)
        for (int J = I + 1; J < N; ++J)
            if (std::abs(L[I][J] - L[J][I]) > SymTol)
                return Refuse(OutStatus, "REFUSED_NONSYMMETRIC_INDUCTANCE", "inductance matrix is not symmetric");
    const auto Eigs = SymmetricEigenvaluesJacobi(L);
    if (!AllFinite(Eigs)) return Refuse(OutStatus, "REFUSED_OVERFLOW", "eigenvalue computation overflowed");
    double MaxEig = 0.0;
    double MinEig = Eigs.empty() ? 0.0 : Eigs.back();
    for (double E : Eigs) MaxEig = std::max(MaxEig, std::abs(E));
    const double ScaleEig = std::max(1.0, MaxEig);
    if (MinEig < -kInductionIndefiniteEigRelTol * ScaleEig)
        return Refuse(OutStatus, "REFUSED_INDEFINITE_INDUCTANCE", "inductance matrix has a negative eigenvalue");
    if (MinEig <= kInductionSingularEigRelTol * ScaleEig)
        return Refuse(OutStatus, "REFUSED_SINGULAR_INDUCTANCE", "inductance matrix is singular/PSD");
    if (MinEig / MaxEig <= kInductionNearSingularRelMin)
        return Refuse(OutStatus, "REFUSED_NEAR_SINGULAR_INDUCTANCE", "inductance matrix is near-singular");
    const double Cond = MaxEig / MinEig;
    if (Cond > kInductionMaxConditionNumber)
        return Refuse(OutStatus, "REFUSED_ILL_CONDITIONED_INDUCTANCE", "condition number exceeds limit");
    OutInfo.N = N;
    OutInfo.Eigenvalues = Eigs;
    OutInfo.MinEigenvalue = MinEig;
    OutInfo.MaxEigenvalue = MaxEig;
    OutInfo.ConditionNumber = Cond;
    OutInfo.SymmetryTol = SymTol;
    return Ok(OutStatus);
}

bool OpenCircuitEmf(double DLambdaExtDt, double& OutEmfV, double& OutTerminalVoltageOpenV, EmStatus& OutStatus)
{
    OutEmfV = 0.0;
    OutTerminalVoltageOpenV = 0.0;
    if (!IsFiniteNumber(DLambdaExtDt))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "dlambda_ext_dt must be finite");
    OutEmfV = -DLambdaExtDt;
    OutTerminalVoltageOpenV = DLambdaExtDt;
    return Ok(OutStatus);
}

bool SimulateInduction(const InductionProtocol& ProtocolIn, InductionResult& OutResult, EmStatus& OutStatus)
{
    OutResult = InductionResult{};
    InductionProtocol P;
    InductionMatrixInfo Info;
    if (!ValidateProtocol(ProtocolIn, P, Info, OutStatus))
    {
        OutResult.StatusCode = OutStatus.Code;
        OutResult.Reason = OutStatus.Message;
        return false;
    }
    const int N = static_cast<int>(P.L0.size());
    const double Dt = P.DtS;
    std::vector<double> I = P.I0;
    double Tau = P.T0S;
    const double T0 = P.T0S;
    const auto LAt = [&](double LocalTau) { return MatAdd(P.L0, P.DLdt, LocalTau); };
    double WmagPrev = 0.5 * Dot(I, MatVec(P.L0, I));
    if (!IsFiniteNumber(WmagPrev) || WmagPrev > kInductionMaxAbsEnergyJ)
    {
        OutResult.StatusCode = "REFUSED_OVERFLOW";
        return Refuse(OutStatus, "REFUSED_OVERFLOW", "initial magnetic energy overflow/out of bound");
    }
    double CumQ = 0.0, CumWPort = 0.0, CumWExt = 0.0, CumWMech = 0.0, CumDWmag = 0.0;
    double MaxSolverRes = 0.0, MaxStepRes = 0.0;
    for (int K = 0; K < P.Steps; ++K)
    {
        const auto Ln = LAt(Tau - T0);
        const auto Lnp1 = LAt(Tau - T0 + Dt);
        const auto LamN = EvaluateLambda(P, Tau - T0);
        const auto LamNp1 = EvaluateLambda(P, Tau - T0 + Dt);
        if (!AllFiniteMat(Lnp1) || !AllFinite(LamNp1))
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "step waveform evaluation overflowed");
        }
        std::vector<std::vector<double>> A = Lnp1;
        std::vector<double> Rdt2(static_cast<std::size_t>(N), 0.0);
        for (int J = 0; J < N; ++J)
        {
            Rdt2[J] = 0.5 * Dt * P.Rdiag[J];
            A[J][J] += Rdt2[J];
        }
        auto LnMinus = Ln;
        for (int J = 0; J < N; ++J) LnMinus[J][J] -= Rdt2[J];
        std::vector<double> B = MatVec(LnMinus, I);
        for (int J = 0; J < N; ++J) B[J] += Dt * P.Vconst[J] - (LamNp1[J] - LamN[J]);
        std::vector<double> INew;
        double SRes = 0.0;
        if (!SolveDense(A, B, INew, SRes, OutStatus))
        {
            OutResult.StatusCode = OutStatus.Code;
            OutResult.Reason = OutStatus.Message;
            return false;
        }
        MaxSolverRes = std::max(MaxSolverRes, SRes);
        for (double X : INew)
            if (!IsFiniteNumber(X) || std::abs(X) > kInductionMaxAbsCurrentA)
            {
                OutResult.StatusCode = "REFUSED_OVERFLOW";
                return Refuse(OutStatus, "REFUSED_OVERFLOW", "current overflowed declared bound");
            }
        std::vector<double> AvgI(static_cast<std::size_t>(N), 0.0);
        for (int J = 0; J < N; ++J) AvgI[J] = 0.5 * (I[J] + INew[J]);
        const double WmagNew = 0.5 * Dot(INew, MatVec(Lnp1, INew));
        if (!IsFiniteNumber(WmagNew) || std::abs(WmagNew) > kInductionMaxAbsEnergyJ)
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "magnetic energy overflow/out of bound");
        }
        const double DWmag = WmagNew - WmagPrev;
        double QStep = 0.0;
        for (int J = 0; J < N; ++J) QStep += Dt * P.Rdiag[J] * AvgI[J] * AvgI[J];
        double WPort = 0.0;
        for (int J = 0; J < N; ++J) WPort += Dt * P.Vconst[J] * AvgI[J];
        double LTerm = 0.0;
        for (int A1 = 0; A1 < N; ++A1)
            for (int B1 = 0; B1 < N; ++B1)
                LTerm += 0.5 * INew[A1] * (Lnp1[A1][B1] - Ln[A1][B1]) * I[B1];
        std::vector<double> Dlam(static_cast<std::size_t>(N), 0.0);
        for (int J = 0; J < N; ++J) Dlam[J] = LamNp1[J] - LamN[J];
        double WExt = 0.0, WMech = 0.0;
        if (P.LambdaOrigin == EInductionLambdaOrigin::ExternalTimeField)
        {
            WExt = -Dot(Dlam, AvgI);
            WMech = LTerm;
        }
        else
        {
            WExt = 0.0;
            WMech = LTerm + Dot(Dlam, AvgI);
        }
        const double Residual = WPort + WExt - DWmag - QStep - WMech;
        const double Scale = std::max({1.0, std::abs(WPort), std::abs(WExt), std::abs(DWmag),
            std::abs(QStep), std::abs(WMech)});
        const double ResTol = kInductionEnergyResidualAbsTolJ + kInductionEnergyResidualScaleRelTol * Scale;
        if (!IsFiniteNumber(QStep) || !IsFiniteNumber(WPort) || !IsFiniteNumber(WExt) ||
            !IsFiniteNumber(WMech) || !IsFiniteNumber(Residual) || !IsFiniteNumber(DWmag))
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "energy ledger overflowed");
        }
        if (std::abs(Residual) > ResTol)
        {
            OutResult.StatusCode = "REFUSED_ENERGY_LEDGER_RESIDUAL";
            return Refuse(OutStatus, "REFUSED_ENERGY_LEDGER_RESIDUAL", "per-step energy identity residual exceeded");
        }
        MaxStepRes = std::max(MaxStepRes, std::abs(Residual));
        CumQ += QStep; CumWPort += WPort; CumWExt += WExt; CumWMech += WMech; CumDWmag += DWmag;
        for (double V : {CumQ, CumWPort, CumWExt, CumWMech, CumDWmag})
            if (std::abs(V) > kInductionMaxAbsEnergyJ)
            {
                OutResult.StatusCode = "REFUSED_OVERFLOW";
                return Refuse(OutStatus, "REFUSED_OVERFLOW", "cumulative energy overflow/out of bound");
            }
        InductionStepView SV;
        SV.Step = K;
        SV.TStartS = Tau;
        SV.TEndS = Tau + Dt;
        SV.IBeforeA = I;
        SV.IAfterA = INew;
        const auto LiAfter = MatVec(Lnp1, INew);
        SV.LambdaAfterWb.resize(static_cast<std::size_t>(N), 0.0);
        for (int J = 0; J < N; ++J) SV.LambdaAfterWb[J] = LiAfter[J] + LamNp1[J];
        SV.WmagBeforeJ = WmagPrev;
        SV.WmagAfterJ = WmagNew;
        SV.DeltaWmagJ = DWmag;
        SV.QJouleJ = QStep;
        SV.WPortJ = WPort;
        SV.WExtFieldSourceIntoJ = WExt;
        SV.WMechOutByFieldJ = WMech;
        SV.ExternalMechanicalInputJ = -WMech;
        SV.EnergyResidualJ = Residual;
        SV.SolverResidual = SRes;
        OutResult.Steps.push_back(SV);
        I = INew;
        WmagPrev = WmagNew;
        Tau += Dt;
    }
    const double CumResidual = CumWPort + CumWExt - CumDWmag - CumQ - CumWMech;
    const double ScaleTot = std::max({1.0, std::abs(CumWPort), std::abs(CumWExt),
        std::abs(CumDWmag), std::abs(CumQ), std::abs(CumWMech)});
    if (std::abs(CumResidual) > kInductionEnergyResidualAbsTolJ + kInductionEnergyResidualScaleRelTol * ScaleTot)
    {
        OutResult.StatusCode = "REFUSED_ENERGY_LEDGER_RESIDUAL";
        return Refuse(OutStatus, "REFUSED_ENERGY_LEDGER_RESIDUAL", "cumulative energy identity residual exceeded");
    }
    const auto LFinal = LAt(Tau - T0);
    const auto LamFinal = EvaluateLambda(P, Tau - T0);
    const auto LiFinal = MatVec(LFinal, I);
    OutResult.bOk = true;
    OutResult.StatusCode = "OK";
    OutResult.StepsCompleted = P.Steps;
    OutResult.TFinalS = Tau;
    OutResult.FinalCurrentA = I;
    OutResult.FinalFluxLinkageWb.resize(static_cast<std::size_t>(N), 0.0);
    for (int J = 0; J < N; ++J) OutResult.FinalFluxLinkageWb[J] = LiFinal[J] + LamFinal[J];
    OutResult.FinalWmagJ = WmagPrev;
    OutResult.DeltaWmagJ = CumDWmag;
    OutResult.QJouleTotalJ = CumQ;
    OutResult.WPortSourceTotalJ = CumWPort;
    OutResult.WExtFieldSourceIntoTotalJ = CumWExt;
    OutResult.WMechOutByFieldTotalJ = CumWMech;
    OutResult.ExternalMechanicalInputTotalJ = -CumWMech;
    OutResult.EnergyResidualJ = CumResidual;
    OutResult.MaxStepEnergyResidualJ = MaxStepRes;
    OutResult.MaxSolverResidual = MaxSolverRes;
    OutResult.CompensationJ = 0.0;
    OutResult.bLosslessR0 = true;
    for (double R : P.Rdiag) if (R != 0.0) OutResult.bLosslessR0 = false;
    OutResult.L0Info = Info;
    return Ok(OutStatus);
}
} // namespace em
} // namespace spf
