#include "spf/FiniteStorage.h"
#include "spf/RLC.h"

#include <algorithm>
#include <cmath>
#include <limits>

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
bool Ok(EmStatus& S)
{
    S.bOk = true; S.Code = "OK"; S.Message.clear(); return true;
}
struct Normalized
{
    EFiniteTopology Topo = EFiniteTopology::Bad;
    int Steps = 1;
    double DtS = 0.0, TEndS = 0.0;
    double ECap = 0.0, EAvail = 0.0, Voc = 0.0, Rint = 0.0, Imax = 0.0, Pmax = 0.0;
    double Rcoil = 0.0, Rload = 0.0, Rtot = 0.0, L = 0.0, C = 0.0, Q0 = 0.0, I0 = 0.0;
    EFiniteDepletionPolicy Policy = EFiniteDepletionPolicy::EventSplitResistorOnly;
};
double CircuitU(EFiniteTopology T, double q, double i, double L, double C)
{
    double e = 0.0;
    if (T == EFiniteTopology::RC || T == EFiniteTopology::RLC) e += 0.5 * q * q / C;
    if (T == EFiniteTopology::RL || T == EFiniteTopology::RLC) e += 0.5 * L * i * i;
    return e;
}
void PowerRange(double V, double Rint, double Imin, double Imax, double& OutMin, double& OutMax)
{
    auto F = [&](double Y) { return Y * (V - Rint * Y); };
    double A = F(Imin), B = F(Imax);
    OutMin = std::min(A, B); OutMax = std::max(A, B);
    if (Rint > 0.0)
    {
        const double Ystar = V / (2.0 * Rint);
        if (Imin <= Ystar && Ystar <= Imax)
        {
            const double Vv = F(Ystar);
            OutMin = std::min(OutMin, Vv); OutMax = std::max(OutMax, Vv);
        }
    }
}
struct TrialState { double E = 0.0, Q = 0.0, I = 0.0; };
struct TrialResult
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    bool bHasAdmissible = false;
    double AdmissibleS = 0.0;
    double RequestedDuration = 0.0, ActiveDuration = 0.0;
    bool bDepletedSplit = false;
    bool bHasDepletedAt = false;
    double DepletedAt = 0.0;
    double EBefore = 0.0, EAfter = 0.0, DeltaE = 0.0;
    double Q = 0.0, I = 0.0, TermI = 0.0, TermV = 0.0, TermP = 0.0;
    double WSource = 0.0, WTerm = 0.0, QInt = 0.0, QCoil = 0.0, QLoad = 0.0, QTotal = 0.0;
    double UBefore = 0.0, UAfter = 0.0, DeltaU = 0.0;
    double ResLocal = 0.0, ResFull = 0.0, ResSrc = 0.0, ResTerm = 0.0;
};
TrialResult RefuseT(const char* Code, const std::string& Msg, bool bHasAdm = false, double Adm = 0.0)
{
    TrialResult o; o.bOk = false; o.StatusCode = Code; o.Reason = Msg;
    o.bHasAdmissible = bHasAdm; o.AdmissibleS = Adm; return o;
}

