#include "spf/SpatialThermal.h"
#include "spf/MaterialCsv.h"
#include "spf/ThermalSnapshot.h"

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
struct NodeState
{
    double T = 0.0, U = 0.0, SolidFraction = 1.0;
    std::string Phase;
    FThermalSession Session;
    bool bVerified = false;
};
struct NormalizedCell
{
    ThermalCellSpec Spec;
    double KM;
    bool bHasK = false;
    double CFloor = 0.0;
    FMaterialProfile Profile;
    NodeState Initial;
    double HFixed = 0.0;
};
struct NormalizedEdge { int I = 0, J = 0; double G = 0.0; };
struct NormalizedBc
{
    EThermalBcType Type = EThermalBcType::Bad;
    int Cell = 0;
    double FluxWPerM2 = 0.0, TempK = 0.0, HWPerM2K = 0.0, AreaM2 = 0.0, Gbc = 0.0;
};
struct Normalized
{
    EThermalGraphType GraphType = EThermalGraphType::Bad;
    int Steps = 1;
    double DtS = 0.0;
    int SubstepBudget = 100000;
    long long EdgeBudget = 500000000LL;
    std::vector<NormalizedCell> Cells;
    std::vector<NormalizedEdge> Edges;
    std::vector<NormalizedBc> Bcs;
    std::vector<bool> IsDirichlet;
    int NSub = 1;
    double StableH = std::numeric_limits<double>::infinity();
};
const char* GraphName(EThermalGraphType T)
{
    if (T == EThermalGraphType::Slab1D) return "1d_slab";
    if (T == EThermalGraphType::Orthogonal2D) return "2d_orthogonal";
    return "declared_graph";
}
double PhaseSolidFraction(const FMaterialProfile& P, double EnthalpyPerKg, EMaterialPhase Phase)
{
    const FMaterialEnthalpyAnchors A = BuildEnthalpyAnchors(P);
    const double Lf = static_cast<double>(A.HMeltEnd) - static_cast<double>(A.HMeltStart);
    if (Lf > 1.0e-8) return std::max(0.0, std::min(1.0, (static_cast<double>(A.HMeltEnd) - EnthalpyPerKg) / Lf));
    return Phase == EMaterialPhase::Solid ? 1.0 : 0.0;
}
bool Validate(const ThermalGraphProtocol& P, Normalized& Out, EmStatus& St)
{
    if (P.GraphType == EThermalGraphType::Bad)
        return Refuse(St, "REFUSED_INVALID_PROTOCOL", "graph_type missing/bad");
    if (P.GraphType == EThermalGraphType::Unsupported)
        return Refuse(St, "REFUSED_UNSUPPORTED_GRAPH_TYPE", "graph_type must be 1d_slab/2d_orthogonal/declared_graph");
    if (P.Steps < 1 || P.Steps > kThermalGraphMaxSteps)
        return Refuse(St, "REFUSED_BUDGET_EXCEEDED", "steps outside budget [1,1000]");
    if (!IsFiniteNumber(P.DtS)) return Refuse(St, "REFUSED_NONFINITE", "dt_s must be finite");
    if (P.DtS < 1.0e-9 || P.DtS > 1.0e6) return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "dt_s outside declared range");
    if (P.SubstepBudget < 1 || P.SubstepBudget > kThermalGraphMaxTotalSubsteps)
        return Refuse(St, "REFUSED_BUDGET_EXCEEDED", "substep_budget outside bound");
    if (P.EdgeEvalBudget < 1) return Refuse(St, "REFUSED_BUDGET_EXCEEDED", "edge_eval_budget invalid");
    const int NC = static_cast<int>(P.Cells.size());
    const int NE = static_cast<int>(P.Edges.size());
    const int NB = static_cast<int>(P.Bcs.size());
    if (NC < 1 || NC > kThermalGraphMaxCells || NE > kThermalGraphMaxEdges || NB > kThermalGraphMaxBcs)
        return Refuse(St, "REFUSED_BUDGET_EXCEEDED", "graph size exceeds declared budget");
    Out = Normalized{};
    Out.GraphType = P.GraphType; Out.Steps = P.Steps; Out.DtS = P.DtS;
    Out.SubstepBudget = P.SubstepBudget; Out.EdgeBudget = P.EdgeEvalBudget;
    Out.Cells.resize(static_cast<std::size_t>(NC));
    Out.IsDirichlet.assign(static_cast<std::size_t>(NC), false);
    for (int I = 0; I < NC; ++I)
    {
        const ThermalCellSpec& S = P.Cells[static_cast<std::size_t>(I)];
        if (!IsFiniteNumber(S.MassKg) || !IsFiniteNumber(S.VolumeM3) || !IsFiniteNumber(S.T0K))
            return Refuse(St, "REFUSED_NONFINITE", "cell mass/volume/temperature must be finite");
        if (S.MassKg <= 0.0 || S.MassKg > 1.0e9 || S.VolumeM3 <= 0.0 || S.VolumeM3 > 1.0e9)
            return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "cell mass/volume must be >0 in bounds");
        if (S.T0K < 0.0 || S.T0K > 1.0e7)
            return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "initial temperature outside absolute bounds");
        if (!IsFiniteNumber(S.TminK) || !IsFiniteNumber(S.TmaxK) || S.TminK < 0.0 || S.TminK > S.TmaxK || S.T0K < S.TminK || S.T0K > S.TmaxK)
            return Refuse(St, "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "initial temperature/valid range invalid");
        if (S.bHasK)
        {
            if (!IsFiniteNumber(S.K_WPerMK)) return Refuse(St, "REFUSED_NONFINITE", "thermal conductivity must be finite");
            if (S.K_WPerMK < 0.0) return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "thermal conductivity must be >=0");
        }
        NormalizedCell& C = Out.Cells[static_cast<std::size_t>(I)];
        C.Spec = S; C.bHasK = S.bHasK; C.KM = S.K_WPerMK;
        if (!S.bConstantCapacity)
        {
            MaterialRecord Rec; std::string Err;
            if (!LoadMaterialById("Data/Materials/materials.csv", S.MaterialId, Rec, Err))
                return Refuse(St, "REFUSED_UNKNOWN_MATERIAL", "unknown catalog material: " + S.MaterialId);
            FMaterialProfile Prof = BuildProfileFromRecord(Rec);
            const double cpS = std::max(static_cast<double>(Prof.GetSpecificHeatForPhase(EMaterialPhase::Solid)), 1.0);
            const double cpL = std::max(static_cast<double>(Prof.GetSpecificHeatForPhase(EMaterialPhase::Liquid)), 1.0);
            const double cpG = std::max(static_cast<double>(Prof.GetSpecificHeatForPhase(EMaterialPhase::Gas)), 1.0);
            C.Profile = Prof;
            C.CFloor = S.MassKg * std::min({cpS, cpL, cpG});
            FThermalSession Session; FThermalOpStatus TSt;
            if (!InitializeThermalSession("Data/Materials/materials.csv", S.MaterialId, S.MassKg, S.T0K, Session, TSt))
                return Refuse(St, "REFUSED_THERMAL_API_ERROR", TSt.ErrorMessage);
            FThermalStateView Before{}, After{}; FThermalLedgerView Ledger{};
            if (!ApplyThermalEnergy(Session, 0.0, Before, After, Ledger, TSt))
                return Refuse(St, "REFUSED_THERMAL_API_ERROR", TSt.ErrorMessage);
            if (!std::isfinite(After.TemperatureK) || !std::isfinite(After.InternalEnergyJ))
                return Refuse(St, "REFUSED_THERMAL_API_ERROR", "thermal initial state nonfinite");
            NodeState NS; NS.T = After.TemperatureK; NS.U = After.InternalEnergyJ;
            NS.SolidFraction = After.SolidFraction; NS.Phase = PhaseName(After.Phase);
            NS.Session = Session; NS.bVerified = true;
            C.Initial = NS;
        }
        else
        {
            if (!IsFiniteNumber(S.CFixtureJPerK)) return Refuse(St, "REFUSED_NONFINITE", "constant-capacity heat capacity required");
            if (S.CFixtureJPerK <= 0.0 || S.CFixtureJPerK > 1.0e12)
                return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "heat_capacity_J_per_K must be >0 in bounds");
            C.CFloor = S.CFixtureJPerK;
            NodeState NS; NS.T = S.T0K; NS.U = S.CFixtureJPerK * S.T0K;
            NS.SolidFraction = 1.0; NS.Phase = "ConstantCapacityFixture"; NS.bVerified = false;
            C.Initial = NS;
        }
    }
    std::vector<std::pair<int,int>> seen;
    for (const auto& E : P.Edges)
    {
        if (E.I < 0 || E.J < 0 || E.I >= NC || E.J >= NC)
            return Refuse(St, "REFUSED_UNKNOWN_CELL", "edge references unknown cell");
        if (E.I == E.J) return Refuse(St, "REFUSED_SELF_EDGE", "self edge not allowed");
        const std::pair<int,int> Key(std::min(E.I, E.J), std::max(E.I, E.J));
        if (std::find(seen.begin(), seen.end(), Key) != seen.end())
            return Refuse(St, "REFUSED_DUPLICATE_EDGE", "duplicate undirected edge");
        seen.push_back(Key);
        NormalizedEdge NE;
        NE.I = E.I; NE.J = E.J;
        if (E.bExplicitG)
        {
            if (!IsFiniteNumber(E.G_WPerK)) return Refuse(St, "REFUSED_NONFINITE", "G_W_per_K must be finite");
            if (E.G_WPerK < 0.0 || E.G_WPerK > 1.0e9) return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "G_W_per_K out of bounds");
            NE.G = E.G_WPerK;
        }
        else
        {
            if (!IsFiniteNumber(E.AreaM2) || !IsFiniteNumber(E.LengthIM) || !IsFiniteNumber(E.LengthJM) || !IsFiniteNumber(E.ContactM2KPerW))
                return Refuse(St, "REFUSED_NONFINITE", "edge geometry/contact must be finite");
            if (E.AreaM2 <= 0.0 || E.LengthIM <= 0.0 || E.LengthJM <= 0.0 || E.ContactM2KPerW < 0.0)
                return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "edge geometry requires area>0, lengths>0, contact>=0");
            const NormalizedCell& CI = Out.Cells[static_cast<std::size_t>(E.I)];
            const NormalizedCell& CJ = Out.Cells[static_cast<std::size_t>(E.J)];
            if (!CI.bHasK || !CJ.bHasK)
                return Refuse(St, "REFUSED_THERMAL_CONDUCTIVITY_UNKNOWN", "geometry edge requires explicit cell thermal_conductivity_W_per_m_K or explicit G_W_per_K");
            const double Ri = CI.KM > 0.0 ? E.LengthIM / (2.0 * CI.KM * E.AreaM2) : std::numeric_limits<double>::infinity();
            const double Rj = CJ.KM > 0.0 ? E.LengthJM / (2.0 * CJ.KM * E.AreaM2) : std::numeric_limits<double>::infinity();
            const double Rc = E.ContactM2KPerW / E.AreaM2;
            if (std::isinf(Ri) || std::isinf(Rj)) NE.G = 0.0;
            else
            {
                const double Rtot = Ri + Rj + Rc;
                if (!std::isfinite(Rtot) || Rtot <= 0.0)
                    return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "nonpositive/nonfinite series thermal resistance");
                NE.G = 1.0 / Rtot;
                if (!std::isfinite(NE.G) || NE.G < 0.0 || NE.G > 1.0e9)
                    return Refuse(St, "REFUSED_OVERFLOW", "computed conductance outside bounds");
            }
        }
        Out.Edges.push_back(NE);
    }
    std::vector<bool> bcUsed(static_cast<std::size_t>(NC), false);
    std::vector<bool> dirCells(static_cast<std::size_t>(NC), false);
    for (const auto& B : P.Bcs)
    {
        if (B.Type == EThermalBcType::Bad) return Refuse(St, "REFUSED_INVALID_BC", "BC type must be flux/prescribed_temperature/dirichlet");
        if (B.Cell < 0 || B.Cell >= NC) return Refuse(St, "REFUSED_UNKNOWN_CELL", "BC references unknown cell");
        if (bcUsed[static_cast<std::size_t>(B.Cell)]) return Refuse(St, "REFUSED_INVALID_BC", "at most one BC per cell");
        bcUsed[static_cast<std::size_t>(B.Cell)] = true;
        NormalizedBc NBc; NBc.Type = B.Type; NBc.Cell = B.Cell;
        if (B.Type == EThermalBcType::Flux)
        {
            if (!IsFiniteNumber(B.Value) || !IsFiniteNumber(B.AreaM2))
                return Refuse(St, "REFUSED_NONFINITE", "flux BC requires finite heat_flux_W_per_m2/area_m2");
            if (B.AreaM2 <= 0.0 || std::abs(B.Value) > 1.0e15)
                return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "flux BC area must be >0 and flux bounded");
            NBc.FluxWPerM2 = B.Value; NBc.AreaM2 = B.AreaM2;
        }
        else if (B.Type == EThermalBcType::PrescribedTemperature)
        {
            if (!IsFiniteNumber(B.Value) || !IsFiniteNumber(B.Extra) || !IsFiniteNumber(B.AreaM2))
                return Refuse(St, "REFUSED_NONFINITE", "prescribed_temperature BC requires finite T/h/area");
            if (B.Value < 0.0 || B.Value > 1.0e7 || B.Extra < 0.0 || B.AreaM2 <= 0.0)
                return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "prescribed_temperature BC bounds invalid");
            const double Gbc = B.Extra * B.AreaM2;
            if (!std::isfinite(Gbc) || Gbc > 1.0e9) return Refuse(St, "REFUSED_OVERFLOW", "BC conductance outside bounds");
            NBc.TempK = B.Value; NBc.HWPerM2K = B.Extra; NBc.AreaM2 = B.AreaM2; NBc.Gbc = Gbc;
        }
        else
        {
            if (!IsFiniteNumber(B.Value)) return Refuse(St, "REFUSED_NONFINITE", "dirichlet BC requires finite temperature_K");
            if (B.Value < 0.0 || B.Value > 1.0e7) return Refuse(St, "REFUSED_NUMERIC_DOMAIN", "dirichlet temperature out of bounds");
            if (std::abs(B.Value - Out.Cells[static_cast<std::size_t>(B.Cell)].Spec.T0K) > 1.0e-9)
                return Refuse(St, "REFUSED_DIRICHLET_INITIAL_MISMATCH", "Dirichlet cell initial temperature must match fixed temperature");
            NBc.TempK = B.Value;
            dirCells[static_cast<std::size_t>(B.Cell)] = true;
        }
        Out.Bcs.push_back(NBc);
    }
    Out.IsDirichlet = dirCells;
    for (const auto& E : Out.Edges)
        if (Out.IsDirichlet[static_cast<std::size_t>(E.I)] && Out.IsDirichlet[static_cast<std::size_t>(E.J)])
            return Refuse(St, "REFUSED_DIRICHLET_DIRICHLET_EDGE", "edge between two Dirichlet cells not supported");
    std::vector<double> S(static_cast<std::size_t>(NC), 0.0);
    for (const auto& E : Out.Edges) { S[static_cast<std::size_t>(E.I)] += E.G; S[static_cast<std::size_t>(E.J)] += E.G; }
    for (const auto& B : Out.Bcs) if (B.Type == EThermalBcType::PrescribedTemperature) S[static_cast<std::size_t>(B.Cell)] += B.Gbc;
    double Stable = std::numeric_limits<double>::infinity();
    for (int I = 0; I < NC; ++I)
    {
        if (Out.IsDirichlet[static_cast<std::size_t>(I)] || S[static_cast<std::size_t>(I)] <= 0.0) continue;
        const double Hi = kThermalGraphSafetyFactor * Out.Cells[static_cast<std::size_t>(I)].CFloor / S[static_cast<std::size_t>(I)];
        if (Hi < Stable) Stable = Hi;
    }
    Out.StableH = Stable;
    int NSub = 1;
    if (!std::isinf(Stable))
        NSub = std::max(1, static_cast<int>(std::ceil(P.DtS / Stable - 1.0e-12)));
    if (NSub > P.SubstepBudget || static_cast<long long>(NSub) * P.Steps > kThermalGraphMaxTotalSubsteps)
        return Refuse(St, "REFUSED_DT_STABILITY_BUDGET", "required substeps exceed budget");
    if (static_cast<long long>(NSub) * P.Steps * std::max(1, NE) > P.EdgeEvalBudget)
        return Refuse(St, "REFUSED_BUDGET_EXCEEDED", "edge evaluation work budget exceeded");
    Out.NSub = NSub;
    return Ok(St);
}
struct SimError { bool bOk = false; const char* Code = "OK"; std::string Msg; };
bool SimSegment(const Normalized& P, std::vector<NodeState>& State, double Duration, ThermalGraphResult& R,
                double& OutUBefore, double& OutUAfter, double& OutExt, double& OutFlux, double& OutTemp,
                double& OutDir, double& OutEdgeRes, double& OutMaxRes, int& OutNoop, int& OutSubsteps,
                SimError& Err)
{
    const int N = static_cast<int>(P.Cells.size());
    std::vector<double> S(static_cast<std::size_t>(N), 0.0);
    for (const auto& E : P.Edges) { S[static_cast<std::size_t>(E.I)] += E.G; S[static_cast<std::size_t>(E.J)] += E.G; }
    for (const auto& B : P.Bcs) if (B.Type == EThermalBcType::PrescribedTemperature) S[static_cast<std::size_t>(B.Cell)] += B.Gbc;
    double Stable = std::numeric_limits<double>::infinity();
    for (int I = 0; I < N; ++I)
    {
        if (P.IsDirichlet[static_cast<std::size_t>(I)] || S[static_cast<std::size_t>(I)] <= 0.0) continue;
        const double Hi = kThermalGraphSafetyFactor * P.Cells[static_cast<std::size_t>(I)].CFloor / S[static_cast<std::size_t>(I)];
        if (Hi < Stable) Stable = Hi;
    }
    int NSub = std::isinf(Stable) ? 1 : std::max(1, static_cast<int>(std::ceil(Duration / Stable - 1.0e-12)));
    if (NSub > P.SubstepBudget || NSub > kThermalGraphMaxTotalSubsteps)
    { Err = {false, "REFUSED_DT_STABILITY_BUDGET", "required substeps exceed budget"}; return false; }
    if (static_cast<long long>(NSub) * std::max(1, static_cast<int>(P.Edges.size())) > P.EdgeBudget)
    { Err = {false, "REFUSED_BUDGET_EXCEEDED", "edge evaluation budget exceeded"}; return false; }
    const double H = Duration / static_cast<double>(NSub);
    std::vector<NodeState> Work = State;
    double U0 = 0.0; for (const auto& X : Work) U0 += X.U;
    double Ext = 0.0, FluxTot = 0.0, TempTot = 0.0, DirTot = 0.0, MaxRes = 0.0, EdgeRes = 0.0;
    int Noop = 0;
    for (int Sub = 0; Sub < NSub; ++Sub)
    {
        std::vector<NodeState> Old = Work;
        double OldU = 0.0; for (const auto& X : Work) OldU += X.U;
        std::vector<double> T(static_cast<std::size_t>(N));
        for (int I = 0; I < N; ++I) T[static_cast<std::size_t>(I)] = Work[static_cast<std::size_t>(I)].T;
        bool bEq = true;
        for (const auto& B : P.Bcs)
        {
            if (B.Type == EThermalBcType::Flux && B.FluxWPerM2 != 0.0) { bEq = false; break; }
            if (B.Type == EThermalBcType::PrescribedTemperature && B.Gbc != 0.0 && B.TempK != T[static_cast<std::size_t>(B.Cell)])
            { bEq = false; break; }
        }
        if (bEq) for (const auto& E : P.Edges)
            if (E.G != 0.0 && T[static_cast<std::size_t>(E.I)] != T[static_cast<std::size_t>(E.J)]) { bEq = false; break; }
        if (bEq) { ++Noop; continue; }
        std::vector<double> Q(static_cast<std::size_t>(N), 0.0);
        double SubExt = 0.0, SubFlux = 0.0, SubTemp = 0.0, SubDir = 0.0, MaxQ = 0.0;
        for (const auto& E : P.Edges)
        {
            if (E.G == 0.0) continue;
            ++R.EdgeCountEvaluated;
            const double qi = E.G * (T[static_cast<std::size_t>(E.J)] - T[static_cast<std::size_t>(E.I)]) * H;
            const double qj = -qi;
            EdgeRes += qi + qj;
            const bool di = P.IsDirichlet[static_cast<std::size_t>(E.I)];
            const bool dj = P.IsDirichlet[static_cast<std::size_t>(E.J)];
            if (!di) Q[static_cast<std::size_t>(E.I)] += qi;
            if (!dj) Q[static_cast<std::size_t>(E.J)] += qj;
            if (di && !dj) { SubExt += qi; SubDir += qi; }
            else if (dj && !di) { SubExt += qj; SubDir += qj; }
        }
        for (const auto& B : P.Bcs)
        {
            if (B.Type == EThermalBcType::Flux)
            {
                const double qb = B.FluxWPerM2 * B.AreaM2 * H;
                Q[static_cast<std::size_t>(B.Cell)] += qb; SubExt -= qb; SubFlux += qb;
            }
            else if (B.Type == EThermalBcType::PrescribedTemperature)
            {
                const double qb = B.Gbc * (B.TempK - T[static_cast<std::size_t>(B.Cell)]) * H;
                Q[static_cast<std::size_t>(B.Cell)] += qb; SubExt -= qb; SubTemp += qb;
            }
        }
        for (int I = 0; I < N; ++I)
        {
            if (P.IsDirichlet[static_cast<std::size_t>(I)]) continue;
            const double q = Q[static_cast<std::size_t>(I)];
            if (!std::isfinite(q)) { Err = {false, "REFUSED_OVERFLOW", "cell heat nonfinite"}; return false; }
            MaxQ = std::max(MaxQ, std::abs(q));
            const NormalizedCell& C = P.Cells[static_cast<std::size_t>(I)];
            NodeState& Stt = Work[static_cast<std::size_t>(I)];
            if (!C.Initial.bVerified)
            {
                const double Unew = Stt.U + q;
                if (!std::isfinite(Unew)) { Err = {false, "REFUSED_OVERFLOW", "cell internal energy nonfinite"}; return false; }
                const double Tnew = Unew / C.CFloor;
                if (Unew < 0.0 || Tnew < C.Spec.TminK || Tnew > C.Spec.TmaxK)
                { Err = {false, "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "constant-C cell out of valid range/negative energy"}; return false; }
                Stt.U = Unew; Stt.T = Tnew; ++R.CellUpdateCount;
            }
            else
            {
                FThermalSession Cand = Stt.Session;
                FThermalStateView Before{}, After{}; FThermalLedgerView Ledger{}; FThermalOpStatus TSt;
                ++R.ThermalApiCalls;
                if (!ApplyThermalEnergy(Cand, q, Before, After, Ledger, TSt))
                { Err = {false, "REFUSED_THERMAL_API_ERROR", TSt.ErrorMessage}; return false; }
                if (Ledger.bClamped || std::abs(Ledger.AppliedHeatJ - q) > std::max(1.0e-3, 1.0e-4 * std::max(1.0, std::abs(q))))
                { Err = {false, "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "thermal API clamp/rounding beyond tolerance refused"}; return false; }
                if (!std::isfinite(After.TemperatureK) || !std::isfinite(After.InternalEnergyJ) ||
                    After.InternalEnergyJ < 0.0 || After.TemperatureK < C.Spec.TminK || After.TemperatureK > C.Spec.TmaxK)
                { Err = {false, "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "verified material cell out of valid range"}; return false; }
                Stt.Session = Cand; Stt.T = After.TemperatureK; Stt.U = After.InternalEnergyJ;
                Stt.SolidFraction = After.SolidFraction; Stt.Phase = PhaseName(After.Phase); ++R.CellUpdateCount;
            }
        }
        double NewU = 0.0; for (const auto& X : Work) NewU += X.U;
        const double StepRes = (NewU - OldU) + SubExt;
        const double Scale = std::max({1.0, std::abs(NewU), std::abs(OldU), std::abs(SubExt), MaxQ});
        const double Tol = kThermalGraphLedgerAbsTolJ + kThermalGraphLedgerRelTol * Scale;
        if (std::abs(StepRes) > Tol)
        {
            Work = Old;
            Err = {false, "REFUSED_ENERGY_LEDGER_RESIDUAL", "substep ledger residual exceeds tolerance"};
            return false;
        }
        MaxRes = std::max(MaxRes, std::abs(StepRes));
        Ext += SubExt; FluxTot += SubFlux; TempTot += SubTemp; DirTot += SubDir;
    }
    double U1 = 0.0; for (const auto& X : Work) U1 += X.U;
    const double TotalRes = (U1 - U0) + Ext;
    const double Scale = std::max({1.0, std::abs(U0), std::abs(U1), std::abs(Ext)});
    const double Tol = kThermalGraphLedgerAbsTolJ + kThermalGraphLedgerRelTol * Scale;
    if (std::abs(TotalRes) > Tol || std::abs(EdgeRes) > 1.0e-12)
    { Err = {false, "REFUSED_ENERGY_LEDGER_RESIDUAL", "request ledger residual exceeds tolerance"}; return false; }
    State = Work;
    OutUBefore = U0; OutUAfter = U1; OutExt = Ext; OutFlux = FluxTot; OutTemp = TempTot;
    OutDir = DirTot; OutEdgeRes = EdgeRes; OutMaxRes = MaxRes; OutNoop = Noop; OutSubsteps = NSub;
    return true;
}
} // namespace

bool SimulateThermalGraph(const ThermalGraphProtocol& Protocol, ThermalGraphResult& OutResult, EmStatus& OutStatus)
{
    OutResult = ThermalGraphResult{};
    OutStatus = EmStatus{};
    Normalized P;
    if (!Validate(Protocol, P, OutStatus))
    {
        OutResult.bOk = false; OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message;
        return false;
    }
    OutResult.GraphType = GraphName(P.GraphType);
    OutResult.Cells = static_cast<int>(P.Cells.size());
    OutResult.Edges = static_cast<int>(P.Edges.size());
    OutResult.BoundaryConditions = static_cast<int>(P.Bcs.size());
    OutResult.Steps = P.Steps; OutResult.DtS = P.DtS; OutResult.SubstepsPerStep = P.NSub;
    OutResult.StableDtEstimateS = P.StableH; OutResult.StabilitySafetyFactor = kThermalGraphSafetyFactor;
    std::vector<NodeState> State;
    double U0Total = 0.0;
    for (const auto& C : P.Cells) { State.push_back(C.Initial); U0Total += C.Initial.U; }
    OutResult.InitialTotalInternalEnergyJ = U0Total;
    double ExtTot = 0.0, FluxTot = 0.0, TempTot = 0.0, DirTot = 0.0, EdgeTot = 0.0, MaxRes = 0.0;
    double Time = 0.0;
    for (int K = 0; K < P.Steps; ++K)
    {
        double Ub = 0, Ua = 0, Ex = 0, Fl = 0, Te = 0, Di = 0, Er = 0, Mr = 0; int No = 0, Ns = 0;
        SimError Err;
        if (!SimSegment(P, State, P.DtS, OutResult, Ub, Ua, Ex, Fl, Te, Di, Er, Mr, No, Ns, Err))
        {
            OutResult.bOk = false; OutResult.StatusCode = Err.Code; OutResult.Reason = Err.Msg;
            OutStatus.bOk = false; OutStatus.Code = Err.Code; OutStatus.Message = Err.Msg;
            return false;
        }
        ExtTot += Ex; FluxTot += Fl; TempTot += Te; DirTot += Di; EdgeTot += Er;
        MaxRes = std::max({MaxRes, std::abs(Ex + Ua - Ub), std::abs(Mr)});
        OutResult.SubstepsTotal += Ns; OutResult.NoopSubsteps += No;
        ThermalGraphStepView SV;
        SV.Step = K; SV.TStartS = Time; SV.TEndS = Time + P.DtS; SV.Substeps = Ns; SV.NoopSubsteps = No;
        SV.TotalInternalEnergyJ = Ua; SV.ExternalReservoirEnergyChangeJ = Ex;
        SV.EnergyResidualJ = (Ua - Ub) + Ex;
        OutResult.StepsDetail.push_back(SV);
        Time += P.DtS;
    }
    double U1Total = 0.0; for (const auto& X : State) U1Total += X.U;
    const double TotalRes = (U1Total - U0Total) + ExtTot;
    const double Scale = std::max({1.0, std::abs(U0Total), std::abs(U1Total), std::abs(ExtTot)});
    const double Tol = kThermalGraphLedgerAbsTolJ + kThermalGraphLedgerRelTol * Scale;
    if (std::abs(TotalRes) > Tol || std::abs(EdgeTot) > 1.0e-12)
    {
        OutResult.bOk = false; OutResult.StatusCode = "REFUSED_ENERGY_LEDGER_RESIDUAL";
        OutResult.Reason = "aggregate ledger residual exceeds tolerance";
        OutStatus.bOk = false; OutStatus.Code = OutResult.StatusCode; OutStatus.Message = OutResult.Reason;
        return false;
    }
    OutResult.TotalDurationS = Time;
    OutResult.TotalInternalEnergyJ = U1Total; OutResult.DeltaTotalInternalEnergyJ = U1Total - U0Total;
    OutResult.ExternalReservoirEnergyChangeJ = ExtTot;
    OutResult.ExternalFluxIntoCellsJ = FluxTot;
    OutResult.ExternalPrescribedTemperatureIntoCellsJ = TempTot;
    OutResult.ExternalDirichletReservoirChangeJ = DirTot;
    OutResult.EdgeExchangeResidualJ = EdgeTot; OutResult.MaxStepEnergyResidualJ = MaxRes;
    OutResult.EnergyResidualJ = TotalRes; OutResult.CompensationJ = 0.0;
    for (const auto& X : State)
    {
        OutResult.FinalTemperatureK.push_back(X.T); OutResult.FinalInternalEnergyJ.push_back(X.U);
        OutResult.FinalPhase.push_back(X.Phase); OutResult.FinalSolidFraction.push_back(X.SolidFraction);
    }
    OutResult.bOk = true; OutResult.StatusCode = "OK"; OutResult.Reason.clear();
    return Ok(OutStatus);
}
} // namespace em
} // namespace spf
