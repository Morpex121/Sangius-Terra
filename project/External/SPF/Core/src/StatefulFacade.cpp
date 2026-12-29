#include "spf/StatefulFacade.h"
#include "spf/SpatialThermal.h"
#include "spf/RLC.h"
#include "spf/MagneticMaterials.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>

namespace spf
{
namespace em
{
namespace
{
bool Ref(EmStatus& S, const char* C, const std::string& M) { S.bOk = false; S.Code = C; S.Message = M; return false; }
bool OK(EmStatus& S) { S.bOk = true; S.Code = "OK"; S.Message.clear(); return true; }
bool SafeId(const std::string& S)
{
    if (S.empty() || S.size() > 128) return false;
    for (char c : S)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == ':')) return false;
    return true;
}
std::string Sig(const std::string& S)
{
    unsigned long long h = 1469598103934665603ULL;
    for (unsigned char c : S) { h ^= c; h *= 1099511628211ULL; }
    std::ostringstream O; O << std::hex << h; return O.str();
}
std::string Num(double X)
{
    if (!std::isfinite(X)) return "null";
    std::ostringstream O; O << std::setprecision(17) << X; return O.str();
}
void ApplyJournal(std::vector<CoupledJournalEntry>& J, int MaxEntries, const std::string& Id, const std::string& Signature, const TxResult& R)
{
    for (auto& E : J) if (E.RequestId == Id) { E.PayloadSignature = Signature; E.Result = R; return; }
    if (static_cast<int>(J.size()) >= MaxEntries) J.erase(J.begin());
    CoupledJournalEntry E; E.RequestId = Id; E.PayloadSignature = Signature; E.Result = R; J.push_back(E);
}
const CoupledJournalEntry* FindJournal(const std::vector<CoupledJournalEntry>& J, const std::string& Id)
{
    for (const auto& E : J) if (E.RequestId == Id) return &E;
    return nullptr;
}
bool InitThermal(const std::string& CatalogCsv, const std::string& Mat, double Mass, double T0, double Tmax, ThermalSinkView& View,
                 FThermalSession& Session, EmStatus& St)
{
    FThermalOpStatus TS; View.MaterialId = Mat; View.MassKg = Mass; View.InitialTemperatureK = T0;
    View.CumulativeHeatJ = 0.0; View.ValidMaxK = Tmax;
    const std::string Path = CatalogCsv.empty() ? std::string("Data/Materials/materials.csv") : CatalogCsv;
    if (!InitializeThermalSession(Path.c_str(), Mat, Mass, T0, Session, TS))
        return Ref(St, "REFUSED_THERMAL_SINK_FAILURE", TS.ErrorMessage);
    FThermalStateView B{}, A{}; FThermalLedgerView L{};
    if (!ApplyThermalEnergy(Session, 0.0, B, A, L, TS)) return Ref(St, "REFUSED_THERMAL_SINK_FAILURE", TS.ErrorMessage);
    View.TemperatureK = A.TemperatureK; View.InternalEnergyJ = A.InternalEnergyJ; View.Phase = PhaseName(A.Phase);
    return OK(St);
}
bool StageHeat(ThermalSinkView& View, FThermalSession& Session, double Q, int& UpdateCount, EmStatus& St)
{
    UpdateCount = 0;
    if (Q < 0.0 || !std::isfinite(Q)) return Ref(St, "REFUSED_ENERGY_LEDGER_RESIDUAL", "negative/nonfinite heat stage");
    if (Q == 0.0) return OK(St);
    FThermalSession Cand = Session; FThermalStateView B{}, A{}; FThermalLedgerView L{}; FThermalOpStatus TS;
    if (!ApplyThermalEnergy(Cand, Q, B, A, L, TS)) return Ref(St, "REFUSED_THERMAL_SINK_FAILURE", TS.ErrorMessage);
    if (!L.bRequestedEnergyConserved || !std::isfinite(A.TemperatureK) || !std::isfinite(A.InternalEnergyJ) || A.TemperatureK < 0.0 || A.TemperatureK > View.ValidMaxK)
        return Ref(St, "REFUSED_THERMAL_SINK_FAILURE", "thermal sink clamp/out of valid range");
    Session = Cand; View.CumulativeHeatJ += Q; View.TemperatureK = A.TemperatureK;
    View.InternalEnergyJ = A.InternalEnergyJ; View.Phase = PhaseName(A.Phase); UpdateCount = 1;
    return OK(St);
}
bool GetFieldString(const std::string& J, const std::string& Key, std::string& Out)
{
    const std::string Pat = "\"" + Key + "\":\"";
    const size_t P = J.find(Pat); if (P == std::string::npos) return false;
    const size_t A = P + Pat.size(); const size_t B = J.find('"', A);
    if (B == std::string::npos) return false;
    Out = J.substr(A, B - A);
    return Out.find('\\') == std::string::npos && Out.find('\n') == std::string::npos;
}
bool GetFieldRaw(const std::string& J, const std::string& Key, std::string& Out)
{
    const std::string Pat = "\"" + Key + "\":";
    const size_t P = J.find(Pat); if (P == std::string::npos) return false;
    const size_t A = P + Pat.size(); size_t B = A;
    if (A < J.size() && J[A] == '"') { ++B; while (B < J.size() && J[B] != '"') ++B; if (B < J.size()) ++B; }
    else if (A < J.size() && J[A] == '[') { int D = 0; for (; B < J.size(); ++B) { if (J[B] == '[') ++D; else if (J[B] == ']') { --D; if (D == 0) { ++B; break; } } } }
    else { while (B < J.size() && J[B] != ',' && J[B] != '}') ++B; }
    Out = J.substr(A, B - A); return !Out.empty();
}
bool GetDouble(const std::string& J, const std::string& Key, double& Out)
{
    std::string R; if (!GetFieldRaw(J, Key, R) || R == "null") return false;
    char* E = nullptr; Out = std::strtod(R.c_str(), &E);
    return E != R.c_str() && *E == '\0' && std::isfinite(Out);
}
bool GetInt(const std::string& J, const std::string& Key, long long& Out)
{
    double D; if (!GetDouble(J, Key, D)) return false;
    if (std::floor(D) != D) return false; Out = static_cast<long long>(D); return true;
}
bool GetDoubleArray(const std::string& J, const std::string& Key, std::vector<double>& Out)
{
    std::string R; if (!GetFieldRaw(J, Key, R) || R.size() < 2 || R.front() != '[' || R.back() != ']') return false;
    Out.clear(); std::string Body = R.substr(1, R.size() - 2); if (Body.empty()) return true;
    std::stringstream SS(Body); std::string Item;
    while (std::getline(SS, Item, ',')) {
        char* E = nullptr; double V = std::strtod(Item.c_str(), &E);
        if (E == Item.c_str() || *E != '\0' || !std::isfinite(V)) return false;
        Out.push_back(V);
    }
    return true;
}
bool ValidateEnvelopeFields(const std::string& Json, const char* Model, long long MaxBytes = kStateMaxSnapshotBytes)
{
    if (Json.size() > MaxBytes || Json.find("NaN") != std::string::npos || Json.find("nan") != std::string::npos ||
        Json.find("Infinity") != std::string::npos || Json.find("inf") != std::string::npos) return false;
    std::string V, M, Id, U;
    if (!GetFieldString(Json, "schema_version", V) || V != kStateSchemaVersion) return false;
    if (!GetFieldString(Json, "model_id", M) || M != Model) return false;
    if (!GetFieldString(Json, "state_id", Id) || !SafeId(Id)) return false;
    if (!GetFieldString(Json, "units", U) || U != "SI") return false;
    long long Rev; double Time;
    if (!GetInt(Json, "revision", Rev) || Rev < 1) return false;
    if (!GetDouble(Json, "time_s", Time) || Time < 0.0) return false;
    return true;
}

// Coupled RK4 derivative: y=[i,v,q,Qint,Qcoil,Qload,Wsrc]
struct CoupledDeriv { double d[7]; };
bool CoupledDerivEval(const CoupledE2Protocol& P, const double Y[7], CoupledDeriv& O)
{
    const double I = Y[0], V = Y[1], Q = Y[2];
    if (Q < P.QMin || Q > P.QMax) return false;
    const double L = P.L0H + P.LqHPerM * Q;
    if (L < 1e-12 || !std::isfinite(L)) return false;
    const double Rtot = P.RintOhm + P.RcoilOhm + P.RloadOhm;
    const double Idot = (P.VocV - Rtot * I - P.LqHPerM * I * V) / L;
    const double F = 0.5 * I * I * P.LqHPerM;
    O.d[0] = Idot; O.d[1] = F / P.MassKg; O.d[2] = V;
    O.d[3] = P.RintOhm * I * I; O.d[4] = P.RcoilOhm * I * I; O.d[5] = P.RloadOhm * I * I; O.d[6] = P.VocV * I;
    for (double X : O.d) if (!std::isfinite(X)) return false;
    return true;
}
bool CoupledCheck(const CoupledE2Protocol& P, const double Y[7], double EAvail)
{
    const double I = Y[0], V = Y[1];
    if (!std::isfinite(I) || !std::isfinite(V)) return false;
    if (I < 0.0) return false;
    const double TermP = (P.VocV - P.RintOhm * I) * I;
    if (TermP < 0.0) return false;
    if (I > P.ImaxA || TermP > P.PterminalMaxW) return false;
    if (std::abs(V) > P.VMax) return false;
    if (Y[2] < P.QMin || Y[2] > P.QMax) return false;
    if (Y[6] < 0.0 || Y[6] > EAvail) return false;
    return true;
}
}

