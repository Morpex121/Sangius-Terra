#include "spf/RLC.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace spf
{
namespace em
{
namespace
{
using Matrix = std::vector<std::vector<double>>;

bool Refuse(EmStatus& S, const char* Code, const std::string& Msg)
{
    S.bOk = false; S.Code = Code; S.Message = Msg; return false;
}
bool Ok(EmStatus& S)
{
    S.bOk = true; S.Code = "OK"; S.Message.clear(); return true;
}
Matrix Identity(int N)
{
    Matrix I(static_cast<std::size_t>(N), std::vector<double>(static_cast<std::size_t>(N), 0.0));
    for (int i = 0; i < N; ++i) I[static_cast<std::size_t>(i)][static_cast<std::size_t>(i)] = 1.0;
    return I;
}
Matrix MatMul(const Matrix& A, const Matrix& B)
{
    const int N = static_cast<int>(A.size());
    Matrix C(static_cast<std::size_t>(N), std::vector<double>(static_cast<std::size_t>(N), 0.0));
    for (int i = 0; i < N; ++i)
        for (int k = 0; k < N; ++k)
        {
            const double aik = A[static_cast<std::size_t>(i)][static_cast<std::size_t>(k)];
            if (aik == 0.0) continue;
            for (int j = 0; j < N; ++j)
                C[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] +=
                    aik * B[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)];
        }
    return C;
}
bool ExpMatrix(const Matrix& A, Matrix& Out)
{
    const int N = static_cast<int>(A.size());
    if (N == 0) return false;
    for (const auto& row : A)
    {
        if (static_cast<int>(row.size()) != N) return false;
        for (double x : row) if (!std::isfinite(x)) return false;
    }
    double norm = 0.0;
    for (const auto& row : A)
    {
        double s = 0.0;
        for (double x : row) s += std::abs(x);
        if (s > norm) norm = s;
    }
    if (norm == 0.0) { Out = Identity(N); return true; }
    int s = 0;
    double scaledNorm = norm;
    while (scaledNorm > 0.5 && s < kRlcExpmMaxSquarings) { scaledNorm *= 0.5; ++s; }
    if (s >= kRlcExpmMaxSquarings && scaledNorm > 0.5) return false;
    const double factor = std::ldexp(1.0, -s);
    Matrix B(static_cast<std::size_t>(N), std::vector<double>(static_cast<std::size_t>(N), 0.0));
    for (int i = 0; i < N; ++i)
        for (int j = 0; j < N; ++j)
            B[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] =
                A[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] * factor;
    Matrix P = Identity(N);
    Matrix T = Identity(N);
    for (int k = 1; k <= kRlcExpmTerms; ++k)
    {
        T = MatMul(T, B);
        const double invK = 1.0 / static_cast<double>(k);
        double maxT = 0.0;
        for (int i = 0; i < N; ++i)
            for (int j = 0; j < N; ++j)
            {
                T[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] *= invK;
                P[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] +=
                    T[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
                const double at = std::abs(T[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)]);
                if (at > maxT) maxT = at;
            }
        double maxP = 0.0;
        for (int i = 0; i < N; ++i)
            for (int j = 0; j < N; ++j)
            {
                const double ap = std::abs(P[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)]);
                if (ap > maxP) maxP = ap;
            }
        if (maxT <= 1.0e-18 * std::max(1.0, maxP)) break;
    }
    for (int i = 0; i < s; ++i) P = MatMul(P, P);
    for (const auto& row : P)
        for (double x : row)
            if (!std::isfinite(x)) return false;
    Out = P;
    return true;
}
struct F1Parts { double F1 = 0.0, J1 = 0.0, J2 = 0.0; };
F1Parts F1Series(double x)
{
    F1Parts o;
    if (x < 1.0e-3)
    {
        const double x2 = x * x, x3 = x2 * x, x4 = x3 * x, x5 = x4 * x, x6 = x5 * x, x7 = x6 * x;
        o.F1 = x - x2 / 2.0 + x3 / 6.0 - x4 / 24.0 + x5 / 120.0 - x6 / 720.0 + x7 / 5040.0;
        o.J1 = x2 / 2.0 - x3 / 6.0 + x4 / 24.0 - x5 / 120.0 + x6 / 720.0 - x7 / 5040.0;
        o.J2 = x3 / 3.0 - x4 / 4.0 + 7.0 * x5 / 60.0 - x6 / 24.0 + 31.0 * x7 / 2520.0;
        return o;
    }
    const double e = (x < 745.0) ? std::exp(-x) : 0.0;
    const double e2 = (x < 372.0) ? std::exp(-2.0 * x) : 0.0;
    o.F1 = 1.0 - e;
    o.J1 = x - o.F1;
    const double g2 = 0.5 * (1.0 - e2);
    o.J2 = x - 2.0 * o.F1 + g2;
    return o;
}
struct SegResult
{
    bool bOk = false;
    const char* Code = "OK";
    std::string Reason;
    double QNew = 0.0;
    double INew = 0.0;
    double WSourceJ = 0.0;
    double QTotalJ = 0.0;
};
SegResult RcSegment(double q, double V, double R, double C, double h)
{
    SegResult o;
    const double tau = R * C;
    const double x = h / tau;
    if (x == 0.0) { o.bOk = true; o.QNew = q; o.INew = 0.0; return o; }
    const double e = (x < 745.0) ? std::exp(-x) : 0.0;
    const double qEq = C * V;
    const double i0 = (V - q / C) / R;
    const double q1 = qEq + (q - qEq) * e;
    const double i1 = i0 * e;
    const double g2 = (x < 372.0) ? -0.5 * std::expm1(-2.0 * x) : 0.5;
    const double I2 = i0 * i0 * tau * g2;
    o.bOk = true; o.QNew = q1; o.INew = i1; o.WSourceJ = V * (q1 - q); o.QTotalJ = R * I2;
    return o;
}
SegResult RlSegment(double i, double V, double R, double L, double h)
{
    SegResult o;
    const double tau = L / R;
    const double x = h / tau;
    if (x == 0.0) { o.bOk = true; o.INew = i; return o; }
    const F1Parts p = F1Series(x);
    const double iEq = V / R;
    const double d = i - iEq;
    const double i1 = i - d * p.F1;
    const double intI = tau * (i * x - d * p.J1);
    const double W = V * intI;
    const double bracket = i * i * x - 2.0 * i * d * p.J1 + d * d * p.J2;
    o.bOk = true; o.INew = i1; o.WSourceJ = W; o.QTotalJ = L * bracket;
    return o;
}
SegResult RlcSegment(double q, double i, double V, double R, double L, double C, double h)
{
    SegResult o;
    const double x = q - C * V;
    const double y = i;
    if (x == 0.0 && y == 0.0 && V == 0.0)
    {
        o.bOk = true; o.QNew = q; o.INew = i; return o;
    }
    const double w0sq = 1.0 / (L * C);
    const double w0 = std::sqrt(w0sq);
    const double alpha = R / (2.0 * L);
    if (R == 0.0)
    {
        const double arg = w0 * h;
        if (!std::isfinite(arg)) { o.Code = "REFUSED_OVERFLOW"; o.Reason = "lossless phase argument overflow"; return o; }
        const double c = std::cos(arg), s = std::sin(arg);
        const double x1 = x * c + (y / w0) * s;
        const double y1 = -x * w0 * s + y * c;
        const double q1 = x1 + C * V;
        o.bOk = true; o.QNew = q1; o.INew = y1; o.WSourceJ = V * (q1 - q); o.QTotalJ = 0.0;
        return o;
    }
    Matrix A2 = {{0.0, h}, {-w0sq * h, -2.0 * alpha * h}};
    Matrix E2;
    if (!ExpMatrix(A2, E2))
    {
        o.Code = "REFUSED_OVERFLOW"; o.Reason = "state transition matrix exponential failed"; return o;
    }
    const double x1 = E2[0][0] * x + E2[0][1] * y;
    const double y1 = E2[1][0] * x + E2[1][1] * y;
    const double q1 = x1 + C * V;
    Matrix B4 = {
        {0.0, 2.0 * h, 0.0, 0.0},
        {-w0sq * h, -2.0 * alpha * h, h, 0.0},
        {0.0, -2.0 * w0sq * h, -4.0 * alpha * h, 0.0},
        {0.0, 0.0, h, 0.0},
    };
    Matrix M4;
    if (!ExpMatrix(B4, M4))
    {
        o.Code = "REFUSED_OVERFLOW"; o.Reason = "energy integral matrix exponential failed"; return o;
    }
    double I2 = M4[3][0] * x * x + M4[3][1] * x * y + M4[3][2] * y * y;
    if (!std::isfinite(I2)) { o.Code = "REFUSED_OVERFLOW"; o.Reason = "dissipation integral nonfinite"; return o; }
    if (I2 < 0.0 && std::abs(I2) <= 1.0e-14 * std::max(1.0, h * (std::abs(y) + std::abs(x) * w0) * (std::abs(y) + std::abs(x) * w0)))
        I2 = 0.0;
    if (I2 < 0.0) { o.Code = "REFUSED_ENERGY_LEDGER_RESIDUAL"; o.Reason = "negative Joule integral"; return o; }
    o.bOk = true; o.QNew = q1; o.INew = y1; o.WSourceJ = V * (q1 - q); o.QTotalJ = R * I2;
    return o;
}

struct Normalized
{
    ERlcTopology Topo = ERlcTopology::Bad;
    int Steps = 1;
    double DtS = 0.0, TEndS = 0.0;
    double RCoil = 0.0, RLoad = 0.0, RTotal = 0.0;
    double L = 0.0, C = 0.0;
    double Q0 = 0.0, I0 = 0.0, V0 = 0.0;
    std::vector<RlcEvent> Events;
};

bool Validate(const RlcProtocol& P, Normalized& Out, EmStatus& St)
{
    if (P.bTopologyEvent)
        return Refuse(St, "REFUSED_TOPOLOGY_EVENT_NOT_MODELED", "switching/topology jumps/disconnect/impulse are not modeled");
    if (P.Topology == ERlcTopology::Bad)
        return Refuse(St, "REFUSED_INVALID_PROTOCOL", "topology must be rc/rl/rlc");
    if (P.Topology == ERlcTopology::Unsupported)
        return Refuse(St, "REFUSED_UNSUPPORTED_TOPOLOGY", "only series rc/rl/rlc passive topologies are supported");
    if (P.Steps < 1 || P.Steps > kRlcStepsMax)
        return Refuse(St, "REFUSED_BUDGET_EXCEEDED", "steps must be integer in [1,10000]");
    if (!IsFiniteNumber(P.DtS)) return Refuse(St, "REFUSED_NONFINITE", "dt_s must be finite");
    if (P.DtS < kRlcDtMinS || P.DtS > kRlcDtMaxS)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "dt_s outside declared range");
    if (!IsFiniteNumber(P.RCoilOhm) || !IsFiniteNumber(P.RLoadOhm))
        return Refuse(St, "REFUSED_NONFINITE", "resistance parameters must be finite");
    if (P.RCoilOhm < 0.0 || P.RLoadOhm < 0.0 || P.RCoilOhm > kRlcRMaxOhm || P.RLoadOhm > kRlcRMaxOhm)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "resistances must be nonnegative within declared bounds");
    const double RT = P.RCoilOhm + P.RLoadOhm;
    if (!std::isfinite(RT) || RT > kRlcRMaxOhm) return Refuse(St, "REFUSED_OVERFLOW", "total resistance overflow");
    double L = 0.0, C = 0.0;
    if (P.Topology == ERlcTopology::RL || P.Topology == ERlcTopology::RLC)
    {
        if (!IsFiniteNumber(P.LH)) return Refuse(St, "REFUSED_NONFINITE", "L_H must be finite");
        if (P.LH <= 0.0 || P.LH < kRlcLMinH || P.LH > kRlcLMaxH)
            return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "L_H must be >0 within declared bounds");
        L = P.LH;
    }
    else
    {
        if (!IsFiniteNumber(P.LH)) return Refuse(St, "REFUSED_NONFINITE", "L_H must be finite");
        if (P.LH != 0.0) return Refuse(St, "REFUSED_INVALID_PROTOCOL", "L_H must be absent/0 for rc topology");
    }
    if (P.Topology == ERlcTopology::RC || P.Topology == ERlcTopology::RLC)
    {
        if (!IsFiniteNumber(P.CF)) return Refuse(St, "REFUSED_NONFINITE", "C_F must be finite");
        if (P.CF <= 0.0 || P.CF < kRlcCMinF || P.CF > kRlcCMaxF)
            return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "C_F must be >0 within declared bounds");
        C = P.CF;
    }
    else
    {
        if (!IsFiniteNumber(P.CF)) return Refuse(St, "REFUSED_NONFINITE", "C_F must be finite");
        if (P.CF != 0.0) return Refuse(St, "REFUSED_INVALID_PROTOCOL", "C_F must be absent/0 for rl topology");
    }
    if ((P.Topology == ERlcTopology::RC || P.Topology == ERlcTopology::RL) && RT <= 0.0)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "rc/rl reduction requires R_total>0; R=0 impulse/algebraic case not modeled");
    double q0 = (P.Topology == ERlcTopology::RC || P.Topology == ERlcTopology::RLC) ? P.Q0C : 0.0;
    double i0 = (P.Topology == ERlcTopology::RL || P.Topology == ERlcTopology::RLC) ? P.I0A : 0.0;
    if (!IsFiniteNumber(q0) || !IsFiniteNumber(i0))
        return Refuse(St, "REFUSED_NONFINITE", "initial state must be finite");
    if (std::abs(q0) > kRlcQMax || std::abs(i0) > kRlcIMax)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "initial state outside declared bounds");
    if (!IsFiniteNumber(P.VoltageInitialV))
        return Refuse(St, "REFUSED_NONFINITE", "voltage_initial_V must be finite");
    if (std::abs(P.VoltageInitialV) > kRlcVMax)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "voltage_initial_V outside declared bounds");
    const double TEnd = P.DtS * static_cast<double>(P.Steps);
    if (!std::isfinite(TEnd) || TEnd > 1.0e10)
        return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "total duration outside declared bounds");
    if (static_cast<int>(P.Events.size()) > kRlcEventsMax)
        return Refuse(St, "REFUSED_BUDGET_EXCEEDED", "voltage_events exceeds max");
    std::vector<RlcEvent> evs;
    for (const auto& ev : P.Events)
    {
        if (!IsFiniteNumber(ev.TimeS) || !IsFiniteNumber(ev.VoltageV))
            return Refuse(St, "REFUSED_NONFINITE", "event time/voltage must be finite");
        if (ev.TimeS < 0.0 || ev.TimeS > TEnd)
            return Refuse(St, "REFUSED_EVENT_OUT_OF_RANGE", "event time outside [0,total_duration]");
        if (std::abs(ev.VoltageV) > kRlcVMax)
            return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "event voltage outside declared bounds");
        evs.push_back(ev);
    }
    std::sort(evs.begin(), evs.end(), [](const RlcEvent& a, const RlcEvent& b) { return a.TimeS < b.TimeS; });
    const double tolT = 1.0e-12 * std::max(1.0, TEnd);
    std::vector<RlcEvent> merged;
    for (const auto& ev : evs)
    {
        if (!merged.empty() && std::abs(ev.TimeS - merged.back().TimeS) <= tolT)
        {
            if (std::abs(ev.VoltageV - merged.back().VoltageV) > 1.0e-12 * std::max({1.0, std::abs(ev.VoltageV), std::abs(merged.back().VoltageV)}))
                return Refuse(St, "REFUSED_CONFLICTING_EVENT", "conflicting voltage events at same time");
        }
        else merged.push_back(ev);
    }
    Out.Topo = P.Topology; Out.Steps = P.Steps; Out.DtS = P.DtS; Out.TEndS = TEnd;
    Out.RCoil = P.RCoilOhm; Out.RLoad = P.RLoadOhm; Out.RTotal = RT;
    Out.L = L; Out.C = C; Out.Q0 = q0; Out.I0 = i0; Out.V0 = P.VoltageInitialV; Out.Events = merged;
    return Ok(St);
}