bool Validate(const FiniteStorageProtocol& P, Normalized& Out, EmStatus& St)
{
    if (P.bE2Motor)
        return Refuse(St, "REFUSED_E2_COUPLING_NOT_IMPLEMENTED", "E2 motor coupling under finite reservoir is NOT_RUN/NOT_IMPLEMENTED in this gate");
    if (P.bBatteryChemistry)
        return Refuse(St, "REFUSED_BATTERY_CHEMISTRY_NOT_MODELED", "battery chemistry/SoC-voltage/aging/temperature-capacity not modeled; reduced electrical energy reservoir only");
    if (P.bRecharge || P.bExternalInput)
        return Refuse(St, "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "discharge-only finite reservoir; recharge/regeneration/generator charging/external input is not implemented");
    if (P.Topology == EFiniteTopology::Bad)
        return Refuse(St, "REFUSED_INVALID_PROTOCOL", "topology must be resistor/rc/rl/rlc");
    if (P.Topology == EFiniteTopology::Unsupported)
        return Refuse(St, "REFUSED_UNSUPPORTED_TOPOLOGY", "only resistor/rc/rl/rlc loads are supported");
    if (P.Steps < 1 || P.Steps > kFiniteStorageStepsMax)
        return Refuse(St, "REFUSED_BUDGET_EXCEEDED", "steps must be integer in [1,10000]");
    if (!IsFiniteNumber(P.DtS)) return Refuse(St, "REFUSED_NONFINITE", "dt_s must be finite");
    if (P.DtS < kFiniteStorageDtMinS || P.DtS > kFiniteStorageDtMaxS)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "dt_s outside declared range");
    if (!IsFiniteNumber(P.ECapacityJ) || !IsFiniteNumber(P.EAvailableJ))
        return Refuse(St, "REFUSED_NONFINITE", "E_capacity_J and E_available_J must be finite");
    if (P.ECapacityJ <= 0.0 || P.ECapacityJ < kFiniteStorageECapMinJ || P.ECapacityJ > kFiniteStorageEnergyMaxJ)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "E_capacity_J must be >0 within declared bounds");
    if (P.EAvailableJ < 0.0 || P.EAvailableJ > P.ECapacityJ)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "E_available_J must satisfy 0<=E<=E_capacity_J");
    if (!IsFiniteNumber(P.VocV)) return Refuse(St, "REFUSED_NONFINITE", "V_oc_V must be finite");
    if (P.VocV <= 0.0 || P.VocV > kFiniteStorageVMax)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "V_oc_V must be >0 within declared bounds");
    if (!IsFiniteNumber(P.RintOhm)) return Refuse(St, "REFUSED_NONFINITE", "R_int_ohm must be finite");
    if (P.RintOhm < 0.0 || P.RintOhm > kFiniteStorageRMaxOhm)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "R_int_ohm must be nonnegative within declared bounds");
    if (!IsFiniteNumber(P.ImaxA) || !IsFiniteNumber(P.PterminalMaxW))
        return Refuse(St, "REFUSED_NONFINITE", "i_max_A and P_terminal_max_W must be finite");
    if (P.ImaxA <= 0.0 || P.ImaxA > kFiniteStorageIMax || P.PterminalMaxW <= 0.0 || P.PterminalMaxW > kFiniteStoragePMaxW)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "i_max_A and P_terminal_max_W must be >0 within bounds");
    if (!IsFiniteNumber(P.RcoilOhm) || !IsFiniteNumber(P.RloadOhm))
        return Refuse(St, "REFUSED_NONFINITE", "circuit resistances must be finite");
    if (P.RcoilOhm < 0.0 || P.RloadOhm < 0.0 || P.RcoilOhm > kFiniteStorageRMaxOhm || P.RloadOhm > kFiniteStorageRMaxOhm)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "circuit resistances must be nonnegative within bounds");
    if (P.Topology == EFiniteTopology::Resistor && P.RloadOhm <= 0.0)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "resistor topology requires external R_load_ohm > 0");
    const double RT = P.RintOhm + P.RcoilOhm + P.RloadOhm;
    if (!std::isfinite(RT) || RT > kFiniteStorageRMaxOhm)
        return Refuse(St, "REFUSED_OVERFLOW", "total resistance overflow");
    if ((P.Topology == EFiniteTopology::RC || P.Topology == EFiniteTopology::RL || P.Topology == EFiniteTopology::RLC) && RT <= 0.0)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "rc/rl/rlc finite-source coupling requires R_int+R_coil+R_load>0");
    double L = 0.0, C = 0.0;
    if (P.Topology == EFiniteTopology::RL || P.Topology == EFiniteTopology::RLC)
    {
        if (!IsFiniteNumber(P.LH)) return Refuse(St, "REFUSED_NONFINITE", "L_H must be finite");
        if (P.LH <= 0.0 || P.LH < kFiniteStorageLMinH || P.LH > kFiniteStorageLMaxH)
            return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "L_H must be >0 within bounds");
        L = P.LH;
    }
    else
    {
        if (!IsFiniteNumber(P.LH)) return Refuse(St, "REFUSED_NONFINITE", "L_H must be finite");
        if (P.LH != 0.0) return Refuse(St, "REFUSED_INVALID_PROTOCOL", "L_H must be absent/0 for this topology");
    }
    if (P.Topology == EFiniteTopology::RC || P.Topology == EFiniteTopology::RLC)
    {
        if (!IsFiniteNumber(P.CF)) return Refuse(St, "REFUSED_NONFINITE", "C_F must be finite");
        if (P.CF <= 0.0 || P.CF < kFiniteStorageCMinF || P.CF > kFiniteStorageCMaxF)
            return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "C_F must be >0 within bounds");
        C = P.CF;
    }
    else
    {
        if (!IsFiniteNumber(P.CF)) return Refuse(St, "REFUSED_NONFINITE", "C_F must be finite");
        if (P.CF != 0.0) return Refuse(St, "REFUSED_INVALID_PROTOCOL", "C_F must be absent/0 for this topology");
    }
    double q0 = (P.Topology == EFiniteTopology::RC || P.Topology == EFiniteTopology::RLC) ? P.Q0C : 0.0;
    double i0 = (P.Topology == EFiniteTopology::RL || P.Topology == EFiniteTopology::RLC) ? P.I0A : 0.0;
    if (!IsFiniteNumber(q0) || !IsFiniteNumber(i0))
        return Refuse(St, "REFUSED_NONFINITE", "initial circuit state must be finite");
    if (std::abs(q0) > kRlcQMax || std::abs(i0) > kFiniteStorageIMax)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "initial circuit state outside bounds");
    if (P.Topology == EFiniteTopology::Resistor && (P.Q0C != 0.0 || P.I0A != 0.0))
        return Refuse(St, "REFUSED_INVALID_PROTOCOL", "resistor topology has no q0/i0 storage");
    if (P.Topology == EFiniteTopology::RLC)
    {
        if (P.Q0C != 0.0 || P.I0A != 0.0)
            return Refuse(St, "REFUSED_SOURCE_RLC_UNSUPPORTED_SCOPE", "finite-source RLC supported only zero initial state (q0=0,i0=0)");
        if (RT * RT < 4.0 * L / C * (1.0 - 1.0e-14))
            return Refuse(St, "REFUSED_SOURCE_RLC_UNSUPPORTED_SCOPE", "finite-source RLC supported only non-oscillatory overdamped/critical R_total^2 >= 4L/C");
    }
    if (P.DepletionPolicy == EFiniteDepletionPolicy::Bad)
        return Refuse(St, "REFUSED_INVALID_PROTOCOL", "depletion_policy must be event_split_resistor_only/rollback");
    Out.Topo = P.Topology; Out.Steps = P.Steps; Out.DtS = P.DtS; Out.TEndS = P.DtS * P.Steps;
    Out.ECap = P.ECapacityJ; Out.EAvail = P.EAvailableJ; Out.Voc = P.VocV; Out.Rint = P.RintOhm;
    Out.Imax = P.ImaxA; Out.Pmax = P.PterminalMaxW; Out.Rcoil = P.RcoilOhm; Out.Rload = P.RloadOhm;
    Out.Rtot = RT; Out.L = L; Out.C = C; Out.Q0 = q0; Out.I0 = i0; Out.Policy = P.DepletionPolicy;
    return Ok(St);
}