std::string StateSnapshotChecksum(const std::string& Json)
{
    unsigned long long h = 1469598103934665603ULL;
    for (unsigned char c : Json) { h ^= c; h *= 1099511628211ULL; }
    std::ostringstream O; O << std::hex << std::setw(16) << std::setfill('0') << h; return O.str();
}

// ================= Coupled E2 finite source transaction =================
bool CoupledE2Session::Init(const CoupledE2Protocol& Protocol, EmStatus& St)
{
    P = Protocol; Env = StateEnvelope{};
    if (!SafeId(P.StateId)) return Ref(St, "REFUSED_INVALID_SOURCE_ID", "state_id must be safe nonempty <=128 chars");
    if (!std::isfinite(P.ECapacityJ) || !std::isfinite(P.EAvailableJ) || !std::isfinite(P.VocV) ||
        !std::isfinite(P.RintOhm) || !std::isfinite(P.RcoilOhm) || !std::isfinite(P.RloadOhm) ||
        !std::isfinite(P.ImaxA) || !std::isfinite(P.PterminalMaxW) || !std::isfinite(P.L0H) ||
        !std::isfinite(P.LqHPerM) || !std::isfinite(P.MassKg) || !std::isfinite(P.Q0) || !std::isfinite(P.V0) ||
        !std::isfinite(P.I0) || !std::isfinite(P.QMin) || !std::isfinite(P.QMax) || !std::isfinite(P.VMax))
        return Ref(St, "REFUSED_NONFINITE", "coupled parameters must be finite");
    if (P.ECapacityJ <= 0.0 || P.EAvailableJ < 0.0 || P.EAvailableJ > P.ECapacityJ || P.ECapacityJ > 1e12)
        return Ref(St, "REFUSED_NUMERIC_DOMAIN", "reservoir energy bounds invalid");
    if (P.VocV <= 0.0 || P.RintOhm < 0.0 || P.RcoilOhm < 0.0 || P.RloadOhm < 0.0 || P.ImaxA <= 0.0 || P.PterminalMaxW <= 0.0)
        return Ref(St, "REFUSED_NUMERIC_DOMAIN", "source parameters invalid");
    if (P.L0H <= 0.0 || P.MassKg <= 0.0 || P.QMin >= P.QMax || P.Q0 < P.QMin || P.Q0 > P.QMax || P.VMax <= 0.0)
        return Ref(St, "REFUSED_NUMERIC_DOMAIN", "slider mechanics/inductance bounds invalid");
    const double Lmin = (std::min)(P.L0H + P.LqHPerM * P.QMin, P.L0H + P.LqHPerM * P.QMax);
    if (Lmin < 1e-12) return Ref(St, "REFUSED_NUMERIC_DOMAIN", "inductance nonpositive on q bounds");
    if (std::abs(P.V0) > P.VMax || std::abs(P.I0) > P.ImaxA || P.I0 < 0.0)
        return Ref(St, "REFUSED_NUMERIC_DOMAIN", "initial current/speed invalid");
    if (P.JournalMaxEntries < 1 || P.JournalMaxEntries > kStateMaxJournalEntries)
        return Ref(St, "REFUSED_BUDGET_EXCEEDED", "journal_max_entries outside [1,256]");
    if (P.ThermalMassKg <= 0.0 || P.ThermalInitialK <= 0.0 || P.ThermalValidMaxK < P.ThermalInitialK)
        return Ref(St, "REFUSED_NUMERIC_DOMAIN", "thermal sink bounds invalid");
    if (!InitThermal(P.ThermalCatalogCsv, "Copper", P.ThermalMassKg, P.ThermalInitialK, P.ThermalValidMaxK, Thermal, ThermalSession, St)) return false;
    Env.StateId = P.StateId; Env.ModelId = "coupled_e2_slider"; Env.Revision = 1; Env.SimulationTimeS = 0.0;
    Env.Units = "SI"; Env.Capability = "FINITE_DISCHARGE_ONLY_SOURCE_E2_RELUCTANCE_SLIDER_THERMAL_SINK"; Env.JournalMaxEntries = P.JournalMaxEntries;
    EAvailableJ = P.EAvailableJ; I = P.I0; V = P.V0; Q = P.Q0;
    WSourceTotalJ = QInternalTotalJ = QCoilTotalJ = QLoadTotalJ = ThermalCumulativeHeatJ = 0.0; Journal.clear();
    return OK(St);
}
static std::string CoupledSnapshot(const CoupledE2Session& S, long long Rev, double Time)
{
    std::ostringstream O; O << std::setprecision(17);
    O << "{\"schema_version\":\"" << kStateSchemaVersion << "\",\"state_id\":\"" << S.Env.StateId
      << "\",\"model_id\":\"coupled_e2_slider\",\"revision\":" << Rev << ",\"time_s\":" << Num(Time)
      << ",\"units\":\"SI\",\"capability\":\"" << S.Env.Capability << "\",\"journal_max_entries\":" << S.Env.JournalMaxEntries
      << ",\"E_capacity_J\":" << Num(S.P.ECapacityJ) << ",\"E_available_J\":" << Num(S.EAvailableJ)
      << ",\"VocV\":" << Num(S.P.VocV) << ",\"RintOhm\":" << Num(S.P.RintOhm) << ",\"RcoilOhm\":" << Num(S.P.RcoilOhm)
      << ",\"RloadOhm\":" << Num(S.P.RloadOhm) << ",\"ImaxA\":" << Num(S.P.ImaxA) << ",\"PterminalMaxW\":" << Num(S.P.PterminalMaxW)
      << ",\"L0H\":" << Num(S.P.L0H) << ",\"LqHPerM\":" << Num(S.P.LqHPerM) << ",\"MassKg\":" << Num(S.P.MassKg)
      << ",\"QMin\":" << Num(S.P.QMin) << ",\"QMax\":" << Num(S.P.QMax) << ",\"VMax\":" << Num(S.P.VMax)
      << ",\"Q0\":" << Num(S.P.Q0) << ",\"V0\":" << Num(S.P.V0) << ",\"I0\":" << Num(S.P.I0)
      << ",\"ThermalMassKg\":" << Num(S.P.ThermalMassKg) << ",\"ThermalInitialK\":" << Num(S.P.ThermalInitialK)
      << ",\"ThermalValidMaxK\":" << Num(S.P.ThermalValidMaxK)
      << ",\"current_Q\":" << Num(S.Q) << ",\"current_I\":" << Num(S.I) << ",\"current_V\":" << Num(S.V)
      << ",\"W_source_total_J\":" << Num(S.WSourceTotalJ) << ",\"Q_internal_total_J\":" << Num(S.QInternalTotalJ)
      << ",\"Q_coil_total_J\":" << Num(S.QCoilTotalJ) << ",\"Q_load_total_J\":" << Num(S.QLoadTotalJ)
      << ",\"thermal_cumulative_heat_J\":" << Num(S.ThermalCumulativeHeatJ)
      << ",\"journal_size\":" << S.Journal.size()
      << ",\"last_request_id\":\"" << (S.Journal.empty() ? "" : S.Journal.back().RequestId)
      << "\",\"last_payload_signature\":\"" << (S.Journal.empty() ? "" : S.Journal.back().PayloadSignature) << "\"}";
    return O.str();
}
bool CoupledE2Session::Prepare(const std::string& RequestId, double DurationS, const std::string* ExpectedRevision,
    TxResult& OutPrepared, std::string& OutSignature, CoupledE2Session& OutCandidate, bool& OutIsReplay, EmStatus& St) const
{
    OutIsReplay = false;
    if (!SafeId(RequestId)) return Ref(St, "REFUSED_INVALID_SOURCE_ID", "request_id must be safe nonempty <=128 chars");
    if (!std::isfinite(DurationS) || DurationS < 1e-9 || DurationS > 0.05)
        return Ref(St, "REFUSED_NUMERIC_DOMAIN", "duration outside [1e-9,0.05] s");
    std::string Exp = ExpectedRevision ? *ExpectedRevision : "";
    if (ExpectedRevision)
    {
        char* E = nullptr; long long V = std::strtoll(Exp.c_str(), &E, 10);
        if (E == Exp.c_str() || *E != '\0' || V != Env.Revision) return Ref(St, "REFUSED_STALE_REVISION", "expected revision mismatch");
    }
    OutSignature = Sig(RequestId + "|" + Num(DurationS) + "|" + Exp);
    const CoupledJournalEntry* Ent = FindJournal(Journal, RequestId);
    if (Ent)
    {
        if (Ent->PayloadSignature != OutSignature) return Ref(St, "REFUSED_REQUEST_ID_CONFLICT", "request_id reused with different payload");
        OutPrepared = Ent->Result; OutPrepared.bIdempotentReplay = true; OutPrepared.bStateChanged = false; OutIsReplay = true;
        return OK(St);
    }
    if (EAvailableJ <= 0.0) return Ref(St, "REFUSED_SOURCE_DEPLETED", "reservoir depleted");
    const double Rtot = P.RintOhm + P.RcoilOhm + P.RloadOhm;
    const double Lmin = (std::min)(P.L0H + P.LqHPerM * P.QMin, P.L0H + P.LqHPerM * P.QMax);
    double Hmax = 0.05;
    if (Rtot > 0.0) Hmax = (std::min)(Hmax, 0.2 * Lmin / Rtot);
    Hmax = (std::min)(Hmax, 0.05 / (std::max)(1.0, P.VMax));
    if (Hmax <= 0.0 || !std::isfinite(Hmax)) return Ref(St, "REFUSED_DT_STABILITY_BUDGET", "no stable step");
    const int NSub = (std::max)(1, static_cast<int>(std::ceil(DurationS / Hmax - 1e-12)));
    if (NSub > 1000) return Ref(St, "REFUSED_DT_STABILITY_BUDGET", "required substeps exceed 1000");
    const double H = DurationS / static_cast<double>(NSub);
    CoupledE2Session Cand = *this;
    double Y[7] = {Cand.I, Cand.V, Cand.Q, 0.0, 0.0, 0.0, 0.0};
    const double Wmag0 = 0.5 * (P.L0H + P.LqHPerM * Cand.Q) * Cand.I * Cand.I;
    const double K0 = 0.5 * P.MassKg * Cand.V * Cand.V;
    double SafeTime = 0.0;
    for (int S = 0; S < NSub; ++S)
    {
        double K1[7], K2[7], K3[7], K4[7];
        CoupledDeriv D; double Tmp[7];
        auto Eval = [&](const double In[7], double Out[7]) -> bool
        {
            CoupledDeriv Dv; if (!CoupledDerivEval(P, In, Dv)) return false;
            for (int J = 0; J < 7; ++J) Out[J] = Dv.d[J];
            return true;
        };
        if (!Eval(Y, K1)) return Ref(St, "REFUSED_NUMERIC_DOMAIN", "derivative failed");
        for (int J = 0; J < 7; ++J) Tmp[J] = Y[J] + 0.5 * H * K1[J];
        if (!CoupledCheck(P, Tmp, P.EAvailableJ - Cand.WSourceTotalJ) || !Eval(Tmp, K2))
        {
            OutPrepared.bHasAdmissibleInterval = true; OutPrepared.AdmissibleIntervalS = SafeTime;
            return Ref(St, Tmp[0] < 0.0 ? "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED" : ((P.VocV - P.RintOhm * Tmp[0]) * Tmp[0] < 0.0 ? "REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER" : (Tmp[0] > P.ImaxA ? "REFUSED_SOURCE_OVERCURRENT" : ((P.VocV - P.RintOhm * Tmp[0]) * Tmp[0] > P.PterminalMaxW ? "REFUSED_SOURCE_OVERPOWER" : "REFUSED_INSUFFICIENT_SOURCE_ENERGY"))), "source/load constraint exceeded");
        }
        for (int J = 0; J < 7; ++J) Tmp[J] = Y[J] + 0.5 * H * K2[J];
        if (!CoupledCheck(P, Tmp, P.EAvailableJ - Cand.WSourceTotalJ) || !Eval(Tmp, K3))
        {
            OutPrepared.bHasAdmissibleInterval = true; OutPrepared.AdmissibleIntervalS = SafeTime;
            return Ref(St, Tmp[0] < 0.0 ? "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED" : ((P.VocV - P.RintOhm * Tmp[0]) * Tmp[0] < 0.0 ? "REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER" : (Tmp[0] > P.ImaxA ? "REFUSED_SOURCE_OVERCURRENT" : ((P.VocV - P.RintOhm * Tmp[0]) * Tmp[0] > P.PterminalMaxW ? "REFUSED_SOURCE_OVERPOWER" : "REFUSED_INSUFFICIENT_SOURCE_ENERGY"))), "source/load constraint exceeded");
        }
        for (int J = 0; J < 7; ++J) Tmp[J] = Y[J] + H * K3[J];
        if (!CoupledCheck(P, Tmp, P.EAvailableJ - Cand.WSourceTotalJ) || !Eval(Tmp, K4))
        {
            OutPrepared.bHasAdmissibleInterval = true; OutPrepared.AdmissibleIntervalS = SafeTime;
            return Ref(St, Tmp[0] < 0.0 ? "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED" : ((P.VocV - P.RintOhm * Tmp[0]) * Tmp[0] < 0.0 ? "REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER" : (Tmp[0] > P.ImaxA ? "REFUSED_SOURCE_OVERCURRENT" : ((P.VocV - P.RintOhm * Tmp[0]) * Tmp[0] > P.PterminalMaxW ? "REFUSED_SOURCE_OVERPOWER" : "REFUSED_INSUFFICIENT_SOURCE_ENERGY"))), "source/load constraint exceeded");
        }
        double YN[7];
        for (int J = 0; J < 7; ++J) YN[J] = Y[J] + (H / 6.0) * (K1[J] + 2 * K2[J] + 2 * K3[J] + K4[J]);
        if (!CoupledCheck(P, YN, P.EAvailableJ - Cand.WSourceTotalJ - Y[6]))
        {
            OutPrepared.bHasAdmissibleInterval = true; OutPrepared.AdmissibleIntervalS = SafeTime;
            if (YN[0] < 0.0) return Ref(St, "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "current became negative/recharge");
            const double TP = (P.VocV - P.RintOhm * YN[0]) * YN[0];
            if (TP < 0.0) return Ref(St, "REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER", "negative terminal power");
            if (YN[0] > P.ImaxA) return Ref(St, "REFUSED_SOURCE_OVERCURRENT", "overcurrent");
            if (TP > P.PterminalMaxW) return Ref(St, "REFUSED_SOURCE_OVERPOWER", "overpower");
            return Ref(St, "REFUSED_INSUFFICIENT_SOURCE_ENERGY", "source energy insufficient");
        }
        for (int J = 0; J < 7; ++J) Y[J] = YN[J];
        SafeTime += H;
    }
    const double Wsrc = Cand.WSourceTotalJ + (Cand.Pending.Metrics.count("x") ? 0.0 : 0.0) + 0.0;
    const double WsrcDelta = Y[6];
    const double QintD = Y[3], QcoilD = Y[4], QloadD = Y[5];
    const double Wmag1 = 0.5 * (P.L0H + P.LqHPerM * Y[2]) * Y[0] * Y[0];
    const double K1e = 0.5 * P.MassKg * Y[1] * Y[1];
    const double dW = Wmag1 - Wmag0, dK = K1e - K0;
    const double residual = WsrcDelta - (dW + dK + QintD + QcoilD + QloadD);
    const double scale = (std::max)({1.0, std::abs(WsrcDelta), std::abs(dW), std::abs(dK), std::abs(QintD) + std::abs(QcoilD) + std::abs(QloadD)});
    if (std::abs(residual) > 1e-5 + 1e-6 * scale)
        return Ref(St, "REFUSED_ENERGY_LEDGER_RESIDUAL", "coupled energy ledger residual exceeded tolerance");
    Cand.EAvailableJ -= WsrcDelta; Cand.I = Y[0]; Cand.V = Y[1]; Cand.Q = Y[2];
    Cand.WSourceTotalJ += WsrcDelta; Cand.QInternalTotalJ += QintD; Cand.QCoilTotalJ += QcoilD; Cand.QLoadTotalJ += QloadD;
    if (Cand.EAvailableJ < -1e-12 || Cand.EAvailableJ > P.ECapacityJ + 1e-12)
        return Ref(St, "REFUSED_SOURCE_DEPLETED", "reservoir boundary violated");
    if (Cand.EAvailableJ < 0.0) Cand.EAvailableJ = 0.0;
    const double Qjoule = QintD + QcoilD + QloadD;
    int ThermalUpdates = 0;
    if (!StageHeat(Cand.Thermal, Cand.ThermalSession, Qjoule, ThermalUpdates, St)) return false;
    Cand.ThermalCumulativeHeatJ += Qjoule;
    Cand.Pending.Metrics.clear();
    auto& M = Cand.Pending.Metrics;
    M["E_before_J"] = EAvailableJ; M["E_after_J"] = Cand.EAvailableJ;
    M["W_source_oc_J"] = WsrcDelta; M["W_terminal_J"] = WsrcDelta - QintD;
    M["Q_internal_J"] = QintD; M["Q_coil_J"] = QcoilD; M["Q_load_J"] = QloadD;
    M["Q_joule_J"] = Qjoule; M["delta_Wmag_J"] = dW; M["delta_K_J"] = dK;
    M["Wmag_after_J"] = Wmag1; M["K_after_J"] = K1e;
    M["final_i_A"] = Y[0]; M["final_v_m_per_s"] = Y[1]; M["final_q_m"] = Y[2];
    M["final_flux_Wb"] = (P.L0H + P.LqHPerM * Y[2]) * Y[0];
    M["residual_J"] = residual; M["compensation_J"] = 0.0; M["substeps"] = NSub;
    M["thermal_update_count"] = ThermalUpdates; M["thermal_temp_K"] = Cand.Thermal.TemperatureK;
    M["thermal_internal_energy_J"] = Cand.Thermal.InternalEnergyJ;
    M["W_source_total_cum_J"] = Cand.WSourceTotalJ; M["Q_internal_total_cum_J"] = Cand.QInternalTotalJ;
    M["Q_coil_total_cum_J"] = Cand.QCoilTotalJ; M["Q_load_total_cum_J"] = Cand.QLoadTotalJ;
    M["thermal_cumulative_heat_J"] = Cand.ThermalCumulativeHeatJ;
    Cand.Env.Revision = Env.Revision + 1; Cand.Env.SimulationTimeS = Env.SimulationTimeS + DurationS;
    Cand.Pending.bOk = true; Cand.Pending.StatusCode = "OK"; Cand.Pending.bStateChanged = true;
    Cand.Pending.RequestId = RequestId; Cand.Pending.Envelope = Cand.Env;
    Cand.Pending.SnapshotJson = CoupledSnapshot(Cand, Cand.Env.Revision, Cand.Env.SimulationTimeS);
    OutPrepared = Cand.Pending; OutPrepared.bOk = true; OutPrepared.StatusCode = "OK"; OutPrepared.bStateChanged = true;
    OutPrepared.RequestId = RequestId; OutPrepared.Envelope = Cand.Env; OutPrepared.SnapshotJson = Cand.Pending.SnapshotJson;
    OutPrepared.Metrics = Cand.Pending.Metrics;
    Cand.PendingRequestId = RequestId; Cand.PendingSignature = OutSignature;
    OutCandidate = Cand;
    return OK(St);
}
bool CoupledE2Session::Commit(const std::string& RequestId, const std::string& Signature, CoupledE2Session& Candidate,
    TxResult& OutResult, EmStatus& St)
{
    if (Candidate.PendingRequestId != RequestId || Candidate.PendingSignature != Signature)
        return Ref(St, "REFUSED_INVALID_PROTOCOL", "prepared token mismatch");
    if (Candidate.Env.Revision != Env.Revision + 1)
        return Ref(St, "REFUSED_STALE_PREPARED_REVISION", "state revision changed since prepare");
    TxResult R = Candidate.Pending; R.bIdempotentReplay = false; R.bStateChanged = true; R.Envelope = Candidate.Env;
    R.RequestId = RequestId; R.SnapshotJson = CoupledSnapshot(Candidate, Candidate.Env.Revision, Candidate.Env.SimulationTimeS);
    ApplyJournal(Candidate.Journal, P.JournalMaxEntries, RequestId, Signature, R);
    *this = Candidate;
    OutResult = R; return OK(St);
}
bool CoupledE2Session::Step(const std::string& RequestId, double DurationS, const std::string* ExpectedRevision,
    TxResult& OutResult, EmStatus& St)
{
    TxResult Prep; std::string Signature; CoupledE2Session Cand; bool Replay = false;
    if (!Prepare(RequestId, DurationS, ExpectedRevision, Prep, Signature, Cand, Replay, St))
    { OutResult = Prep; OutResult.bOk = false; OutResult.StatusCode = St.Code; OutResult.Reason = St.Message; return false; }
    if (Replay) { OutResult = Prep; return OK(St); }
    return Commit(RequestId, Signature, Cand, OutResult, St);
}
std::string CoupledE2Session::SerializeSnapshot(EmStatus& St) const
{
    std::string J = CoupledSnapshot(*this, Env.Revision, Env.SimulationTimeS);
    if (J.size() > kStateMaxSnapshotBytes) { Ref(St, "REFUSED_BUDGET_EXCEEDED", "snapshot exceeds 65536 bytes"); return ""; }
    OK(St); return J;
}
bool CoupledE2Session::DeserializeSnapshot(const std::string& Json, EmStatus& St)
{
    return DeserializeSnapshot(Json, "Data/Materials/materials.csv", St);
}
bool CoupledE2Session::DeserializeSnapshot(const std::string& Json, const std::string& CatalogCsvPath, EmStatus& St)
{
    if (!ValidateEnvelopeFields(Json, "coupled_e2_slider")) return Ref(St, "REFUSED_SNAPSHOT_INVALID", "invalid/unknown schema/model/fields");
    CoupledE2Protocol NP; std::string Sid;
    NP.ThermalCatalogCsv = CatalogCsvPath;
    GetFieldString(Json, "state_id", Sid); NP.StateId = Sid;
    double* Fields[] = {&NP.ECapacityJ, &NP.EAvailableJ, &NP.VocV, &NP.RintOhm, &NP.RcoilOhm, &NP.RloadOhm,
                        &NP.ImaxA, &NP.PterminalMaxW, &NP.L0H, &NP.LqHPerM, &NP.MassKg, &NP.QMin, &NP.QMax,
                        &NP.VMax, &NP.Q0, &NP.V0, &NP.I0, &NP.ThermalMassKg, &NP.ThermalInitialK, &NP.ThermalValidMaxK};
    const char* Keys[] = {"E_capacity_J","E_available_J","VocV","RintOhm","RcoilOhm","RloadOhm","ImaxA","PterminalMaxW",
                          "L0H","LqHPerM","MassKg","QMin","QMax","VMax","Q0","V0","I0","ThermalMassKg","ThermalInitialK","ThermalValidMaxK"};
    for (int I = 0; I < 20; ++I) if (!GetDouble(Json, Keys[I], *Fields[I])) return Ref(St, "REFUSED_SNAPSHOT_INVALID", "missing numeric snapshot field");
    long long Jm; if (!GetInt(Json, "journal_max_entries", Jm)) return Ref(St, "REFUSED_SNAPSHOT_INVALID", "missing journal max");
    NP.JournalMaxEntries = static_cast<int>(Jm);
    CoupledE2Session NS;
    if (!NS.Init(NP, St)) return false;
    long long Rev; double Time; if (!GetInt(Json, "revision", Rev) || !GetDouble(Json, "time_s", Time) || Rev < 1 || Time < 0.0)
        return Ref(St, "REFUSED_SNAPSHOT_INVALID", "invalid revision/time");
    NS.Env.Revision = Rev; NS.Env.SimulationTimeS = Time;
    double Qc, Ic, Vc, Ws, Qi, QcT, QlT, Ht;
    if (!GetDouble(Json, "current_Q", Qc) || !GetDouble(Json, "current_I", Ic) || !GetDouble(Json, "current_V", Vc) ||
        !GetDouble(Json, "W_source_total_J", Ws) || !GetDouble(Json, "Q_internal_total_J", Qi) ||
        !GetDouble(Json, "Q_coil_total_J", QcT) || !GetDouble(Json, "Q_load_total_J", QlT) ||
        !GetDouble(Json, "thermal_cumulative_heat_J", Ht)) return Ref(St, "REFUSED_SNAPSHOT_INVALID", "missing payload state field");
    if (Qc < NP.QMin || Qc > NP.QMax || Ic < 0.0 || NS.EAvailableJ < 0.0 || NS.EAvailableJ > NP.ECapacityJ || Ht < 0.0)
        return Ref(St, "REFUSED_SNAPSHOT_INVALID", "snapshot state out of bounds");
    NS.Q = Qc; NS.I = Ic; NS.V = Vc; NS.WSourceTotalJ = Ws; NS.QInternalTotalJ = Qi; NS.QCoilTotalJ = QcT; NS.QLoadTotalJ = QlT;
    int Upd = 0;
    if (Ht > 0.0)
    {
        NS.ThermalCumulativeHeatJ = 0.0;
        if (!StageHeat(NS.Thermal, NS.ThermalSession, Ht, Upd, St)) return Ref(St, "REFUSED_THERMAL_SINK_FAILURE", St.Message);
        NS.ThermalCumulativeHeatJ = Ht;
    }
    *this = NS; return OK(St);
}

// ================= RLC state transaction =================
bool RlcTxSession::Init(const RlcTxProtocol& Protocol, EmStatus& St)
{
    P = Protocol; Env = StateEnvelope{};
    if (!SafeId(P.StateId)) return Ref(St, "REFUSED_INVALID_SOURCE_ID", "state_id invalid");
    if (P.Topology != "rlc" && P.Topology != "rc" && P.Topology != "rl") return Ref(St, "REFUSED_INVALID_PROTOCOL", "topology invalid");
    if (!std::isfinite(P.RCoil) || !std::isfinite(P.RLoad) || !std::isfinite(P.LH) || !std::isfinite(P.CF) || !std::isfinite(P.VSource) || !std::isfinite(P.Q0) || !std::isfinite(P.I0))
        return Ref(St, "REFUSED_NONFINITE", "RLC params finite");
    if (P.JournalMaxEntries < 1 || P.JournalMaxEntries > kStateMaxJournalEntries) return Ref(St, "REFUSED_BUDGET_EXCEEDED", "journal max");
    if (!InitThermal(P.ThermalCatalogCsv, "Copper", P.ThermalMassKg, P.ThermalInitialK, P.ThermalValidMaxK, Thermal, ThermalSession, St)) return false;
    Env.StateId = P.StateId; Env.ModelId = "rlc_state"; Env.Revision = 1; Env.SimulationTimeS = 0.0; Env.Units = "SI";
    Env.Capability = "RLC_EXACT_KERNEL_NATIVE_TRANSACTION"; Env.JournalMaxEntries = P.JournalMaxEntries;
    T = 0.0; Q = P.Q0; I = P.I0; QCoilCumulativeJ = WSourceCumulativeJ = 0.0; Journal.clear(); return OK(St);
}
static std::string RlcSnapshot(const RlcTxSession& S)
{
    std::ostringstream O; O << std::setprecision(17);
    O << "{\"schema_version\":\"" << kStateSchemaVersion << "\",\"state_id\":\"" << S.Env.StateId
      << "\",\"model_id\":\"rlc_state\",\"revision\":" << S.Env.Revision << ",\"time_s\":" << Num(S.T)
      << ",\"units\":\"SI\",\"capability\":\"" << S.Env.Capability << "\",\"journal_max_entries\":" << S.Env.JournalMaxEntries
      << ",\"topology\":\"" << S.P.Topology << "\",\"Rcoil\":" << Num(S.P.RCoil) << ",\"Rload\":" << Num(S.P.RLoad)
      << ",\"L\":" << Num(S.P.LH) << ",\"C\":" << Num(S.P.CF) << ",\"Vsource\":" << Num(S.P.VSource)
      << ",\"Q\":" << Num(S.Q) << ",\"I\":" << Num(S.I) << ",\"flux\":" << Num(S.P.LH * S.I)
      << ",\"Qcoil_cum\":" << Num(S.QCoilCumulativeJ) << ",\"Wsrc_cum\":" << Num(S.WSourceCumulativeJ)
      << ",\"thermal_mass\":" << Num(S.P.ThermalMassKg) << ",\"thermal_init_T\":" << Num(S.P.ThermalInitialK)
      << ",\"thermal_valid_max\":" << Num(S.P.ThermalValidMaxK) << ",\"thermal_cum_heat\":" << Num(S.Thermal.CumulativeHeatJ)
      << ",\"journal_size\":" << S.Journal.size() << "}";
    return O.str();
}
bool RlcTxSession::Step(const std::string& RequestId, double DurationS, const std::string* ExpectedRevision, TxResult& Out, EmStatus& St)
{
    Out = TxResult{}; Out.RequestId = RequestId;
    if (!SafeId(RequestId)) return Ref(St, "REFUSED_INVALID_SOURCE_ID", "request id invalid");
    if (!std::isfinite(DurationS) || DurationS < 1e-9 || DurationS > 0.05) return Ref(St, "REFUSED_NUMERIC_DOMAIN", "duration invalid");
    std::string Exp = ExpectedRevision ? *ExpectedRevision : "";
    if (ExpectedRevision) { char* E=nullptr; long long V=std::strtoll(Exp.c_str(),&E,10); if(E==Exp.c_str()||*E!='\0'||V!=Env.Revision) return Ref(St,"REFUSED_STALE_REVISION","stale revision"); }
    std::string Sg = Sig(RequestId + "|" + Num(DurationS) + "|" + Exp);
    const CoupledJournalEntry* Ent = FindJournal(Journal, RequestId);
    if (Ent) { if (Ent->PayloadSignature != Sg) return Ref(St, "REFUSED_REQUEST_ID_CONFLICT", "conflict"); Out = Ent->Result; Out.bIdempotentReplay = true; Out.bStateChanged = false; return OK(St); }
    RlcProtocol RP; RP.Topology = P.Topology=="rc"?ERlcTopology::RC:(P.Topology=="rl"?ERlcTopology::RL:ERlcTopology::RLC);
    RP.Steps = 1; RP.DtS = DurationS; RP.RCoilOhm = P.RCoil; RP.RLoadOhm = P.RLoad; RP.LH = P.LH; RP.CF = P.CF;
    RP.Q0C = Q; RP.I0A = I; RP.VoltageInitialV = P.VSource;
    RlcResult RR; EmStatus RSt;
    if (!SimulateRlc(RP, RR, RSt)) { Out.bOk=false; Out.StatusCode=RSt.Code; Out.Reason=RSt.Message; return Ref(St,RSt.Code.c_str(),RSt.Message); }
    ThermalSinkView TmpView = Thermal; FThermalSession TmpSess = ThermalSession; int Upd = 0;
    if (!StageHeat(TmpView, TmpSess, RR.QCoilTotalJ, Upd, St)) { Out.StatusCode=St.Code; Out.Reason=St.Message; return false; }
    Q = RR.FinalQC; I = RR.FinalIA; T += DurationS; QCoilCumulativeJ += RR.QCoilTotalJ; WSourceCumulativeJ += RR.WSourceTotalJ;
    Thermal = TmpView; ThermalSession = TmpSess; Env.Revision++; Env.SimulationTimeS = T;
    Out.bOk = true; Out.StatusCode = "OK"; Out.bStateChanged = true; Out.Envelope = Env;
    Out.Metrics["final_q_C"] = Q; Out.Metrics["final_i_A"] = I; Out.Metrics["flux_Wb"] = P.LH * I;
    Out.Metrics["W_source_J"] = RR.WSourceTotalJ; Out.Metrics["Q_coil_J"] = RR.QCoilTotalJ; Out.Metrics["Q_load_J"] = RR.QLoadTotalJ;
    Out.Metrics["residual_J"] = RR.EnergyResidualJ; Out.Metrics["thermal_cum_heat_J"] = Thermal.CumulativeHeatJ;
    Out.SnapshotJson = RlcSnapshot(*this);
    ApplyJournal(Journal, P.JournalMaxEntries, RequestId, Sg, Out); return OK(St);
}
std::string RlcTxSession::SerializeSnapshot(EmStatus& St) const { std::string J = RlcSnapshot(*this); if (J.size() > kStateMaxSnapshotBytes) { Ref(St,"REFUSED_BUDGET_EXCEEDED","snapshot size"); return ""; } OK(St); return J; }
bool RlcTxSession::DeserializeSnapshot(const std::string& Json, EmStatus& St)
{
    return DeserializeSnapshot(Json, "Data/Materials/materials.csv", St);
}
bool RlcTxSession::DeserializeSnapshot(const std::string& Json, const std::string& CatalogCsvPath, EmStatus& St)
{
    if (!ValidateEnvelopeFields(Json, "rlc_state")) return Ref(St, "REFUSED_SNAPSHOT_INVALID", "snapshot invalid");
    RlcTxProtocol NP; std::string Sid, Topo; GetFieldString(Json, "state_id", Sid); GetFieldString(Json, "topology", Topo);
    NP.ThermalCatalogCsv = CatalogCsvPath; NP.StateId = Sid; NP.Topology = Topo;
    if (!GetDouble(Json,"Rcoil",NP.RCoil)||!GetDouble(Json,"Rload",NP.RLoad)||!GetDouble(Json,"L",NP.LH)||!GetDouble(Json,"C",NP.CF)||
        !GetDouble(Json,"Vsource",NP.VSource)||!GetDouble(Json,"thermal_mass",NP.ThermalMassKg)||!GetDouble(Json,"thermal_init_T",NP.ThermalInitialK)||
        !GetDouble(Json,"thermal_valid_max",NP.ThermalValidMaxK)) return Ref(St,"REFUSED_SNAPSHOT_INVALID","missing fields");
    long long Jm, Rev; double Time, Qv, Iv, Qc, Wcum, Ht;
    if (!GetInt(Json,"journal_max_entries",Jm)||!GetInt(Json,"revision",Rev)||!GetDouble(Json,"time_s",Time)||!GetDouble(Json,"Q",Qv)||
        !GetDouble(Json,"I",Iv)||!GetDouble(Json,"Qcoil_cum",Qc)||!GetDouble(Json,"Wsrc_cum",Wcum)||!GetDouble(Json,"thermal_cum_heat",Ht))
        return Ref(St,"REFUSED_SNAPSHOT_INVALID","missing state fields");
    NP.JournalMaxEntries = static_cast<int>(Jm);
    RlcTxSession NS; if (!NS.Init(NP, St)) return false;
    NS.Env.Revision=Rev; NS.Env.SimulationTimeS=Time; NS.T=Time; NS.Q=Qv; NS.I=Iv; NS.QCoilCumulativeJ=Qc; NS.WSourceCumulativeJ=Wcum;
    if (Ht > 0.0) { int Upd=0; NS.Thermal.CumulativeHeatJ=0; if (!StageHeat(NS.Thermal,NS.ThermalSession,Ht,Upd,St)) return false; NS.Thermal.CumulativeHeatJ=Ht; }
    *this = NS; return OK(St);
}

// ================= Magnetic hysteresis memory transaction =================
bool MagneticTxSession::Init(const MagneticTxProtocol& Protocol, EmStatus& St)
{
    P = Protocol; Env = StateEnvelope{};
    if (!SafeId(P.StateId)) return Ref(St, "REFUSED_INVALID_SOURCE_ID", "state id invalid");
    if (P.NDemag < 0.0 || P.NDemag > 1.0 || P.Chi <= 0.0 || P.VolumeM3 <= 0.0 || P.Weights.empty() || P.Weights.size() != P.Thresholds.size() || P.Weights.size() > kStateMaxPlay)
        return Ref(St, "REFUSED_NUMERIC_DOMAIN", "magnetic params invalid");
    if (P.JournalMaxEntries < 1 || P.JournalMaxEntries > kStateMaxJournalEntries) return Ref(St, "REFUSED_BUDGET_EXCEEDED", "journal max");
    if (!InitThermal(P.ThermalCatalogCsv, "Copper", P.ThermalMassKg, P.ThermalInitialK, P.ThermalValidMaxK, Thermal, ThermalSession, St)) return false;
    Env.StateId=P.StateId; Env.ModelId="magnetic_play_memory"; Env.Revision=1; Env.SimulationTimeS=0; Env.Units="SI";
    Env.Capability="MAGNETIC_PLAY_HYSTERESIS_MEMORY_NATIVE_TRANSACTION"; Env.JournalMaxEntries=P.JournalMaxEntries;
    T=0.0; History.clear(); HApplied=0.0; QDissCumulativeJ=0.0; Journal.clear(); return OK(St);
}
static std::string MagSnapshot(const MagneticTxSession& S)
{
    std::ostringstream O; O << std::setprecision(17);
    O << "{\"schema_version\":\"" << kStateSchemaVersion << "\",\"state_id\":\"" << S.Env.StateId
      << "\",\"model_id\":\"magnetic_play_memory\",\"revision\":" << S.Env.Revision << ",\"time_s\":" << Num(S.T)
      << ",\"units\":\"SI\",\"capability\":\"" << S.Env.Capability << "\",\"journal_max_entries\":" << S.Env.JournalMaxEntries
      << ",\"N_demag\":" << Num(S.P.NDemag) << ",\"chi\":" << Num(S.P.Chi) << ",\"volume\":" << Num(S.P.VolumeM3)
      << ",\"thermal_mass\":" << Num(S.P.ThermalMassKg) << ",\"thermal_init_T\":" << Num(S.P.ThermalInitialK)
      << ",\"thermal_valid_max\":" << Num(S.P.ThermalValidMaxK) << ",\"H_applied\":" << Num(S.HApplied)
      << ",\"Qdiss_cum\":" << Num(S.QDissCumulativeJ) << ",\"thermal_cum_heat\":" << Num(S.Thermal.CumulativeHeatJ)
      << ",\"weights\":[";
    for (size_t I=0; I<S.P.Weights.size(); ++I) { if(I) O << ","; O << Num(S.P.Weights[I]); }
    O << "],\"thresholds\":["; for (size_t I=0; I<S.P.Thresholds.size(); ++I) { if(I) O << ","; O << Num(S.P.Thresholds[I]); }
    O << "],\"history\":["; for (size_t I=0; I<S.History.size(); ++I) { if(I) O << ","; O << Num(S.History[I]); }
    O << "],\"journal_size\":" << S.Journal.size() << "}";
    return O.str();
}
bool MagneticTxSession::Step(const std::string& RequestId, double HStep, const std::string* ExpectedRevision, TxResult& Out, EmStatus& St)
{
    Out = TxResult{}; Out.RequestId = RequestId;
    if (!SafeId(RequestId)) return Ref(St, "REFUSED_INVALID_SOURCE_ID", "request id invalid");
    if (!std::isfinite(HStep)) return Ref(St, "REFUSED_NONFINITE", "field must be finite");
    std::string Exp = ExpectedRevision ? *ExpectedRevision : "";
    if (ExpectedRevision) { char* E=nullptr; long long V=std::strtoll(Exp.c_str(),&E,10); if(E==Exp.c_str()||*E!='\0'||V!=Env.Revision) return Ref(St,"REFUSED_STALE_REVISION","stale revision"); }
    std::string Sg = Sig(RequestId + "|" + Num(HStep) + "|" + Exp);
    const CoupledJournalEntry* Ent = FindJournal(Journal, RequestId);
    if (Ent) { if (Ent->PayloadSignature != Sg) return Ref(St, "REFUSED_REQUEST_ID_CONFLICT", "conflict"); Out=Ent->Result; Out.bIdempotentReplay=true; Out.bStateChanged=false; return OK(St); }
    if (History.size() >= kStateMaxHistory) return Ref(St, "REFUSED_BUDGET_EXCEEDED", "hysteresis history exceeds 256; snapshot/history bound");
    MagMaterialProtocol MP; MP.Operation = EMagMaterialOp::HystHistory; MP.Model = EMagMaterialModel::Play;
    MP.NDemag=P.NDemag; MP.Chi=P.Chi; MP.VolumeM3=P.VolumeM3; MP.TemperatureK=300.0; MP.TempMinK=280.0; MP.TempMaxK=400.0;
    MP.Weights=P.Weights; MP.Thresholds=P.Thresholds; MP.History=History; MP.History.push_back(HApplied + HStep);
    MagMaterialResult MR; EmStatus MSt;
    if (!SimulateMagneticMaterial(MP, MR, MSt)) { Out.StatusCode=MSt.Code; Out.Reason=MSt.Message; return Ref(St,MSt.Code.c_str(),MSt.Message); }
    const double dQ = MR.QDissTotalJ - QDissCumulativeJ;
    ThermalSinkView TV = Thermal; FThermalSession TS = ThermalSession; int Upd=0;
    if (dQ > 0.0 && !StageHeat(TV, TS, dQ, Upd, St)) { Out.StatusCode=St.Code; Out.Reason=St.Message; return false; }
    History.push_back(HApplied + HStep); HApplied += HStep; T += 1.0; QDissCumulativeJ = MR.QDissTotalJ;
    Thermal = TV; ThermalSession = TS; Env.Revision++; Env.SimulationTimeS = T;
    Out.bOk=true; Out.StatusCode="OK"; Out.bStateChanged=true; Out.Envelope=Env;
    Out.Metrics["final_M_A_per_m"]=MR.FinalM; Out.Metrics["final_H_int_A_per_m"]=MR.FinalHInt;
    Out.Metrics["final_B_T"]=MR.FinalB; Out.Metrics["Q_diss_total_J"]=MR.QDissTotalJ;
    Out.Metrics["Q_diss_delta_J"]=dQ; Out.Metrics["thermal_update_count"]=Upd;
    Out.Metrics["history_size"]=static_cast<double>(History.size()); Out.Metrics["thermal_cum_heat_J"]=Thermal.CumulativeHeatJ;
    Out.SnapshotJson = MagSnapshot(*this); ApplyJournal(Journal, P.JournalMaxEntries, RequestId, Sg, Out); return OK(St);
}
std::string MagneticTxSession::SerializeSnapshot(EmStatus& St) const { std::string J = MagSnapshot(*this); if (J.size() > kStateMaxSnapshotBytes) { Ref(St,"REFUSED_BUDGET_EXCEEDED","snapshot size"); return ""; } OK(St); return J; }
bool MagneticTxSession::DeserializeSnapshot(const std::string& Json, EmStatus& St)
{
    return DeserializeSnapshot(Json, "Data/Materials/materials.csv", St);
}
bool MagneticTxSession::DeserializeSnapshot(const std::string& Json, const std::string& CatalogCsvPath, EmStatus& St)
{
    if (!ValidateEnvelopeFields(Json, "magnetic_play_memory")) return Ref(St, "REFUSED_SNAPSHOT_INVALID", "snapshot invalid");
    MagneticTxProtocol NP; std::string Sid; GetFieldString(Json,"state_id",Sid); NP.ThermalCatalogCsv=CatalogCsvPath; NP.StateId=Sid;
    if (!GetDouble(Json,"N_demag",NP.NDemag)||!GetDouble(Json,"chi",NP.Chi)||!GetDouble(Json,"volume",NP.VolumeM3)||
        !GetDouble(Json,"thermal_mass",NP.ThermalMassKg)||!GetDouble(Json,"thermal_init_T",NP.ThermalInitialK)||
        !GetDouble(Json,"thermal_valid_max",NP.ThermalValidMaxK)) return Ref(St,"REFUSED_SNAPSHOT_INVALID","missing fields");
    if (!GetDoubleArray(Json,"weights",NP.Weights)||!GetDoubleArray(Json,"thresholds",NP.Thresholds)) return Ref(St,"REFUSED_SNAPSHOT_INVALID","weights/thresholds");
    std::vector<double> Hist; if (!GetDoubleArray(Json,"history",Hist)) return Ref(St,"REFUSED_SNAPSHOT_INVALID","history");
    long long Jm, Rev; double Time, Ha, Qc, Ht;
    if (!GetInt(Json,"journal_max_entries",Jm)||!GetInt(Json,"revision",Rev)||!GetDouble(Json,"time_s",Time)||
        !GetDouble(Json,"H_applied",Ha)||!GetDouble(Json,"Qdiss_cum",Qc)||!GetDouble(Json,"thermal_cum_heat",Ht))
        return Ref(St,"REFUSED_SNAPSHOT_INVALID","missing state fields");
    NP.JournalMaxEntries=static_cast<int>(Jm);
    MagneticTxSession NS; if (!NS.Init(NP, St)) return false;
    if (Hist.size() > static_cast<size_t>(kStateMaxHistory) || NP.Weights.size() > static_cast<size_t>(kStateMaxPlay))
        return Ref(St, "REFUSED_SNAPSHOT_INVALID", "snapshot history/play count exceeds bound");
    NS.Env.Revision=Rev; NS.Env.SimulationTimeS=Time; NS.T=Time; NS.History=Hist; NS.HApplied=Ha; NS.QDissCumulativeJ=Qc;
    if (Ht > 0.0) { int Upd=0; NS.Thermal.CumulativeHeatJ=0; if (!StageHeat(NS.Thermal,NS.ThermalSession,Ht,Upd,St)) return false; NS.Thermal.CumulativeHeatJ=Ht; }
    *this = NS; return OK(St);
}

// ================= Constant-capacity conduction graph transaction =================
bool ConductionTxSession::Init(const ConductionTxProtocol& Protocol, EmStatus& St)
{
    P = Protocol; Env = StateEnvelope{};
    if (!SafeId(P.StateId)) return Ref(St, "REFUSED_INVALID_SOURCE_ID", "state id invalid");
    if (P.Cells < 1 || P.Cells > 10000 || P.C_JPerK.size()!=P.Cells || P.T0K.size()!=P.Cells || P.TMinK.size()!=P.Cells || P.TMaxK.size()!=P.Cells)
        return Ref(St, "REFUSED_INVALID_PROTOCOL", "cell arrays invalid");
    if (P.Edges.size()!=P.G_WPerK.size() || P.Edges.size() > 10000) return Ref(St, "REFUSED_INVALID_PROTOCOL", "edge arrays invalid");
    for (int I=0; I<P.Cells; ++I) if (!std::isfinite(P.C_JPerK[I])||P.C_JPerK[I]<=0||!std::isfinite(P.T0K[I])||P.T0K[I]<P.TMinK[I]||P.T0K[I]>P.TMaxK[I]) return Ref(St,"REFUSED_NUMERIC_DOMAIN","cell params invalid");
    for (size_t E=0; E<P.Edges.size(); ++E) if (P.Edges[E].first<0||P.Edges[E].first>=P.Cells||P.Edges[E].second<0||P.Edges[E].second>=P.Cells||P.Edges[E].first==P.Edges[E].second||!std::isfinite(P.G_WPerK[E])||P.G_WPerK[E]<0) return Ref(St,"REFUSED_NUMERIC_DOMAIN","edge invalid");
    if (P.JournalMaxEntries<1||P.JournalMaxEntries>kStateMaxJournalEntries) return Ref(St, "REFUSED_BUDGET_EXCEEDED", "journal max");
    Env.StateId=P.StateId; Env.ModelId="conduction_graph_const_c"; Env.Revision=1; Env.SimulationTimeS=0; Env.Units="SI";
    Env.Capability="CONDUCTION_GRAPH_CONSTANT_CAPACITY_NATIVE_TRANSACTION"; Env.JournalMaxEntries=P.JournalMaxEntries;
    TSim=0; T=P.T0K; U.resize(P.Cells); for(int I=0;I<P.Cells;++I) U[I]=P.C_JPerK[I]*T[I]; Journal.clear(); return OK(St);
}
static std::string CondSnapshot(const ConductionTxSession& S)
{
    std::ostringstream O; O << std::setprecision(17);
    O << "{\"schema_version\":\"" << kStateSchemaVersion << "\",\"state_id\":\"" << S.Env.StateId
      << "\",\"model_id\":\"conduction_graph_const_c\",\"revision\":" << S.Env.Revision
      << ",\"time_s\":" << Num(S.TSim) << ",\"units\":\"SI\",\"capability\":\"" << S.Env.Capability
      << "\",\"journal_max_entries\":" << S.Env.JournalMaxEntries << ",\"cells\":" << S.P.Cells << ",\"C\":[";
    for (int I=0;I<S.P.Cells;++I){ if(I) O<<","; O<<Num(S.P.C_JPerK[I]); }
    O << "],\"Tmin\":["; for(int I=0;I<S.P.Cells;++I){ if(I) O<<","; O<<Num(S.P.TMinK[I]); }
    O << "],\"Tmax\":["; for(int I=0;I<S.P.Cells;++I){ if(I) O<<","; O<<Num(S.P.TMaxK[I]); }
    O << "],\"temperature\":["; for(int I=0;I<S.P.Cells;++I){ if(I) O<<","; O<<Num(S.T[I]); }
    O << "],\"edges_count\":" << S.P.Edges.size() << ",\"edges\":[";
    for (size_t E=0;E<S.P.Edges.size();++E){ if(E) O<<","; O<<"\""<<S.P.Edges[E].first<<":"<<S.P.Edges[E].second<<":"<<Num(S.P.G_WPerK[E])<<"\""; }
    O << "],\"journal_size\":" << S.Journal.size() << "}"; return O.str();
}
bool ConductionTxSession::Step(const std::string& RequestId, double DurationS, const std::string* ExpectedRevision, TxResult& Out, EmStatus& St)
{
    Out = TxResult{}; Out.RequestId = RequestId;
    if (!SafeId(RequestId)) return Ref(St, "REFUSED_INVALID_SOURCE_ID", "request id invalid");
    if (!std::isfinite(DurationS)||DurationS<1e-9||DurationS>1e6) return Ref(St,"REFUSED_NUMERIC_DOMAIN","duration invalid");
    std::string Exp = ExpectedRevision ? *ExpectedRevision : "";
    if (ExpectedRevision) { char* E=nullptr; long long V=std::strtoll(Exp.c_str(),&E,10); if(E==Exp.c_str()||*E!='\0'||V!=Env.Revision) return Ref(St,"REFUSED_STALE_REVISION","stale revision"); }
    std::string Sg = Sig(RequestId + "|" + Num(DurationS) + "|" + Exp);
    const CoupledJournalEntry* Ent = FindJournal(Journal, RequestId);
    if (Ent) { if (Ent->PayloadSignature != Sg) return Ref(St, "REFUSED_REQUEST_ID_CONFLICT", "conflict"); Out=Ent->Result; Out.bIdempotentReplay=true; Out.bStateChanged=false; return OK(St); }
    ThermalGraphProtocol GP; GP.GraphType=EThermalGraphType::Slab1D; GP.Steps=1; GP.DtS=DurationS; GP.SubstepBudget=100000; GP.EdgeEvalBudget=500000000;
    for (int I=0;I<P.Cells;++I) { ThermalCellSpec C; C.bConstantCapacity=true; C.MassKg=1.0; C.VolumeM3=1e-3; C.CFixtureJPerK=P.C_JPerK[I]; C.T0K=T[I]; C.TminK=P.TMinK[I]; C.TmaxK=P.TMaxK[I]; GP.Cells.push_back(C); }
    for (size_t E=0;E<P.Edges.size();++E) { ThermalEdgeSpec ES; ES.I=P.Edges[E].first; ES.J=P.Edges[E].second; ES.bExplicitG=true; ES.G_WPerK=P.G_WPerK[E]; GP.Edges.push_back(ES); }
    ThermalGraphResult GR; EmStatus GSt;
    if (!SimulateThermalGraph(GP, GR, GSt)) { Out.StatusCode=GSt.Code; Out.Reason=GSt.Message; return Ref(St,GSt.Code.c_str(),GSt.Message); }
    Env.Revision++; TSim += DurationS; Env.SimulationTimeS = TSim; T = GR.FinalTemperatureK; U = GR.FinalInternalEnergyJ;
    Out.bOk=true; Out.StatusCode="OK"; Out.bStateChanged=true; Out.Envelope=Env;
    Out.Metrics["total_internal_energy_J"]=GR.TotalInternalEnergyJ; Out.Metrics["delta_internal_energy_J"]=GR.DeltaTotalInternalEnergyJ;
    Out.Metrics["external_reservoir_J"]=GR.ExternalReservoirEnergyChangeJ; Out.Metrics["energy_residual_J"]=GR.EnergyResidualJ;
    Out.Metrics["substeps"]=GR.SubstepsTotal; Out.Metrics["max_temperature_K"]=*std::max_element(T.begin(),T.end());
    Out.SnapshotJson = CondSnapshot(*this); ApplyJournal(Journal, P.JournalMaxEntries, RequestId, Sg, Out); return OK(St);
}
std::string ConductionTxSession::SerializeSnapshot(EmStatus& St) const { std::string J=CondSnapshot(*this); if(J.size()>kStateMaxSnapshotBytes){Ref(St,"REFUSED_BUDGET_EXCEEDED","snapshot size");return "";} OK(St); return J; }
bool ConductionTxSession::DeserializeSnapshot(const std::string& Json, EmStatus& St)
{
    if (!ValidateEnvelopeFields(Json, "conduction_graph_const_c")) return Ref(St,"REFUSED_SNAPSHOT_INVALID","snapshot invalid");
    ConductionTxProtocol NP; std::string Sid; GetFieldString(Json,"state_id",Sid); NP.StateId=Sid;
    long long Cells, Jm, Rev; double Time;
    if (!GetInt(Json,"cells",Cells)||!GetInt(Json,"journal_max_entries",Jm)||!GetInt(Json,"revision",Rev)||!GetDouble(Json,"time_s",Time)||Cells<1||Cells>10000)
        return Ref(St,"REFUSED_SNAPSHOT_INVALID","envelope fields");
    NP.Cells=static_cast<int>(Cells); NP.JournalMaxEntries=static_cast<int>(Jm);
    if (!GetDoubleArray(Json,"C",NP.C_JPerK)||!GetDoubleArray(Json,"Tmin",NP.TMinK)||!GetDoubleArray(Json,"Tmax",NP.TMaxK)) return Ref(St,"REFUSED_SNAPSHOT_INVALID","cell arrays");
    std::vector<double> Tcur; if (!GetDoubleArray(Json,"temperature",Tcur)) return Ref(St,"REFUSED_SNAPSHOT_INVALID","temperature");
    std::string ERaw; if (!GetFieldRaw(Json,"edges",ERaw)||ERaw.size()<2||ERaw.front()!='['||ERaw.back()!=']') return Ref(St,"REFUSED_SNAPSHOT_INVALID","edges");
    NP.Edges.clear(); NP.G_WPerK.clear();
    std::string Body=ERaw.substr(1,ERaw.size()-2);
    if (!Body.empty()) {
        std::stringstream SS(Body); std::string Item;
        auto ParseIntTok = [](const std::string& T, int& Out) -> bool {
            if (T.empty()) return false;
            char* E = nullptr; const long V = std::strtol(T.c_str(), &E, 10);
            if (E == T.c_str() || *E != '\0' || V < -2147483647L - 1L || V > 2147483647L) return false;
            Out = static_cast<int>(V); return true;
        };
        auto ParseDblTok = [](const std::string& T, double& Out) -> bool {
            if (T.empty()) return false;
            char* E = nullptr; const double V = std::strtod(T.c_str(), &E);
            if (E == T.c_str() || *E != '\0' || !std::isfinite(V)) return false;
            Out = V; return true;
        };
        while (std::getline(SS,Item,',')) {
            if (Item.size()<3||Item.front()!='"'||Item.back()!='"') return Ref(St,"REFUSED_SNAPSHOT_INVALID","edge item");
            std::string V=Item.substr(1,Item.size()-2); size_t A=V.find(':'), B=V.find(':',A+1);
            if (A==std::string::npos||B==std::string::npos) return Ref(St,"REFUSED_SNAPSHOT_INVALID","edge format");
            if (V.find(':',B+1)!=std::string::npos) return Ref(St,"REFUSED_SNAPSHOT_INVALID","edge extra colon");
            int I=0, J=0; double G=0.0;
            if (!ParseIntTok(V.substr(0,A),I)||!ParseIntTok(V.substr(A+1,B-A-1),J)||!ParseDblTok(V.substr(B+1),G))
                return Ref(St,"REFUSED_SNAPSHOT_INVALID","edge numeric parse");
            NP.Edges.push_back({I,J}); NP.G_WPerK.push_back(G);
        }
    }
    NP.T0K=Tcur;
    ConductionTxSession NS; if (!NS.Init(NP, St)) return false;
    NS.Env.Revision=Rev; NS.Env.SimulationTimeS=Time; NS.TSim=Time; NS.T=Tcur; for(int I=0;I<NP.Cells;++I) NS.U[I]=NS.P.C_JPerK[I]*NS.T[I];
    *this=NS; return OK(St);
}
} // namespace em
} // namespace spf
