#include "spf/Electromechanical.h"

#include <algorithm>
#include <array>
#include <cmath>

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

double LValue(const ElectromechanicalProtocol& P, double Q)
{
    if (P.Coord == EElectroMechCoord::Rotation) return P.L0 + P.L1 * std::cos(Q);
    return P.L0 + P.Lq * Q;
}

double DLValue(const ElectromechanicalProtocol& P, double Q)
{
    if (P.Coord == EElectroMechCoord::Rotation) return -P.L1 * std::sin(Q);
    return P.Lq;
}

double LambdaExt(const ElectromechanicalProtocol& P, double Q)
{
    if (P.Coord == EElectroMechCoord::Rotation) return P.LambdaPm * std::cos(Q);
    return P.KFlux * Q;
}

double DLambdaExt(const ElectromechanicalProtocol& P, double Q)
{
    if (P.Coord == EElectroMechCoord::Rotation) return -P.LambdaPm * std::sin(Q);
    return P.KFlux;
}

double LMinOf(const ElectromechanicalProtocol& P)
{
    if (P.Coord == EElectroMechCoord::Rotation) return P.L0 - std::abs(P.L1);
    return std::min(LValue(P, P.QMin), LValue(P, P.QMax));
}

bool ValidateProtocol(const ElectromechanicalProtocol& In, ElectromechanicalProtocol& P,
    double& OutLMin, EmStatus& OutStatus)
{
    P = In;
    if (P.Steps < 1 || P.Steps > kElectroMechMaxSteps)
        return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "steps outside budget [1,max_steps]");
    if (!IsFiniteNumber(P.DtS)) return Refuse(OutStatus, "REFUSED_NONFINITE", "dt_s must be finite");
    if (P.DtS < kElectroMechDtMinS) return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "dt_s below minimum");
    if (P.DtS > kElectroMechDtMaxS) return Refuse(OutStatus, "REFUSED_DT_STABILITY_LIMIT", "dt_s exceeds stability limit");
    if (!IsFiniteNumber(P.T0S)) return Refuse(OutStatus, "REFUSED_NONFINITE", "t0_s must be finite");
    if (!IsFiniteNumber(P.Mass)) return Refuse(OutStatus, "REFUSED_NONFINITE", "mass_or_inertia must be finite");
    if (P.Mass <= 0.0) return Refuse(OutStatus, "REFUSED_INVALID_INERTIA_OR_MASS", "mass_or_inertia must be > 0");
    if (!IsFiniteNumber(P.Q0)) return Refuse(OutStatus, "REFUSED_NONFINITE", "q0 must be finite");
    if (!IsFiniteNumber(P.QMin) || !IsFiniteNumber(P.QMax) || P.QMin >= P.QMax)
        return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "q_min/q_max finite with q_min < q_max required");
    if (P.Q0 < P.QMin || P.Q0 > P.QMax)
        return Refuse(OutStatus, "REFUSED_OUT_OF_Q_BOUNDS", "initial q0 outside bounds");
    if (!IsFiniteNumber(P.VMax) || P.VMax <= 0.0)
        return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "v_max must be finite > 0");
    if (!IsFiniteNumber(P.VPrescribed)) return Refuse(OutStatus, "REFUSED_NONFINITE", "v_prescribed must be finite");
    if (!IsFiniteNumber(P.V0)) return Refuse(OutStatus, "REFUSED_NONFINITE", "v0 must be finite");
    const double VEff0 = (P.Mode == EElectroMechMode::Prescribed) ? P.VPrescribed : P.V0;
    if (std::abs(VEff0) > P.VMax || (P.Mode == EElectroMechMode::Prescribed && std::abs(P.VPrescribed) > P.VMax))
        return Refuse(OutStatus, "REFUSED_SPEED_LIMIT", "initial/prescribed speed exceeds v_max");
    if (P.DtS * std::abs(VEff0) > kElectroMechCoordinateStepMax)
        return Refuse(OutStatus, "REFUSED_DT_STABILITY_LIMIT", "initial coordinate step dt*|v| exceeds bounds");
    if (!IsFiniteNumber(P.L0)) return Refuse(OutStatus, "REFUSED_NONFINITE", "L0_H must be finite");
    double L1 = (P.Coord == EElectroMechCoord::Rotation) ? P.L1 : 0.0;
    double Lq = (P.Coord == EElectroMechCoord::Translation) ? P.Lq : 0.0;
    if (!IsFiniteNumber(P.L1) || !IsFiniteNumber(P.Lq))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "inductance modulation parameters must be finite");
    if (std::abs(P.L0) > kElectroMechMaxAbsInductanceH || std::abs(L1) > kElectroMechMaxAbsInductanceH ||
        std::abs(Lq) > kElectroMechMaxAbsInductanceH)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "inductance parameters exceed declared bound");
    P.L1 = L1; P.Lq = Lq;
    double LMin = LMinOf(P);
    if (P.Coord == EElectroMechCoord::Rotation)
    {
        if (P.L0 - std::abs(P.L1) < kElectroMechMinInductanceH)
            return Refuse(OutStatus, "REFUSED_INVALID_INDUCTANCE", "rotation L(q) is not strictly positive on full angle range");
    }
    else
    {
        const double LQmin = LValue(P, P.QMin), LQmax = LValue(P, P.QMax);
        if (std::min(LQmin, LQmax) < kElectroMechMinInductanceH || std::max(LQmin, LQmax) > kElectroMechMaxAbsInductanceH)
            return Refuse(OutStatus, "REFUSED_INVALID_INDUCTANCE", "translation L(q) outside positive/declared range on q bounds");
        LMin = std::min(LQmin, LQmax);
    }
    double LamPm = (P.Coord == EElectroMechCoord::Rotation) ? P.LambdaPm : 0.0;
    double KFlux = (P.Coord == EElectroMechCoord::Translation) ? P.KFlux : 0.0;
    if (!IsFiniteNumber(P.LambdaPm) || !IsFiniteNumber(P.KFlux))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "flux coupling parameters must be finite");
    if (std::abs(LamPm) > kElectroMechMaxAbsFluxWb || std::abs(KFlux) > kElectroMechMaxAbsFluxWb)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "flux coupling parameter exceeds declared bound");
    P.LambdaPm = LamPm; P.KFlux = KFlux;
    if (!IsFiniteNumber(P.RCoil) || !IsFiniteNumber(P.RLoad))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "resistances must be finite");
    if (P.RCoil < 0.0 || P.RLoad < 0.0)
        return Refuse(OutStatus, "REFUSED_NEGATIVE_RESISTANCE", "R_coil_ohm and R_load_ohm must be >= 0");
    if (P.RCoil > kElectroMechMaxAbsResistanceOhm || P.RLoad > kElectroMechMaxAbsResistanceOhm)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "resistance exceeds declared bound");
    if (P.DtS * (P.RCoil + P.RLoad) / LMin > kElectroMechElectricalCflMax)
        return Refuse(OutStatus, "REFUSED_DT_STABILITY_LIMIT", "dt*R_total/L_min exceeds explicit stability criterion");
    if (!IsFiniteNumber(P.VApplied)) return Refuse(OutStatus, "REFUSED_NONFINITE", "v_applied_V must be finite");
    if (std::abs(P.VApplied) > kElectroMechMaxAbsVoltageV)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "v_applied_V exceeds declared bound");
    if (!IsFiniteNumber(P.FConst) || !IsFiniteNumber(P.Damp))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "external force/damping must be finite");
    if (P.Damp < 0.0) return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "damping_coeff must be >= 0");
    if (!IsFiniteNumber(P.I0)) return Refuse(OutStatus, "REFUSED_NONFINITE", "i0 must be finite");
    if (std::abs(P.I0) > kElectroMechMaxAbsCurrentA)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "initial current exceeds declared bound");
    const double Wmag0 = 0.5 * LValue(P, P.Q0) * P.I0 * P.I0;
    const double K0 = 0.5 * P.Mass * VEff0 * VEff0;
    if (!IsFiniteNumber(Wmag0) || !IsFiniteNumber(K0) || Wmag0 > kElectroMechMaxAbsEnergyJ || K0 > kElectroMechMaxAbsEnergyJ)
        return Refuse(OutStatus, "REFUSED_OVERFLOW", "initial magnetic/kinetic energy overflow/out of bound");
    OutLMin = LMin;
    return Ok(OutStatus);
}