TrialResult TrialInterval(const Normalized& P, const TrialState& State, double h)
{
    const double V = P.Voc, Rint = P.Rint, Rc = P.Rcoil, Rl = P.Rload, Rt = P.Rtot;
    const double L = P.L, C = P.C;
    const double EStart = State.E, q = State.Q, i = State.I;
    if (EStart <= 0.0)
    {
        TrialResult o = RefuseT("REFUSED_SOURCE_DEPLETED", "reservoir has no available energy", true, 0.0);
        return o;
    }
    const double U0 = CircuitU(P.Topo, q, i, L, C);
    TrialResult o;
    if (P.Topo == EFiniteTopology::Resistor)
    {
        const double ic = V / Rt;
        const double Vterm = V - Rint * ic;
        const double Pterm = Vterm * ic;
        const double Pint = Rint * ic * ic;
        const double Pcoil = Rc * ic * ic;
        const double Pload = Rl * ic * ic;
        const double Psrc = V * ic;
        if (ic < 0.0) return RefuseT("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "negative terminal current/recharge not supported", true, 0.0);
        if (Pterm < 0.0) return RefuseT("REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER", "negative terminal power not supported", true, 0.0);
        if (ic > P.Imax) return RefuseT("REFUSED_SOURCE_OVERCURRENT", "constant load current exceeds i_max_A", true, 0.0);
        if (Pterm > P.Pmax) return RefuseT("REFUSED_SOURCE_OVERPOWER", "terminal power exceeds P_terminal_max_W", true, 0.0);
        const double tDep = Psrc > 0.0 ? EStart / Psrc : std::numeric_limits<double>::infinity();
        const double Wfull = Psrc * h;
        bool bSplit = false;
        double active = h;
        if (Wfull > EStart)
        {
            if (P.Policy != EFiniteDepletionPolicy::EventSplitResistorOnly)
                return RefuseT("REFUSED_INSUFFICIENT_SOURCE_ENERGY", "reservoir energy insufficient for requested interval; rollback policy", true, tDep);
            bSplit = true; active = std::min(h, tDep);
        }
        double Wsrc, Qint, Qcoil, Qload, Wterm, Eafter, termI, termV, termP;
        bool bHasDep = false; double depTime = 0.0;
        if (bSplit)
        {
            Wsrc = Psrc * active; Qint = Pint * active; Qcoil = Pcoil * active; Qload = Pload * active;
            Wterm = Pterm * active; Eafter = 0.0;
            termI = 0.0; termV = 0.0; termP = 0.0; bHasDep = true; depTime = active;
        }
        else
        {
            Wsrc = Wfull; Qint = Pint * h; Qcoil = Pcoil * h; Qload = Pload * h;
            Wterm = Pterm * h; Eafter = EStart - Wsrc;
            termI = ic; termV = Vterm; termP = Pterm;
        }
        o.bOk = true; o.StatusCode = "OK";
        o.RequestedDuration = h; o.ActiveDuration = active; o.bDepletedSplit = bSplit;
        o.bHasDepletedAt = bHasDep; o.DepletedAt = depTime;
        o.EBefore = EStart; o.EAfter = Eafter; o.DeltaE = Eafter - EStart;
        o.Q = 0.0; o.I = 0.0; o.TermI = termI; o.TermV = termV; o.TermP = termP;
        o.WSource = Wsrc; o.WTerm = Wterm; o.QInt = Qint; o.QCoil = Qcoil; o.QLoad = Qload;
        o.QTotal = Qint + Qcoil + Qload;
        o.UBefore = 0.0; o.UAfter = 0.0; o.DeltaU = 0.0;
    }
    else
    {
        RlcProtocol RP;
        if (P.Topo == EFiniteTopology::RC) RP.Topology = ERlcTopology::RC;
        else if (P.Topo == EFiniteTopology::RL) RP.Topology = ERlcTopology::RL;
        else RP.Topology = ERlcTopology::RLC;
        RP.Steps = 1; RP.DtS = h; RP.RCoilOhm = Rt; RP.RLoadOhm = 0.0;
        RP.LH = L; RP.CF = C; RP.Q0C = q; RP.I0A = i; RP.VoltageInitialV = V;
        RlcResult RR; EmStatus RSt;
        if (!SimulateRlc(RP, RR, RSt))
            return RefuseT(RSt.Code.c_str(), RSt.Message, false, 0.0);
        const double q1 = RR.FinalQC, i1 = RR.FinalIA;
        const double Wsrc = RR.WSourceTotalJ, Qtotal = RR.QTotalJ;
        const double dU = RR.DeltaStoredEnergyJ, U1 = RR.FinalStoredEnergyJ;
        double imin = 0.0, imax = 0.0;
        if (P.Topo == EFiniteTopology::RC)
        {
            const double i0 = (V - q / C) / Rt;
            const double tau = Rt * C;
            const double x = h / tau;
            const double iend = x < 745.0 ? i0 * std::exp(-x) : 0.0;
            if (i0 < 0.0 || iend < 0.0)
                return RefuseT("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "RC current negative/recharge attempt", true, 0.0);
            imin = std::min(i0, iend); imax = std::max(i0, iend);
        }
        else if (P.Topo == EFiniteTopology::RL)
        {
            const double ieq = V / Rt;
            const double tau = L / Rt;
            const double x = h / tau;
            const double iend = ieq + (i - ieq) * (x < 745.0 ? std::exp(-x) : 0.0);
            if (i < 0.0 || iend < 0.0)
                return RefuseT("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "RL current negative/recharge attempt", true, 0.0);
            imin = std::min(i, iend); imax = std::max(i, iend);
        }
        else
        {
            if (i1 < -1.0e-12 * std::max(1.0, std::abs(V) / std::max(Rt, 1.0e-300)))
                return RefuseT("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "RLC current became negative", true, 0.0);
            const double alpha = Rt / (2.0 * L);
            const double w0sq = 1.0 / (L * C);
            const double disc = alpha * alpha - w0sq;
            double tPeak, yPeak;
            if (disc <= 1.0e-14 * std::max({alpha * alpha, w0sq, 1.0}))
            {
                tPeak = 1.0 / alpha; yPeak = V / (L * alpha * 2.718281828459045235360287471352662498);
            }
            else
            {
                const double mu = std::sqrt(disc);
                const double l1 = -alpha + mu, l2 = -alpha - mu;
                tPeak = std::log(l2 / l1) / (l1 - l2);
                yPeak = V / (L * (l1 - l2)) * (std::exp(l1 * tPeak) - std::exp(l2 * tPeak));
            }
            double ymaxInterval = std::max(i1, 0.0);
            if (h >= tPeak * (1.0 - 1.0e-12)) ymaxInterval = std::max(ymaxInterval, yPeak);
            imin = 0.0; imax = ymaxInterval;
        }
        double pmin, pmax;
        PowerRange(V, Rint, imin, imax, pmin, pmax);
        if (pmin < 0.0) return RefuseT("REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER", "negative terminal power over interval", true, 0.0);
        if (imax > P.Imax) return RefuseT("REFUSED_SOURCE_OVERCURRENT", "terminal current exceeds i_max_A", true, 0.0);
        if (pmax > P.Pmax) return RefuseT("REFUSED_SOURCE_OVERPOWER", "terminal power exceeds P_terminal_max_W", true, 0.0);
        if (Wsrc < -kFiniteStorageResidualAbsTolJ || Wsrc > EStart)
        {
            if (Wsrc < -kFiniteStorageResidualAbsTolJ)
                return RefuseT("REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "negative source work/recharge", true, 0.0);
            return RefuseT("REFUSED_INSUFFICIENT_SOURCE_ENERGY", "reservoir energy insufficient; safe switching/depletion transition not modeled", true, 0.0);
        }
        const double Qint = Rt > 0.0 ? (Rint / Rt) * Qtotal : 0.0;
        const double Qcoil = Rt > 0.0 ? (Rc / Rt) * Qtotal : 0.0;
        const double Qload = Rt > 0.0 ? (Rl / Rt) * Qtotal : 0.0;
        const double Wterm = Wsrc - Qint;
        const double Eafter = EStart - Wsrc;
        o.bOk = true; o.StatusCode = "OK";
        o.RequestedDuration = h; o.ActiveDuration = h; o.bDepletedSplit = false; o.bHasDepletedAt = false;
        o.EBefore = EStart; o.EAfter = Eafter; o.DeltaE = Eafter - EStart;
        o.Q = q1; o.I = i1;
        o.TermI = i1; o.TermV = V - Rint * i1; o.TermP = o.TermV * o.TermI;
        o.WSource = Wsrc; o.WTerm = Wterm; o.QInt = Qint; o.QCoil = Qcoil; o.QLoad = Qload; o.QTotal = Qtotal;
        o.UBefore = U0; o.UAfter = U1; o.DeltaU = dU;
    }
    o.ResLocal = o.DeltaE + o.WTerm + o.QInt;
    o.ResFull = o.DeltaE + o.DeltaU + o.QInt + o.QCoil + o.QLoad;
    o.ResSrc = o.WSource - (o.WTerm + o.QInt);
    o.ResTerm = o.WTerm - (o.DeltaU + o.QCoil + o.QLoad);
    const double scale = std::max({1.0, std::abs(o.WSource), std::abs(o.EBefore), std::abs(o.EAfter),
                                   std::abs(o.QInt), std::abs(o.QCoil), std::abs(o.QLoad), std::abs(o.DeltaU)});
    const double tol = kFiniteStorageResidualAbsTolJ + kFiniteStorageResidualScaleRelTol * scale;
    if (std::max({std::abs(o.ResLocal), std::abs(o.ResFull), std::abs(o.ResSrc), std::abs(o.ResTerm)}) > tol)
        return RefuseT("REFUSED_ENERGY_LEDGER_RESIDUAL", "energy ledger residual exceeds tolerance", true, 0.0);
    return o;
}

double AdmissibleBound(const Normalized& P, const TrialState& State, double h)
{
    if (P.Topo == EFiniteTopology::Resistor)
    {
        const double ic = P.Voc / P.Rtot;
        const double Psrc = P.Voc * ic;
        return Psrc > 0.0 ? std::min(h, State.E / Psrc) : h;
    }
    double probe = std::max(kFiniteStorageDtMinS, std::min(h, kFiniteStorageDtMinS));
    if (probe > h) probe = h;
    if (probe > 0.0 && !TrialInterval(P, State, probe).bOk) return 0.0;
    double lo = 0.0, hi = h;
    for (int K = 0; K < 55; ++K)
    {
        const double mid = 0.5 * (lo + hi);
        if (mid < kFiniteStorageDtMinS) { hi = mid; continue; }
        if (TrialInterval(P, State, mid).bOk) lo = mid; else hi = mid;
    }
    return lo;
}

TrialResult StepInterval(const Normalized& P, const TrialState& State, double h)
{
    TrialResult r = TrialInterval(P, State, h);
    if (r.bOk) return r;
    if (P.Topo == EFiniteTopology::Resistor)
    {
        if (r.StatusCode == "REFUSED_INSUFFICIENT_SOURCE_ENERGY")
        {
            r.bHasAdmissible = true; r.AdmissibleS = AdmissibleBound(P, State, h);
        }
        else if (!r.bHasAdmissible)
        {
            r.bHasAdmissible = true; r.AdmissibleS = 0.0;
        }
    }
    else
    {
        if (!r.bHasAdmissible || r.AdmissibleS == 0.0)
        {
            r.bHasAdmissible = true; r.AdmissibleS = AdmissibleBound(P, State, h);
        }
    }
    return r;
}
} // namespace

bool SimulateFiniteStorage(const FiniteStorageProtocol& Protocol, FiniteStorageResult& OutResult, EmStatus& OutStatus)
{
    OutResult = FiniteStorageResult{};
    OutStatus = EmStatus{};
    Normalized P;
    if (!Validate(Protocol, P, OutStatus))
    {
        OutResult.bOk = false; OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message;
        return false;
    }
    const char* TopoName = P.Topo == EFiniteTopology::Resistor ? "resistor" :
        (P.Topo == EFiniteTopology::RC ? "rc" : (P.Topo == EFiniteTopology::RL ? "rl" : "rlc"));
    OutResult.Topology = TopoName; OutResult.Steps = P.Steps; OutResult.DtS = P.DtS; OutResult.TotalDurationS = P.TEndS;
    OutResult.ECapacityJ = P.ECap; OutResult.InitialReservoirEnergyJ = P.EAvail;
    OutResult.VocV = P.Voc; OutResult.RintOhm = P.Rint; OutResult.RcoilOhm = P.Rcoil; OutResult.RloadOhm = P.Rload;
    OutResult.RtotalOhm = P.Rtot; OutResult.LH = P.L; OutResult.CF = P.C;
    TrialState St0{P.EAvail, P.Q0, P.I0};
    OutResult.InitialCircuitStoredEnergyJ = CircuitU(P.Topo, P.Q0, P.I0, P.L, P.C);
    TrialState Cur = St0;
    double Wsrc = 0.0, Wterm = 0.0, Qint = 0.0, Qcoil = 0.0, Qload = 0.0, Qtotal = 0.0, dU = 0.0;
    double maxRes = 0.0, activeTotal = 0.0, timeAccum = 0.0;
    bool bSplitAny = false; bool bHasDep = false; double depAt = 0.0;
    for (int K = 0; K < P.Steps; ++K)
    {
        TrialResult Rr = StepInterval(P, Cur, P.DtS);
        if (!Rr.bOk)
        {
            OutResult.bOk = false; OutResult.StatusCode = Rr.StatusCode; OutResult.Reason = Rr.Reason;
            OutResult.bHasAdmissibleInterval = Rr.bHasAdmissible; OutResult.AdmissibleIntervalS = Rr.AdmissibleS;
            OutStatus.bOk = false; OutStatus.Code = Rr.StatusCode; OutStatus.Message = Rr.Reason;
            return false;
        }
        Wsrc += Rr.WSource; Wterm += Rr.WTerm; Qint += Rr.QInt; Qcoil += Rr.QCoil; Qload += Rr.QLoad;
        Qtotal += Rr.QTotal; dU += Rr.DeltaU;
        maxRes = std::max({maxRes, std::abs(Rr.ResLocal), std::abs(Rr.ResFull), std::abs(Rr.ResSrc), std::abs(Rr.ResTerm)});
        if (Rr.bDepletedSplit)
        {
            bSplitAny = true;
            if (!bHasDep) { bHasDep = true; depAt = timeAccum + Rr.DepletedAt; }
        }
        FiniteStorageStepView sv;
        sv.Step = K; sv.TStartS = timeAccum; sv.TEndS = timeAccum + P.DtS;
        sv.RequestedDurationS = Rr.RequestedDuration; sv.ActiveDurationS = Rr.ActiveDuration;
        sv.bDepletedEventSplit = Rr.bDepletedSplit;
        sv.EBeforeJ = Rr.EBefore; sv.EAfterJ = Rr.EAfter; sv.DeltaReservoirEnergyJ = Rr.DeltaE;
        sv.WSourceOcJ = Rr.WSource; sv.WTerminalJ = Rr.WTerm; sv.QInternalJ = Rr.QInt;
        sv.QCoilJ = Rr.QCoil; sv.QLoadJ = Rr.QLoad; sv.DeltaCircuitStoredEnergyJ = Rr.DeltaU;
        sv.ReservoirBalanceResidualJ = Rr.ResLocal; sv.FullLedgerResidualJ = Rr.ResFull;
        sv.TerminalCurrentA = Rr.TermI; sv.TerminalVoltageV = Rr.TermV; sv.TerminalPowerW = Rr.TermP;
        sv.QC = Rr.Q; sv.IA = Rr.I;
        OutResult.StepsDetail.push_back(sv);
        activeTotal += Rr.ActiveDuration;
        Cur.E = Rr.EAfter; Cur.Q = Rr.Q; Cur.I = Rr.I;
        timeAccum += P.DtS;
    }
    const double Efinal = Cur.E;
    const double Ufinal = CircuitU(P.Topo, Cur.Q, Cur.I, P.L, P.C);
    const double dE = Efinal - P.EAvail;
    const double ResLocal = dE + Wterm + Qint;
    const double ResFull = dE + dU + Qint + Qcoil + Qload;
    const double ResSrc = Wsrc - (Wterm + Qint);
    const double ResTerm = Wterm - (dU + Qcoil + Qload);
    const double scale = std::max({1.0, std::abs(P.EAvail), std::abs(Efinal), std::abs(Wsrc),
                                   std::abs(Qint), std::abs(Qcoil), std::abs(Qload), std::abs(dU)});
    const double tol = kFiniteStorageResidualAbsTolJ + kFiniteStorageResidualScaleRelTol * scale;
    if (std::max({std::abs(ResLocal), std::abs(ResFull), std::abs(ResSrc), std::abs(ResTerm)}) > tol)
    {
        OutResult.bOk = false; OutResult.StatusCode = "REFUSED_ENERGY_LEDGER_RESIDUAL";
        OutResult.Reason = "aggregate energy ledger residual exceeds tolerance";
        OutStatus.bOk = false; OutStatus.Code = OutResult.StatusCode; OutStatus.Message = OutResult.Reason;
        return false;
    }
    OutResult.FinalReservoirEnergyJ = Efinal; OutResult.DeltaReservoirEnergyJ = dE;
    OutResult.FinalQC = Cur.Q; OutResult.FinalIA = Cur.I;
    OutResult.FinalCircuitStoredEnergyJ = Ufinal; OutResult.DeltaCircuitStoredEnergyJ = dU;
    const auto& Last = OutResult.StepsDetail.back();
    OutResult.FinalTerminalCurrentA = Last.TerminalCurrentA;
    OutResult.FinalTerminalVoltageV = Last.TerminalVoltageV;
    OutResult.FinalTerminalPowerW = Last.TerminalPowerW;
    OutResult.WSourceOcTotalJ = Wsrc; OutResult.WTerminalTotalJ = Wterm;
    OutResult.QInternalTotalJ = Qint; OutResult.QCoilTotalJ = Qcoil; OutResult.QLoadTotalJ = Qload;
    OutResult.QCircuitResistiveTotalJ = Qcoil + Qload;
    OutResult.ReservoirBalanceResidualJ = ResLocal; OutResult.FullLedgerResidualJ = ResFull;
    OutResult.SourceWorkResidualJ = ResSrc; OutResult.CircuitTerminalResidualJ = ResTerm;
    OutResult.MaxStepLedgerResidualJ = maxRes; OutResult.CompensationJ = 0.0;
    OutResult.bDepletedEventSplit = bSplitAny; OutResult.bHasDepletedAtTime = bHasDep; OutResult.DepletedAtTimeS = depAt;
    OutResult.ActiveDurationTotalS = activeTotal; OutResult.RequestedDurationTotalS = P.TEndS;
    OutResult.bOk = true; OutResult.StatusCode = "OK"; OutResult.Reason.clear();
    return Ok(OutStatus);
}
} // namespace em
} // namespace spf