bool SimulateNormalized(const Normalized& P, double QStart, double IStart, double VStart, RlcResult& R, EmStatus& St)
{
    const bool bRC = P.Topo == ERlcTopology::RC;
    const bool bRL = P.Topo == ERlcTopology::RL;
    const bool bRLC = P.Topo == ERlcTopology::RLC;
    double q = QStart, i = IStart, Vcur = VStart;
    const std::vector<RlcEvent>& events = P.Events;
    std::size_t evIdx = 0;
    const double tolT = 1.0e-12 * std::max(1.0, P.TEndS);
    while (evIdx < events.size() && events[evIdx].TimeS <= tolT) { Vcur = events[evIdx].VoltageV; ++evIdx; }
    auto stored = [&](double qv, double iv) -> double
    {
        double e = 0.0;
        if (bRC || bRLC) e += qv * qv / (2.0 * P.C);
        if (bRL || bRLC) e += 0.5 * P.L * iv * iv;
        return e;
    };
    const double U0 = stored(q, i);
    double Wtot = 0.0, Qtot = 0.0, Qcoil = 0.0, Qload = 0.0;
    double maxRes = 0.0, maxAbsI = std::abs(i);
    int substeps = 0, transCalls = 0;
    R.Topology = bRC ? "rc" : (bRL ? "rl" : "rlc");
    R.Steps = P.Steps; R.DtS = P.DtS; R.TotalDurationS = P.TEndS;
    R.RCoilOhm = P.RCoil; R.RLoadOhm = P.RLoad; R.RTotalOhm = P.RTotal;
    R.LH = P.L; R.CF = P.C; R.InitialStoredEnergyJ = U0;
    R.StepsDetail.clear();
    for (int k = 0; k < P.Steps; ++k)
    {
        const double t0 = static_cast<double>(k) * P.DtS;
        const double t1 = static_cast<double>(k + 1) * P.DtS;
        const double UStep0 = stored(q, i);
        while (evIdx < events.size() && std::abs(events[evIdx].TimeS - t0) <= tolT)
        { Vcur = events[evIdx].VoltageV; ++evIdx; }
        std::vector<RlcEvent> internal;
        while (evIdx < events.size() && events[evIdx].TimeS < t1 - tolT)
        { internal.push_back(events[evIdx]); ++evIdx; }
        std::vector<double> pts;
        pts.push_back(t0);
        for (const auto& ev : internal) pts.push_back(ev.TimeS);
        pts.push_back(t1);
        double Vseg = Vcur, stepW = 0.0, stepQ = 0.0;
        std::size_t intIdx = 0;
        for (std::size_t idx = 0; idx + 1 < pts.size(); ++idx)
        {
            const double a = pts[idx], b = pts[idx + 1];
            const double h = b - a;
            if (h <= 0.0) continue;
            ++substeps; ++transCalls;
            SegResult seg;
            if (bRC) seg = RcSegment(q, Vseg, P.RTotal, P.C, h);
            else if (bRL) seg = RlSegment(i, Vseg, P.RTotal, P.L, h);
            else seg = RlcSegment(q, i, Vseg, P.RTotal, P.L, P.C, h);
            if (!seg.bOk)
            {
                R.bOk = false; R.StatusCode = seg.Code; R.Reason = seg.Reason; St.bOk = false; St.Code = seg.Code; St.Message = seg.Reason;
                return false;
            }
            if (bRC) { q = seg.QNew; i = seg.INew; }
            else if (bRL) i = seg.INew;
            else if (bRLC) { q = seg.QNew; i = seg.INew; }
            if (!std::isfinite(q) || !std::isfinite(i))
            {
                R.bOk = false; R.StatusCode = "REFUSED_OVERFLOW"; R.Reason = "nonfinite state during stepping";
                St.bOk = false; St.Code = R.StatusCode; St.Message = R.Reason; return false;
            }
            maxAbsI = std::max(maxAbsI, std::abs(i));
            stepW += seg.WSourceJ; stepQ += seg.QTotalJ;
            if (std::abs(seg.WSourceJ) > kRlcEnergyMaxJ * 10.0 || seg.QTotalJ > kRlcEnergyMaxJ * 10.0)
            {
                R.bOk = false; R.StatusCode = "REFUSED_OVERFLOW"; R.Reason = "energy exceeds declared bound";
                St.bOk = false; St.Code = R.StatusCode; St.Message = R.Reason; return false;
            }
            if (intIdx < internal.size()) { Vseg = internal[intIdx].VoltageV; Vcur = Vseg; ++intIdx; }
        }
        const double UStep1 = stored(q, i);
        const double dUStep = UStep1 - UStep0;
        const double qc = (P.RTotal > 0.0) ? (P.RCoil / P.RTotal) * stepQ : 0.0;
        const double ql = (P.RTotal > 0.0) ? (P.RLoad / P.RTotal) * stepQ : 0.0;
        const double res = stepW - (dUStep + stepQ);
        maxRes = std::max(maxRes, std::abs(res));
        Wtot += stepW; Qtot += stepQ; Qcoil += qc; Qload += ql;
        RlcStepView sv;
        sv.Step = k; sv.TStartS = t0; sv.TEndS = t1; sv.WSourceJ = stepW; sv.QTotalJ = stepQ;
        sv.QCoilJ = qc; sv.QLoadJ = ql; sv.StoredEnergyBeforeJ = UStep0; sv.StoredEnergyAfterJ = UStep1;
        sv.DeltaStoredEnergyJ = dUStep; sv.EnergyResidualJ = res; sv.QEndC = q; sv.IEndA = i;
        sv.VCEndV = (bRC || bRLC) ? q / P.C : 0.0;
        sv.FluxLinkageEndWb = (bRL || bRLC) ? P.L * i : 0.0;
        R.StepsDetail.push_back(sv);
    }
    const double Uf = stored(q, i);
    const double dU = Uf - U0;
    const double totalRes = Wtot - (dU + Qtot);
    if (std::max({std::abs(Wtot), std::abs(Qtot), std::abs(Uf), std::abs(U0)}) > kRlcEnergyMaxJ)
    {
        R.bOk = false; R.StatusCode = "REFUSED_OVERFLOW"; R.Reason = "cumulative energy exceeds declared bound";
        St.bOk = false; St.Code = R.StatusCode; St.Message = R.Reason; return false;
    }
    const double scale = std::max({1.0, std::abs(Wtot), std::abs(Uf), std::abs(U0), std::abs(Qtot)});
    const double tol = kRlcResidualAbsTolJ + kRlcResidualScaleRelTol * scale;
    if (std::abs(totalRes) > tol || maxRes > tol * 10.0)
    {
        R.bOk = false; R.StatusCode = "REFUSED_ENERGY_LEDGER_RESIDUAL";
        R.Reason = "energy residual exceeds tolerance";
        St.bOk = false; St.Code = R.StatusCode; St.Message = R.Reason; return false;
    }
    if (std::abs(q) > kRlcQMax * 10.0 || std::abs(i) > kRlcIMax * 10.0)
    {
        R.bOk = false; R.StatusCode = "REFUSED_OVERFLOW"; R.Reason = "final state exceeds declared bound";
        St.bOk = false; St.Code = R.StatusCode; St.Message = R.Reason; return false;
    }
    double finalV = Vcur;
    if (!events.empty() && events.back().TimeS <= P.TEndS + tolT) finalV = events.back().VoltageV;
    R.FinalSourceVoltageV = finalV;
    R.FinalQC = q; R.FinalIA = i;
    R.FinalVCV = (bRC || bRLC) ? q / P.C : 0.0;
    R.FinalFluxLinkageWb = (bRL || bRLC) ? P.L * i : 0.0;
    R.FinalStoredEnergyJ = Uf; R.DeltaStoredEnergyJ = dU;
    R.WSourceTotalJ = Wtot; R.QTotalJ = Qtot; R.QCoilTotalJ = Qcoil; R.QLoadTotalJ = Qload;
    R.EnergyResidualJ = totalRes; R.MaxStepEnergyResidualJ = maxRes;
    R.CompensationJ = 0.0; R.MaxAbsCurrentA = maxAbsI;
    R.Substeps = substeps; R.StateTransitionCalls = transCalls;
    R.bOk = true; R.StatusCode = "OK"; R.Reason.clear();
    Ok(St);
    return true;
}
} // namespace

bool SimulateRlc(const RlcProtocol& Protocol, RlcResult& OutResult, EmStatus& OutStatus)
{
    OutResult = RlcResult{};
    OutStatus = EmStatus{};
    Normalized P;
    if (!Validate(Protocol, P, OutStatus))
    {
        OutResult.bOk = false; OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message;
        return false;
    }
    return SimulateNormalized(P, P.Q0, P.I0, P.V0, OutResult, OutStatus);
}
} // namespace em
} // namespace spf