bool Derivative(const std::array<double, 10>& S, const ElectromechanicalProtocol& P,
    double LMin, std::array<double, 10>& Out, EmStatus& OutStatus)
{
    const double I = S[0], V = S[1], Q = S[2];
    if (Q < P.QMin || Q > P.QMax)
    {
        OutStatus.bOk = false; OutStatus.Code = "REFUSED_OUT_OF_Q_BOUNDS"; OutStatus.Message = "stage q out of bounds";
        return false;
    }
    const double L = LValue(P, Q);
    const double DL = DLValue(P, Q);
    const double LP = DLambdaExt(P, Q);
    if (!IsFiniteNumber(L) || L < kElectroMechMinInductanceH)
    {
        OutStatus.bOk = false; OutStatus.Code = "REFUSED_INVALID_INDUCTANCE"; OutStatus.Message = "stage L nonpositive";
        return false;
    }
    const double Rtot = P.RCoil + P.RLoad;
    const double FEm = 0.5 * I * I * DL + I * LP;
    const double FExt = P.FConst - P.Damp * V;
    const double Idot = (P.VApplied - Rtot * I - (DL * I + LP) * V) / L;
    double Vdot = 0.0, Qdot = 0.0;
    double WMechExtDot = 0.0, ImpExtDot = 0.0;
    if (P.Mode == EElectroMechMode::Free)
    {
        Vdot = (FEm + FExt) / P.Mass;
        Qdot = V;
        WMechExtDot = FExt * V;
        ImpExtDot = FExt;
    }
    else
    {
        Vdot = 0.0;
        Qdot = P.VPrescribed;
    }
    Out = {Idot, Vdot, Qdot, P.RCoil * I * I, P.RLoad * I * I, P.VApplied * I,
           WMechExtDot, FEm * V, FEm, ImpExtDot};
    for (double X : Out)
        if (!IsFiniteNumber(X))
        {
            OutStatus.bOk = false; OutStatus.Code = "REFUSED_OVERFLOW"; OutStatus.Message = "derivative overflow";
            return false;
        }
    (void)LMin;
    return true;
}
} // namespace

bool OpenCircuitElectroMechEmf(const ElectromechanicalProtocol& Protocol, double TimeS,
    double& OutEmfV, double& OutTerminalVoltageOpenV, double& OutQ, double& OutFluxWb, EmStatus& OutStatus)
{
    OutEmfV = 0.0; OutTerminalVoltageOpenV = 0.0; OutQ = 0.0; OutFluxWb = 0.0;
    if (!IsFiniteNumber(Protocol.Q0) || !IsFiniteNumber(Protocol.VPrescribed) ||
        !IsFiniteNumber(TimeS) || !IsFiniteNumber(Protocol.LambdaPm) || !IsFiniteNumber(Protocol.KFlux))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "open circuit parameters must be finite");
    const double Q = Protocol.Q0 + Protocol.VPrescribed * TimeS;
    double Lam = 0.0, DLamDt = 0.0;
    if (Protocol.Coord == EElectroMechCoord::Rotation)
    {
        Lam = Protocol.LambdaPm * std::cos(Q);
        DLamDt = -Protocol.LambdaPm * std::sin(Q) * Protocol.VPrescribed;
    }
    else
    {
        Lam = Protocol.KFlux * Q;
        DLamDt = Protocol.KFlux * Protocol.VPrescribed;
    }
    OutQ = Q;
    OutFluxWb = Lam;
    OutTerminalVoltageOpenV = DLamDt;
    OutEmfV = -DLamDt;
    return Ok(OutStatus);
}

bool SimulateElectromechanical(const ElectromechanicalProtocol& ProtocolIn,
    ElectromechanicalResult& OutResult, EmStatus& OutStatus)
{
    OutResult = ElectromechanicalResult{};
    ElectromechanicalProtocol P;
    double LMin = 0.0;
    if (!ValidateProtocol(ProtocolIn, P, LMin, OutStatus))
    {
        OutResult.StatusCode = OutStatus.Code;
        OutResult.Reason = OutStatus.Message;
        return false;
    }
    const double Dt = P.DtS;
    const double VEff0 = (P.Mode == EElectroMechMode::Prescribed) ? P.VPrescribed : P.V0;
    const double Wmag0 = 0.5 * LValue(P, P.Q0) * P.I0 * P.I0;
    const double K0 = 0.5 * P.Mass * VEff0 * VEff0;
    std::array<double, 10> State = {P.I0, VEff0, P.Q0, 0, 0, 0, 0, 0, 0, 0};
    double Tau = P.T0S;
    double WmagPrev = Wmag0, KPrev = K0;
    double MaxStepRes = 0.0;
    for (int KStep = 0; KStep < P.Steps; ++KStep)
    {
        std::array<double, 10> K1{}, K2{}, K3{}, K4{}, S2{}, S3{}, S4{}, New{};
        if (!Derivative(State, P, LMin, K1, OutStatus))
        {
            OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message; return false;
        }
        for (int J = 0; J < 10; ++J) S2[J] = State[J] + 0.5 * Dt * K1[J];
        if (!Derivative(S2, P, LMin, K2, OutStatus))
        {
            OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message; return false;
        }
        for (int J = 0; J < 10; ++J) S3[J] = State[J] + 0.5 * Dt * K2[J];
        if (!Derivative(S3, P, LMin, K3, OutStatus))
        {
            OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message; return false;
        }
        for (int J = 0; J < 10; ++J) S4[J] = State[J] + Dt * K3[J];
        if (!Derivative(S4, P, LMin, K4, OutStatus))
        {
            OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message; return false;
        }
        for (int J = 0; J < 10; ++J)
            New[J] = State[J] + (Dt / 6.0) * (K1[J] + 2.0 * K2[J] + 2.0 * K3[J] + K4[J]);
        for (double X : New)
            if (!IsFiniteNumber(X))
            {
                OutResult.StatusCode = "REFUSED_OVERFLOW";
                return Refuse(OutStatus, "REFUSED_OVERFLOW", "RK4 state overflowed");
            }
        const double IOld = State[0], VOld = State[1], QOld = State[2];
        double INew = New[0], VNew = New[1], QNew = New[2];
        if (P.Mode == EElectroMechMode::Prescribed) { VNew = P.VPrescribed; New[1] = VNew; }
        if (QNew < P.QMin || QNew > P.QMax)
        {
            OutResult.StatusCode = "REFUSED_OUT_OF_Q_BOUNDS";
            return Refuse(OutStatus, "REFUSED_OUT_OF_Q_BOUNDS", "mechanical coordinate left declared bounds");
        }
        if (std::abs(VNew) > P.VMax)
        {
            OutResult.StatusCode = "REFUSED_SPEED_LIMIT";
            return Refuse(OutStatus, "REFUSED_SPEED_LIMIT", "speed exceeded v_max");
        }
        if (std::abs(INew) > kElectroMechMaxAbsCurrentA)
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "current exceeded declared bound");
        }
        if (Dt * std::max(std::abs(VOld), std::abs(VNew)) > kElectroMechCoordinateStepMax)
        {
            OutResult.StatusCode = "REFUSED_DT_STABILITY_LIMIT";
            return Refuse(OutStatus, "REFUSED_DT_STABILITY_LIMIT", "coordinate step dt*|v| exceeds declared bound");
        }
        const double LOld = LValue(P, QOld), LNew = LValue(P, QNew);
        if (LNew < kElectroMechMinInductanceH)
        {
            OutResult.StatusCode = "REFUSED_INVALID_INDUCTANCE";
            return Refuse(OutStatus, "REFUSED_INVALID_INDUCTANCE", "inductance became nonpositive");
        }
        const double WmagNew = 0.5 * LNew * INew * INew;
        const double KNew = 0.5 * P.Mass * VNew * VNew;
        if (!IsFiniteNumber(WmagNew) || !IsFiniteNumber(KNew) ||
            std::abs(WmagNew) > kElectroMechMaxAbsEnergyJ || std::abs(KNew) > kElectroMechMaxAbsEnergyJ)
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "magnetic/kinetic energy overflow");
        }
        const double DWmag = WmagNew - WmagPrev;
        const double DK = KNew - KPrev;
        const double QcStep = New[3] - State[3];
        const double QlStep = New[4] - State[4];
        const double WsrcStep = New[5] - State[5];
        const double WmechExtStep = New[6] - State[6];
        const double WemStep = New[7] - State[7];
        const double ImpEmStep = New[8] - State[8];
        const double ImpExtStep = New[9] - State[9];
        const double ExtInputStep = (P.Mode == EElectroMechMode::Free) ? WmechExtStep : (DK - WemStep);
        const double Residual = WsrcStep + ExtInputStep - (DWmag + DK + QcStep + QlStep);
        const double Scale = std::max({1.0, std::abs(WsrcStep), std::abs(ExtInputStep), std::abs(DWmag),
            std::abs(DK), std::abs(QcStep), std::abs(QlStep)});
        const double Tol = kElectroMechEnergyResidualAbsTolJ + kElectroMechEnergyResidualScaleRelTol * Scale;
        for (double X : {QcStep, QlStep, WsrcStep, WmechExtStep, WemStep, Residual, DWmag, DK})
            if (!IsFiniteNumber(X))
            {
                OutResult.StatusCode = "REFUSED_OVERFLOW";
                return Refuse(OutStatus, "REFUSED_OVERFLOW", "energy ledger overflowed");
            }
        if (std::abs(Residual) > Tol)
        {
            OutResult.StatusCode = "REFUSED_LEDGER_RESIDUAL";
            return Refuse(OutStatus, "REFUSED_LEDGER_RESIDUAL", "energy ledger residual exceeded tolerance");
        }
        MaxStepRes = std::max(MaxStepRes, std::abs(Residual));
        for (int J : {3, 4, 5, 6, 7})
            if (std::abs(New[J]) > kElectroMechMaxAbsEnergyJ)
            {
                OutResult.StatusCode = "REFUSED_OVERFLOW";
                return Refuse(OutStatus, "REFUSED_OVERFLOW", "cumulative energy/work overflow");
            }
        ElectromechanicalStepView SV;
        SV.Step = KStep; SV.TStartS = Tau; SV.TEndS = Tau + Dt;
        SV.IBeforeA = IOld; SV.IAfterA = INew; SV.VBefore = VOld; SV.VAfter = VNew;
        SV.QBefore = QOld; SV.QAfter = QNew;
        SV.WmagBeforeJ = WmagPrev; SV.WmagAfterJ = WmagNew;
        SV.KBeforeJ = KPrev; SV.KAfterJ = KNew;
        SV.DeltaWmagJ = DWmag; SV.DeltaKJ = DK;
        SV.QCoilJ = QcStep; SV.QLoadJ = QlStep; SV.WSourceJ = WsrcStep;
        SV.ExternalMechanicalWorkInputJ = ExtInputStep;
        SV.WMechExtFreeJ = WmechExtStep; SV.WEMMechJ = WemStep;
        SV.ImpulseEM = ImpEmStep; SV.ImpulseExt = ImpExtStep;
        SV.EnergyResidualJ = Residual;
        SV.FluxLinkageAfterWb = LNew * INew + LambdaExt(P, QNew);
        OutResult.Steps.push_back(SV);
        State = New;
        WmagPrev = WmagNew; KPrev = KNew;
        Tau += Dt;
    }
    const double IF = State[0], VF = State[1], QF = State[2];
    const double WmagF = 0.5 * LValue(P, QF) * IF * IF;
    const double KF = 0.5 * P.Mass * VF * VF;
    const double DWmagTot = WmagF - Wmag0;
    const double DKTot = KF - K0;
    const double QcTot = State[3], QlTot = State[4], WsrcTot = State[5];
    const double WmechExtTot = State[6], WemTot = State[7];
    const double ImpEmTot = State[8], ImpExtTot = State[9];
    const double ExtInputTot = (P.Mode == EElectroMechMode::Free) ? WmechExtTot : (DKTot - WemTot);
    const double CumResidual = WsrcTot + ExtInputTot - (DWmagTot + DKTot + QcTot + QlTot);
    const double ScaleTot = std::max({1.0, std::abs(WsrcTot), std::abs(ExtInputTot),
        std::abs(DWmagTot), std::abs(DKTot), std::abs(QcTot), std::abs(QlTot)});
    if (std::abs(CumResidual) > kElectroMechEnergyResidualAbsTolJ + kElectroMechEnergyResidualScaleRelTol * ScaleTot)
    {
        OutResult.StatusCode = "REFUSED_LEDGER_RESIDUAL";
        return Refuse(OutStatus, "REFUSED_LEDGER_RESIDUAL", "cumulative energy ledger residual exceeded");
    }
    const double PInit = P.Mass * VEff0, PFinal = P.Mass * VF;
    const double MomChange = PFinal - PInit;
    double MomResidual = 0.0, HolderReaction = -ImpEmTot, ActuatorConstraint = 0.0;
    if (P.Mode == EElectroMechMode::Free)
    {
        MomResidual = MomChange - (ImpEmTot + ImpExtTot);
    }
    else
    {
        ActuatorConstraint = -ImpEmTot;
        MomResidual = MomChange - (ImpEmTot + ActuatorConstraint);
    }
    OutResult.bOk = true;
    OutResult.StatusCode = "OK";
    OutResult.StepsCompleted = P.Steps;
    OutResult.TFinalS = Tau;
    OutResult.FinalCurrentA = IF; OutResult.FinalVelocity = VF; OutResult.FinalQ = QF;
    OutResult.FinalFluxLinkageWb = LValue(P, QF) * IF + LambdaExt(P, QF);
    OutResult.FinalWmagJ = WmagF; OutResult.FinalKineticEnergyJ = KF;
    OutResult.DeltaWmagJ = DWmagTot; OutResult.DeltaKJ = DKTot;
    OutResult.QCoilTotalJ = QcTot; OutResult.QLoadTotalJ = QlTot; OutResult.QTotalLossJ = QcTot + QlTot;
    OutResult.WSourceTotalJ = WsrcTot; OutResult.WEMMechTotalJ = WemTot;
    OutResult.WMechExtFreeTotalJ = WmechExtTot;
    OutResult.ExternalMechanicalWorkInputJ = ExtInputTot;
    OutResult.ExternalMechanicalWorkOutputJ = -ExtInputTot;
    OutResult.MechanicalWorkOutToLoadJ = (P.Mode == EElectroMechMode::Free && WmechExtTot < 0.0) ? -WmechExtTot : 0.0;
    OutResult.EnergyResidualJ = CumResidual;
    OutResult.MaxStepEnergyResidualJ = MaxStepRes;
    OutResult.CompensationJ = 0.0;
    OutResult.ImpulseEMTotal = ImpEmTot; OutResult.ImpulseExtTotal = ImpExtTot;
    OutResult.GeneralizedMomentumInitial = PInit; OutResult.GeneralizedMomentumFinal = PFinal;
    OutResult.GeneralizedMomentumChange = MomChange;
    OutResult.MomentumBalanceResidual = MomResidual;
    OutResult.ExternalAnchoredHolderReactionImpulse = HolderReaction;
    OutResult.ExternalActuatorConstraintImpulse = ActuatorConstraint;
    OutResult.bLosslessElectR0 = (P.RCoil == 0.0 && P.RLoad == 0.0);
    OutResult.LMin = LMin;
    return Ok(OutStatus);
}
} // namespace em
} // namespace spf
