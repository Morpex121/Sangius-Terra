#include "spf/ThermalSnapshot.h"
#include "spf/Version.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <vector>

namespace spf
{
namespace
{
// Prefix every helper with SpfTs to remain safe in UE unity builds.
constexpr float SpfTsSmall = 1.0e-8f;

std::string SpfTsQuote(const std::string& S)
{
    std::ostringstream O;
    O << '"';
    for (unsigned char C : S)
    {
        switch (C)
        {
        case '"': O << "\\\""; break;
        case '\\': O << "\\\\"; break;
        case '\b': O << "\\b"; break;
        case '\f': O << "\\f"; break;
        case '\n': O << "\\n"; break;
        case '\r': O << "\\r"; break;
        case '\t': O << "\\t"; break;
        default:
            if (C < 0x20) O << "\\u" << std::hex << std::setw(4) << std::setfill('0') << int(C) << std::dec;
            else O << char(C);
        }
    }
    O << '"';
    return O.str();
}

std::string SpfTsTrim(const std::string& S)
{
    size_t A = 0;
    while (A < S.size() && std::isspace(static_cast<unsigned char>(S[A]))) ++A;
    size_t B = S.size();
    while (B > A && std::isspace(static_cast<unsigned char>(S[B - 1]))) --B;
    return S.substr(A, B - A);
}

bool SpfTsParseDouble(const std::string& Text, double& Out)
{
    if (Text.empty()) return false;
    errno = 0;
    char* End = nullptr;
    const double V = std::strtod(Text.c_str(), &End);
    if (End == Text.c_str() || *End != '\0' || errno == ERANGE || !std::isfinite(V)) return false;
    Out = V;
    return true;
}

uint32_t SpfTsFloatBits(float V)
{
    uint32_t U = 0;
    std::memcpy(&U, &V, sizeof(U));
    return U;
}

std::string SpfTsHex32(uint32_t V)
{
    std::ostringstream O;
    O << std::hex << std::setw(8) << std::setfill('0') << V;
    return O.str();
}

std::string SpfTsHex64(uint64_t V)
{
    std::ostringstream O;
    O << std::hex << std::setw(16) << std::setfill('0') << V;
    return O.str();
}

std::string SpfTsStateObject(const FThermalStateView& S)
{
    std::ostringstream O;
    O << "{\"temperature_K\":" << FormatSnapshotNumber(S.TemperatureK)
      << ",\"temperature_unit\":\"K\""
      << ",\"phase\":" << SpfTsQuote(PhaseName(S.Phase))
      << ",\"solid_fraction\":" << FormatSnapshotNumber(S.SolidFraction)
      << ",\"internal_energy_J\":" << FormatSnapshotNumber(S.InternalEnergyJ)
      << ",\"enthalpy_J_per_kg\":" << FormatSnapshotNumber(S.EnthalpyJPerKg)
      << "}";
    return O.str();
}

std::string SpfTsLedgerObject(const FThermalLedgerView& L)
{
    std::ostringstream O;
    O << "{\"internal_energy_before_J\":" << FormatSnapshotNumber(L.InternalEnergyBeforeJ, 15)
      << ",\"requested_heat_J\":" << FormatSnapshotNumber(L.RequestedHeatJ, 15)
      << ",\"applied_heat_J\":" << FormatSnapshotNumber(L.AppliedHeatJ, 15)
      << ",\"internal_energy_after_J\":" << FormatSnapshotNumber(L.InternalEnergyAfterJ, 15)
      << ",\"residual_J\":" << FormatSnapshotNumber(L.ResidualJ, 15)
      << ",\"applied_residual_J\":" << FormatSnapshotNumber(L.AppliedResidualJ, 15)
      << ",\"requested_residual_J\":" << FormatSnapshotNumber(L.RequestedResidualJ, 15)
      << ",\"clamped_heat_J\":" << FormatSnapshotNumber(L.ClampedHeatJ, 15)
      << ",\"energy_conserved\":" << (L.bEnergyConserved ? "true" : "false")
      << ",\"requested_energy_conserved\":" << (L.bRequestedEnergyConserved ? "true" : "false")
      << ",\"clamped\":" << (L.bClamped ? "true" : "false")
      << ",\"ledger_status\":" << SpfTsQuote(L.LedgerStatus)
      << ",\"signed_energy_input_J\":" << FormatSnapshotNumber(L.SignedEnergyInputJ, 15)
      << ",\"unapplied_energy_J\":" << FormatSnapshotNumber(L.UnappliedEnergyJ, 15)
      << ",\"rejected_energy_J\":" << FormatSnapshotNumber(L.RejectedEnergyJ, 15)
      << ",\"rejection_reason\":" << SpfTsQuote(L.RejectionReason)
      << "}";
    return O.str();
}

std::string SpfTsMakeErrorMessage(const std::string& Prefix, const std::string& Detail)
{
    return Prefix.empty() ? Detail : (Prefix + ": " + Detail);
}

void SpfTsFail(FThermalOpStatus& S, const std::string& Code, const std::string& Message)
{
    S.bOk = false;
    S.Status = "ERROR";
    S.ErrorCode = Code;
    S.ErrorMessage = Message;
}

void SpfTsOk(FThermalOpStatus& S)
{
    S.bOk = true;
    S.Status = "OK";
    S.ErrorCode.clear();
    S.ErrorMessage.clear();
}

FThermalLedgerView SpfTsComputeLedger(float EnergyBefore, double RequestedDouble, float RequestedFloat,
    float AppliedHeat, float EnergyAfter)
{
    FThermalLedgerView L;
    L.InternalEnergyBeforeJ = EnergyBefore;
    L.RequestedHeatJ = RequestedDouble;
    L.SignedEnergyInputJ = RequestedDouble;
    L.AppliedHeatJ = static_cast<double>(AppliedHeat);
    L.InternalEnergyAfterJ = static_cast<double>(EnergyAfter);
    L.ResidualJ = static_cast<double>(EnergyBefore) + static_cast<double>(RequestedFloat) - static_cast<double>(EnergyAfter);
    L.AppliedResidualJ = static_cast<double>(EnergyBefore) + static_cast<double>(AppliedHeat) - static_cast<double>(EnergyAfter);
    L.RequestedResidualJ = static_cast<double>(EnergyBefore) + RequestedDouble - static_cast<double>(EnergyAfter);
    L.ClampedHeatJ = RequestedDouble - static_cast<double>(AppliedHeat);
    L.UnappliedEnergyJ = RequestedDouble - static_cast<double>(AppliedHeat);
    L.bClamped = std::abs(L.ClampedHeatJ) > 1.0e-4 * std::max(1.0, std::abs(RequestedDouble));
    L.bEnergyConserved = std::abs(L.AppliedResidualJ) <=
        1.0e-4 * std::max(1.0, std::max(std::abs(double(EnergyAfter)), std::abs(double(RequestedFloat))));
    L.bRequestedEnergyConserved = std::abs(L.RequestedResidualJ) <=
        1.0e-4 * std::max(1.0, std::max(std::abs(double(EnergyAfter)), std::abs(RequestedDouble)));
    if (L.bRequestedEnergyConserved && !L.bClamped)
    {
        L.LedgerStatus = "CONSERVED";
        L.RejectionReason = "NONE";
        L.RejectedEnergyJ = 0.0;
    }
    else if (L.bClamped && EnergyAfter == 0.f)
    {
        L.LedgerStatus = "CLAMPED_AT_ZERO_ENERGY";
        L.RejectionReason = "CLAMPED_AT_ZERO_ENERGY";
        L.RejectedEnergyJ = L.UnappliedEnergyJ;
    }
    else
    {
        L.LedgerStatus = "REQUESTED_VS_APPLIED_MISMATCH";
        L.RejectionReason = "REQUESTED_VS_APPLIED_MISMATCH";
        L.RejectedEnergyJ = L.UnappliedEnergyJ;
    }
    return L;
}

void SpfTsFillStateFromProfile(const FMaterialProfile& P, float MassKg, FThermalStateView& S)
{
    S.TemperatureK = P.Temperature_K;
    S.TemperatureUnit = "K";
    S.Phase = P.Phase;
    S.SolidFraction = P.SolidFraction;
    S.bHasSolidFraction = true; // fusion progress fraction semantics; bridge exposes NOT_SUPPORTED for liquid/vapor fractions
    S.InternalEnergyJ = P.InternalEnergy_J;
    S.EnthalpyJPerKg = P.InternalEnergy_J / std::max(MassKg, SpfTsSmall);
}

bool SpfTsValidateStateFinite(const FMaterialProfile& P)
{
    return std::isfinite(P.Temperature_K) && std::isfinite(P.InternalEnergy_J) &&
        std::isfinite(P.SolidFraction);
}

// Minimal JSON value/parser (prefix-safe for UE unity build).
struct SpfTsJValue
{
    enum class EType { Null, Bool, Number, String, Array, Object };
    EType Type = EType::Null;
    bool BoolValue = false;
    double NumberValue = 0.0;
    std::string StringValue;
    std::vector<SpfTsJValue> ArrayValue;
    std::vector<std::pair<std::string, SpfTsJValue>> ObjectValue;

    const SpfTsJValue* Get(const std::string& Key) const
    {
        if (Type != EType::Object) return nullptr;
        for (const auto& KV : ObjectValue)
            if (KV.first == Key) return &KV.second;
        return nullptr;
    }
};

class SpfTsJsonParser
{
public:
    explicit SpfTsJsonParser(const std::string& InText) : Text(InText) {}
    bool Parse(SpfTsJValue& Out, std::string& OutError)
    {
        SkipWs();
        if (!ParseValue(Out)) { OutError = Error; return false; }
        SkipWs();
        if (Pos != Text.size()) { OutError = "trailing characters after JSON root"; return false; }
        return true;
    }

private:
    const std::string& Text;
    size_t Pos = 0;
    std::string Error;

    void SkipWs()
    {
        while (Pos < Text.size() && std::isspace(static_cast<unsigned char>(Text[Pos]))) ++Pos;
    }
    bool Fail(const std::string& M) { if (Error.empty()) Error = M; return false; }
    bool ParseValue(SpfTsJValue& Out)
    {
        SkipWs();
        if (Pos >= Text.size()) return Fail("unexpected end of JSON");
        const char C = Text[Pos];
        if (C == '{') return ParseObject(Out);
        if (C == '[') return ParseArray(Out);
        if (C == '"') { Out.Type = SpfTsJValue::EType::String; return ParseString(Out.StringValue); }
        if (C == 't' && Text.compare(Pos, 4, "true") == 0) { Pos += 4; Out.Type = SpfTsJValue::EType::Bool; Out.BoolValue = true; return true; }
        if (C == 'f' && Text.compare(Pos, 5, "false") == 0) { Pos += 5; Out.Type = SpfTsJValue::EType::Bool; Out.BoolValue = false; return true; }
        if (C == 'n' && Text.compare(Pos, 4, "null") == 0) { Pos += 4; Out.Type = SpfTsJValue::EType::Null; return true; }
        if (C == '-' || (C >= '0' && C <= '9')) return ParseNumber(Out);
        return Fail("unexpected JSON token");
    }
    bool ParseObject(SpfTsJValue& Out)
    {
        Out.Type = SpfTsJValue::EType::Object;
        ++Pos;
        SkipWs();
        if (Pos < Text.size() && Text[Pos] == '}') { ++Pos; return true; }
        while (true)
        {
            SkipWs();
            if (Pos >= Text.size() || Text[Pos] != '"') return Fail("expected object key");
            std::string Key;
            if (!ParseString(Key)) return false;
            SkipWs();
            if (Pos >= Text.size() || Text[Pos] != ':') return Fail("expected ':'");
            ++Pos;
            SpfTsJValue V;
            if (!ParseValue(V)) return false;
            Out.ObjectValue.emplace_back(Key, std::move(V));
            SkipWs();
            if (Pos >= Text.size()) return Fail("unterminated object");
            if (Text[Pos] == ',') { ++Pos; continue; }
            if (Text[Pos] == '}') { ++Pos; return true; }
            return Fail("expected ',' or '}'");
        }
    }
    bool ParseArray(SpfTsJValue& Out)
    {
        Out.Type = SpfTsJValue::EType::Array;
        ++Pos;
        SkipWs();
        if (Pos < Text.size() && Text[Pos] == ']') { ++Pos; return true; }
        while (true)
        {
            SpfTsJValue V;
            if (!ParseValue(V)) return false;
            Out.ArrayValue.push_back(std::move(V));
            SkipWs();
            if (Pos >= Text.size()) return Fail("unterminated array");
            if (Text[Pos] == ',') { ++Pos; continue; }
            if (Text[Pos] == ']') { ++Pos; return true; }
            return Fail("expected ',' or ']'");
        }
    }
    bool ParseString(std::string& Out)
    {
        ++Pos;
        while (Pos < Text.size())
        {
            const char C = Text[Pos++];
            if (C == '"') return true;
            if (C == '\\')
            {
                if (Pos >= Text.size()) return Fail("unterminated escape");
                const char E = Text[Pos++];
                switch (E)
                {
                case '"': Out.push_back('"'); break;
                case '\\': Out.push_back('\\'); break;
                case '/': Out.push_back('/'); break;
                case 'b': Out.push_back('\b'); break;
                case 'f': Out.push_back('\f'); break;
                case 'n': Out.push_back('\n'); break;
                case 'r': Out.push_back('\r'); break;
                case 't': Out.push_back('\t'); break;
                case 'u':
                {
                    if (Pos + 4 > Text.size()) return Fail("short unicode escape");
                    unsigned Code = 0;
                    for (int I = 0; I < 4; ++I)
                    {
                        const char H = Text[Pos++];
                        Code <<= 4;
                        if (H >= '0' && H <= '9') Code |= unsigned(H - '0');
                        else if (H >= 'a' && H <= 'f') Code |= unsigned(H - 'a' + 10);
                        else if (H >= 'A' && H <= 'F') Code |= unsigned(H - 'A' + 10);
                        else return Fail("invalid unicode escape");
                    }
                    if (Code <= 0x7F) Out.push_back(char(Code));
                    else Out.push_back('?');
                    break;
                }
                default: return Fail("unknown escape");
                }
            }
            else Out.push_back(C);
        }
        return Fail("unterminated string");
    }
    bool ParseNumber(SpfTsJValue& Out)
    {
        const char* Start = Text.c_str() + Pos;
        char* End = nullptr;
        errno = 0;
        const double V = std::strtod(Start, &End);
        if (End == Start || errno == ERANGE || !std::isfinite(V)) return Fail("invalid JSON number");
        Pos += static_cast<size_t>(End - Start);
        Out.Type = SpfTsJValue::EType::Number;
        Out.NumberValue = V;
        return true;
    }
};

bool SpfTsGetNumber(const SpfTsJValue& Obj, const char* Key, double& Out, std::string& Err)
{
    const SpfTsJValue* V = Obj.Get(Key);
    if (!V || V->Type != SpfTsJValue::EType::Number || !std::isfinite(V->NumberValue))
    {
        Err = std::string("missing/invalid numeric field: ") + Key;
        return false;
    }
    Out = V->NumberValue;
    return true;
}
bool SpfTsGetBool(const SpfTsJValue& Obj, const char* Key, bool& Out, std::string& Err)
{
    const SpfTsJValue* V = Obj.Get(Key);
    if (!V || V->Type != SpfTsJValue::EType::Bool)
    {
        Err = std::string("missing/invalid boolean field: ") + Key;
        return false;
    }
    Out = V->BoolValue;
    return true;
}
bool SpfTsGetString(const SpfTsJValue& Obj, const char* Key, std::string& Out, std::string& Err)
{
    const SpfTsJValue* V = Obj.Get(Key);
    if (!V || V->Type != SpfTsJValue::EType::String)
    {
        Err = std::string("missing/invalid string field: ") + Key;
        return false;
    }
    Out = V->StringValue;
    return true;
}
bool SpfTsGetObject(const SpfTsJValue& Obj, const char* Key, const SpfTsJValue*& Out, std::string& Err)
{
    Out = Obj.Get(Key);
    if (!Out || Out->Type != SpfTsJValue::EType::Object)
    {
        Err = std::string("missing/invalid object field: ") + Key;
        return false;
    }
    return true;
}
bool SpfTsParseState(const SpfTsJValue& Obj, FThermalStateView& S, std::string& Err)
{
    double T = 0, SF = 0, E = 0, H = 0;
    if (!SpfTsGetNumber(Obj, "temperature_K", T, Err) ||
        !SpfTsGetNumber(Obj, "solid_fraction", SF, Err) ||
        !SpfTsGetNumber(Obj, "internal_energy_J", E, Err) ||
        !SpfTsGetNumber(Obj, "enthalpy_J_per_kg", H, Err))
        return false;
    std::string Phase;
    if (!SpfTsGetString(Obj, "phase", Phase, Err)) return false;
    const int Code = PhaseCodeFromName(Phase);
    if (Code < 0) { Err = "invalid phase: " + Phase; return false; }
    S.TemperatureK = static_cast<float>(T);
    S.SolidFraction = static_cast<float>(SF);
    S.InternalEnergyJ = static_cast<float>(E);
    S.EnthalpyJPerKg = static_cast<float>(H);
    S.Phase = static_cast<EMaterialPhase>(Code);
    S.bHasSolidFraction = true;
    return true;
}
} // namespace

bool MakeThermalMaterialRevision(const MaterialRecord& Record, const std::string& CatalogPathUsed,
    FThermalMaterialRevisionView& OutRevision)
{
    OutRevision.CatalogSourcePath = SourcePath;
    OutRevision.CatalogPathUsed = CatalogPathUsed;
    OutRevision.CatalogRow = Record.SourceLine;
    OutRevision.SourceCommit = SourceCommit;
    OutRevision.RevisionId = std::string(SourceCommit) + ":" + std::to_string(Record.SourceLine);
    return true;
}

std::string PhaseNameFromCode(int Code)
{
    switch (Code)
    {
    case 0: return "Solid";
    case 1: return "Liquid";
    case 2: return "Gas";
    case 3: return "Plasma";
    default: return "Unknown";
    }
}

int PhaseCodeFromName(const std::string& Name)
{
    if (Name == "Solid") return 0;
    if (Name == "Liquid") return 1;
    if (Name == "Gas") return 2;
    if (Name == "Plasma") return 3;
    return -1;
}

std::string FormatSnapshotNumber(double Value, int Precision)
{
    if (!std::isfinite(Value)) return "null";
    std::ostringstream O;
    O << std::setprecision(Precision) << Value;
    return O.str();
}

std::string Fnv1a64Hex(const std::string& Text)
{
    uint64_t H = 14695981039346656037ULL;
    for (unsigned char C : Text)
    {
        H ^= static_cast<uint64_t>(C);
        H *= 1099511628211ULL;
    }
    return SpfTsHex64(H);
}

bool InitializeThermalSession(const std::string& CsvPath, const std::string& MaterialId,
    double MassKg, double InitialTemperatureK, FThermalSession& OutSession,
    FThermalOpStatus& OutStatus)
{
    OutSession = FThermalSession{};
    if (MaterialId.empty())
    {
        SpfTsFail(OutStatus, "INVALID_INPUT", "--material is required");
        return false;
    }
    if (!std::isfinite(MassKg) || MassKg <= 0.0 || MassKg > 1.0e12)
    {
        SpfTsFail(OutStatus, "INVALID_INPUT", "mass_kg must be finite and > 0");
        return false;
    }
    if (!std::isfinite(InitialTemperatureK) || InitialTemperatureK < 0.0 || InitialTemperatureK > 1.0e7)
    {
        SpfTsFail(OutStatus, "INVALID_INPUT", "initial_temperature_K must be finite and >= 0");
        return false;
    }
    const float FloatT0 = static_cast<float>(InitialTemperatureK);
    const float Mass = static_cast<float>(MassKg);
    if (!std::isfinite(FloatT0) || FloatT0 < 0.f || !std::isfinite(Mass) || Mass <= 0.f)
    {
        SpfTsFail(OutStatus, "NUMERIC_OVERFLOW", "input is outside finite float32 solver range");
        return false;
    }
    MaterialRecord Rec;
    std::string Err;
    if (!LoadMaterialById(CsvPath, MaterialId, Rec, Err))
    {
        const bool bNotFound = Err.find("not found") != std::string::npos;
        SpfTsFail(OutStatus, bNotFound ? "MATERIAL_NOT_FOUND" : "CATALOG_ERROR", Err);
        return false;
    }
    FMaterialProfile Profile = BuildProfileFromRecord(Rec);
    Profile.Temperature_K = FloatT0;
    Profile.AddHeatEnergy(0.f, Mass);
    if (!SpfTsValidateStateFinite(Profile))
    {
        SpfTsFail(OutStatus, "NUMERIC_OVERFLOW", "thermal state exceeded finite float32 solver range");
        return false;
    }
    OutSession.bValid = true;
    OutSession.Record = Rec;
    OutSession.Profile = Profile;
    OutSession.MassKg = Mass;
    MakeThermalMaterialRevision(Rec, CsvPath, OutSession.Revision);
    SpfTsOk(OutStatus);
    return true;
}

bool ReadThermalState(const FThermalSession& Session, FThermalStateView& OutState,
    FThermalOpStatus& OutStatus)
{
    if (!Session.bValid)
    {
        SpfTsFail(OutStatus, "INVALID_SESSION", "thermal session is not initialized or restored");
        return false;
    }
    SpfTsFillStateFromProfile(Session.Profile, Session.MassKg, OutState);
    SpfTsOk(OutStatus);
    return true;
}

bool ApplyThermalEnergy(FThermalSession& Session, double SignedEnergyJ,
    FThermalStateView& OutBefore, FThermalStateView& OutAfter,
    FThermalLedgerView& OutLedger, FThermalOpStatus& OutStatus)
{
    if (!Session.bValid)
    {
        SpfTsFail(OutStatus, "INVALID_SESSION", "thermal session is not initialized or restored");
        return false;
    }
    if (!std::isfinite(SignedEnergyJ))
    {
        SpfTsFail(OutStatus, "INVALID_INPUT", "heat_energy_J must be finite");
        return false;
    }
    const float RequestedHeat = static_cast<float>(SignedEnergyJ);
    if (!std::isfinite(RequestedHeat))
    {
        SpfTsFail(OutStatus, "NUMERIC_OVERFLOW", "input is outside finite float32 solver range");
        return false;
    }
    FMaterialProfile Next = Session.Profile;
    SpfTsFillStateFromProfile(Next, Session.MassKg, OutBefore);
    const float EnergyBefore = Next.InternalEnergy_J;
    const float AppliedHeat = Next.AddHeatEnergy(RequestedHeat, Session.MassKg);
    if (!SpfTsValidateStateFinite(Next) || !std::isfinite(AppliedHeat))
    {
        SpfTsFail(OutStatus, "NUMERIC_OVERFLOW", "thermal state exceeded finite float32 solver range");
        return false;
    }
    const float EnergyAfter = Next.InternalEnergy_J;
    OutLedger = SpfTsComputeLedger(EnergyBefore, SignedEnergyJ, RequestedHeat, AppliedHeat, EnergyAfter);
    SpfTsFillStateFromProfile(Next, Session.MassKg, OutAfter);
    // Commit only after every input/state check succeeds.
    Session.Profile = Next;
    SpfTsOk(OutStatus);
    return true;
}

bool BuildThermalSnapshot(const std::string& CsvPath, const std::string& MaterialId,
    double MassKg, double InitialTemperatureK, double HeatEnergyJ,
    FThermalSnapshotView& OutSnapshot, FThermalOpStatus& OutStatus)
{
    if (!std::isfinite(HeatEnergyJ))
    {
        SpfTsFail(OutStatus, "INVALID_INPUT", "heat_energy_J must be finite");
        return false;
    }
    const float RequestedHeat = static_cast<float>(HeatEnergyJ);
    if (!std::isfinite(RequestedHeat))
    {
        SpfTsFail(OutStatus, "NUMERIC_OVERFLOW", "input is outside finite float32 solver range");
        return false;
    }
    FThermalSession Session;
    if (!InitializeThermalSession(CsvPath, MaterialId, MassKg, InitialTemperatureK, Session, OutStatus))
        return false;
    FThermalStateView Before, After;
    FThermalLedgerView Ledger;
    if (!ApplyThermalEnergy(Session, HeatEnergyJ, Before, After, Ledger, OutStatus))
        return false;
    OutSnapshot = FThermalSnapshotView{};
    OutSnapshot.MaterialId = Session.Record.Id;
    OutSnapshot.MaterialRevision = Session.Revision;
    OutSnapshot.SolverVersion = Version;
    OutSnapshot.Algorithm = "adapted_material_profile_enthalpy";
    OutSnapshot.SolverSourceCommit = SourceCommit;
    OutSnapshot.InputMassKg = MassKg;
    OutSnapshot.InputInitialTemperatureK = InitialTemperatureK;
    OutSnapshot.InputHeatEnergyJ = HeatEnergyJ;
    OutSnapshot.Before = Before;
    OutSnapshot.After = After;
    OutSnapshot.Ledger = Ledger;
    OutSnapshot.ChecksumValue = Fnv1a64Hex(SnapshotCanonicalString(OutSnapshot));
    SpfTsOk(OutStatus);
    return true;
}

std::string SnapshotCanonicalString(const FThermalSnapshotView& S)
{
    std::ostringstream C;
    C << "spf-thermal-snapshot-v1"
      << ";model=" << S.ModelId
      << ";material=" << S.MaterialId
      << ";row=" << S.MaterialRevision.CatalogRow
      << ";solver=" << S.Algorithm
      << ";solver_version=" << S.SolverVersion
      << ";source_commit=" << S.SolverSourceCommit
      << ";mass=" << SpfTsHex32(SpfTsFloatBits(static_cast<float>(S.InputMassKg)))
      << ";t0=" << SpfTsHex32(SpfTsFloatBits(static_cast<float>(S.InputInitialTemperatureK)))
      << ";heat=" << SpfTsHex32(SpfTsFloatBits(static_cast<float>(S.InputHeatEnergyJ)))
      << ";t_before=" << SpfTsHex32(SpfTsFloatBits(S.Before.TemperatureK))
      << ";e_before=" << SpfTsHex32(SpfTsFloatBits(S.Before.InternalEnergyJ))
      << ";phase_before=" << static_cast<int>(S.Before.Phase)
      << ";solid_before=" << SpfTsHex32(SpfTsFloatBits(S.Before.SolidFraction))
      << ";applied=" << SpfTsHex32(SpfTsFloatBits(static_cast<float>(S.Ledger.AppliedHeatJ)))
      << ";t_after=" << SpfTsHex32(SpfTsFloatBits(S.After.TemperatureK))
      << ";e_after=" << SpfTsHex32(SpfTsFloatBits(S.After.InternalEnergyJ))
      << ";phase_after=" << static_cast<int>(S.After.Phase)
      << ";solid_after=" << SpfTsHex32(SpfTsFloatBits(S.After.SolidFraction));
    return C.str();
}

bool VerifyThermalSnapshotChecksum(const FThermalSnapshotView& Snapshot,
    std::string& OutExpectedChecksum, FThermalOpStatus& OutStatus)
{
    if (Snapshot.ChecksumAlgorithm != "fnv1a64" || Snapshot.ChecksumCanonicalFormat != "spf-thermal-snapshot-v1")
    {
        SpfTsFail(OutStatus, "UNSUPPORTED_CHECKSUM_ALGORITHM", "unsupported checksum algorithm/canonical format");
        return false;
    }
    OutExpectedChecksum = Fnv1a64Hex(SnapshotCanonicalString(Snapshot));
    if (OutExpectedChecksum != Snapshot.ChecksumValue)
    {
        SpfTsFail(OutStatus, "CHECKSUM_MISMATCH",
            "snapshot checksum mismatch: expected " + OutExpectedChecksum + ", got " + Snapshot.ChecksumValue);
        return false;
    }
    SpfTsOk(OutStatus);
    return true;
}

std::string SerializeThermalSnapshotObject(const FThermalSnapshotView& S)
{
    std::ostringstream O;
    O << "{\"schema_version\":" << SpfTsQuote(S.SchemaVersion)
      << ",\"model\":{\"model_id\":" << SpfTsQuote(S.ModelId)
      << ",\"material_id\":" << SpfTsQuote(S.MaterialId)
      << ",\"material_revision\":{\"catalog_source_path\":" << SpfTsQuote(S.MaterialRevision.CatalogSourcePath)
      << ",\"catalog_path_used\":" << SpfTsQuote(S.MaterialRevision.CatalogPathUsed)
      << ",\"catalog_row\":" << S.MaterialRevision.CatalogRow
      << ",\"source_commit\":" << SpfTsQuote(S.MaterialRevision.SourceCommit)
      << ",\"revision_id\":" << SpfTsQuote(S.MaterialRevision.RevisionId)
      << "}},"
      << "\"solver\":{\"solver_id\":" << SpfTsQuote(S.SolverId)
      << ",\"solver_version\":" << SpfTsQuote(S.SolverVersion)
      << ",\"algorithm\":" << SpfTsQuote(S.Algorithm)
      << ",\"source_commit\":" << SpfTsQuote(S.SolverSourceCommit)
      << ",\"numeric_domain\":" << SpfTsQuote(S.NumericDomain)
      << "},"
      << "\"inputs\":{\"mass_kg\":" << FormatSnapshotNumber(S.InputMassKg)
      << ",\"initial_temperature_K\":" << FormatSnapshotNumber(S.InputInitialTemperatureK)
      << ",\"heat_energy_J\":" << FormatSnapshotNumber(S.InputHeatEnergyJ)
      << "},"
      << "\"units\":{\"mass\":\"kg\",\"temperature\":\"K\",\"energy\":\"J\",\"specific_heat\":\"J/(kg*K)\",\"latent_heat\":\"J/kg\",\"enthalpy\":\"J/kg\"},"
      << "\"state\":{\"before\":" << SpfTsStateObject(S.Before)
      << ",\"after\":" << SpfTsStateObject(S.After)
      << "},"
      << "\"energy_ledger\":" << SpfTsLedgerObject(S.Ledger)
      << ",\"checksum\":{\"algorithm\":" << SpfTsQuote(S.ChecksumAlgorithm)
      << ",\"value\":" << SpfTsQuote(S.ChecksumValue)
      << ",\"canonical_format\":" << SpfTsQuote(S.ChecksumCanonicalFormat)
      << "},"
      << "\"canonicalization\":{\"format\":\"spf-thermal-snapshot-v1\",\"encoding\":\"utf-8\","
      << "\"field_order\":[\"model\",\"material\",\"row\",\"solver\",\"solver_version\",\"source_commit\","
      << "\"mass\",\"t0\",\"heat\",\"t_before\",\"e_before\",\"phase_before\",\"solid_before\","
      << "\"applied\",\"t_after\",\"e_after\",\"phase_after\",\"solid_after\"],"
      << "\"numeric_domain\":\"float32_bits_hex\",\"checksum_algorithm\":\"fnv1a64\"},"
      << "\"replay\":{\"policy\":" << SpfTsQuote(S.ReplayPolicy)
      << ",\"state_scope\":" << SpfTsQuote(S.ReplayStateScope)
      << ",\"checksum_covers\":[\"model\",\"material_identity\",\"solver_version\",\"source_commit\",\"inputs_float32\",\"state_before_float32\",\"state_after_float32\",\"applied_heat\"],"
      << "\"numeric_domain\":\"float32\","
      << "\"determinism_scope\":\"same_solver_build_and_declared_float32_domain_only\","
      << "\"note\":\"FNV-1a64 is diagnostic change detection for this declared float solver output, not cryptographic integrity or a cross-platform bitwise equality promise.\""
      << "}}";
    return O.str();
}

std::string SerializeThermalSnapshotResponse(const FThermalSnapshotView& S)
{
    return "{\"status\":\"OK\",\"operation\":\"thermal_snapshot\",\"snapshot\":" +
        SerializeThermalSnapshotObject(S) + "}\n";
}

bool ParseThermalSnapshotJson(const std::string& Json, FThermalSnapshotView& OutSnapshot,
    FThermalOpStatus& OutStatus)
{
    SpfTsJValue Root;
    std::string Err;
    SpfTsJsonParser Parser(Json);
    if (!Parser.Parse(Root, Err))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", Err);
        return false;
    }
    const SpfTsJValue* Snap = &Root;
    if (Root.Get("snapshot"))
    {
        if (!SpfTsGetObject(Root, "snapshot", Snap, Err)) { SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", Err); return false; }
    }
    OutSnapshot = FThermalSnapshotView{};
    if (!SpfTsGetString(*Snap, "schema_version", OutSnapshot.SchemaVersion, Err))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", Err);
        return false;
    }
    if (OutSnapshot.SchemaVersion != "1.0")
    {
        SpfTsFail(OutStatus, "UNSUPPORTED_SNAPSHOT_SCHEMA", "unsupported snapshot schema_version: " + OutSnapshot.SchemaVersion);
        return false;
    }
    const SpfTsJValue* Model = nullptr, *Rev = nullptr, *Solver = nullptr, *Inputs = nullptr;
    const SpfTsJValue* State = nullptr, *Ledger = nullptr, *Checksum = nullptr;
    if (!SpfTsGetObject(*Snap, "model", Model, Err) ||
        !SpfTsGetObject(*Model, "material_revision", Rev, Err) ||
        !SpfTsGetObject(*Snap, "solver", Solver, Err) ||
        !SpfTsGetObject(*Snap, "inputs", Inputs, Err) ||
        !SpfTsGetObject(*Snap, "state", State, Err) ||
        !SpfTsGetObject(*Snap, "energy_ledger", Ledger, Err) ||
        !SpfTsGetObject(*Snap, "checksum", Checksum, Err))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", Err);
        return false;
    }
    if (!SpfTsGetString(*Model, "model_id", OutSnapshot.ModelId, Err) ||
        !SpfTsGetString(*Model, "material_id", OutSnapshot.MaterialId, Err) ||
        !SpfTsGetString(*Rev, "catalog_source_path", OutSnapshot.MaterialRevision.CatalogSourcePath, Err) ||
        !SpfTsGetString(*Rev, "catalog_path_used", OutSnapshot.MaterialRevision.CatalogPathUsed, Err) ||
        !SpfTsGetString(*Rev, "source_commit", OutSnapshot.MaterialRevision.SourceCommit, Err))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", Err);
        return false;
    }
    double Row = 0.0;
    if (!SpfTsGetNumber(*Rev, "catalog_row", Row, Err) || Row <= 0.0 || std::floor(Row) != Row ||
        Row > double(std::numeric_limits<int>::max()))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", "invalid material_revision.catalog_row");
        return false;
    }
    OutSnapshot.MaterialRevision.CatalogRow = static_cast<int>(Row);
    if (const SpfTsJValue* Id = Rev->Get("revision_id"))
    {
        if (Id->Type == SpfTsJValue::EType::String) OutSnapshot.MaterialRevision.RevisionId = Id->StringValue;
    }
    if (!SpfTsGetString(*Solver, "solver_id", OutSnapshot.SolverId, Err) ||
        !SpfTsGetString(*Solver, "solver_version", OutSnapshot.SolverVersion, Err) ||
        !SpfTsGetString(*Solver, "algorithm", OutSnapshot.Algorithm, Err) ||
        !SpfTsGetString(*Solver, "source_commit", OutSnapshot.SolverSourceCommit, Err) ||
        !SpfTsGetString(*Solver, "numeric_domain", OutSnapshot.NumericDomain, Err))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", Err);
        return false;
    }
    if (!SpfTsGetNumber(*Inputs, "mass_kg", OutSnapshot.InputMassKg, Err) ||
        !SpfTsGetNumber(*Inputs, "initial_temperature_K", OutSnapshot.InputInitialTemperatureK, Err) ||
        !SpfTsGetNumber(*Inputs, "heat_energy_J", OutSnapshot.InputHeatEnergyJ, Err))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", Err);
        return false;
    }
    const SpfTsJValue* Before = nullptr, *After = nullptr;
    if (!SpfTsGetObject(*State, "before", Before, Err) ||
        !SpfTsGetObject(*State, "after", After, Err) ||
        !SpfTsParseState(*Before, OutSnapshot.Before, Err) ||
        !SpfTsParseState(*After, OutSnapshot.After, Err))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", Err);
        return false;
    }
    double LedgerBefore = 0.0;
    if (!SpfTsGetNumber(*Ledger, "internal_energy_before_J", LedgerBefore, Err))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", Err);
        return false;
    }
    OutSnapshot.Ledger.InternalEnergyBeforeJ = static_cast<float>(LedgerBefore);
    // parse ledger fields explicitly
    if (!SpfTsGetNumber(*Ledger, "requested_heat_J", OutSnapshot.Ledger.RequestedHeatJ, Err) ||
        !SpfTsGetNumber(*Ledger, "applied_heat_J", OutSnapshot.Ledger.AppliedHeatJ, Err) ||
        !SpfTsGetNumber(*Ledger, "internal_energy_after_J", OutSnapshot.Ledger.InternalEnergyAfterJ, Err) ||
        !SpfTsGetNumber(*Ledger, "residual_J", OutSnapshot.Ledger.ResidualJ, Err) ||
        !SpfTsGetNumber(*Ledger, "applied_residual_J", OutSnapshot.Ledger.AppliedResidualJ, Err) ||
        !SpfTsGetNumber(*Ledger, "requested_residual_J", OutSnapshot.Ledger.RequestedResidualJ, Err) ||
        !SpfTsGetNumber(*Ledger, "clamped_heat_J", OutSnapshot.Ledger.ClampedHeatJ, Err) ||
        !SpfTsGetBool(*Ledger, "energy_conserved", OutSnapshot.Ledger.bEnergyConserved, Err) ||
        !SpfTsGetBool(*Ledger, "requested_energy_conserved", OutSnapshot.Ledger.bRequestedEnergyConserved, Err) ||
        !SpfTsGetBool(*Ledger, "clamped", OutSnapshot.Ledger.bClamped, Err) ||
        !SpfTsGetString(*Ledger, "ledger_status", OutSnapshot.Ledger.LedgerStatus, Err))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", Err);
        return false;
    }
    OutSnapshot.Ledger.SignedEnergyInputJ = OutSnapshot.Ledger.RequestedHeatJ;
    OutSnapshot.Ledger.UnappliedEnergyJ = OutSnapshot.Ledger.RequestedHeatJ - OutSnapshot.Ledger.AppliedHeatJ;
    OutSnapshot.Ledger.RejectedEnergyJ = OutSnapshot.Ledger.bClamped ? OutSnapshot.Ledger.UnappliedEnergyJ : 0.0;
    OutSnapshot.Ledger.RejectionReason = OutSnapshot.Ledger.bClamped ? OutSnapshot.Ledger.LedgerStatus : "NONE";
    if (const SpfTsJValue* V = Ledger->Get("signed_energy_input_J"))
    {
        if (V->Type == SpfTsJValue::EType::Number) OutSnapshot.Ledger.SignedEnergyInputJ = V->NumberValue;
    }
    if (const SpfTsJValue* V = Ledger->Get("unapplied_energy_J"))
    {
        if (V->Type == SpfTsJValue::EType::Number) OutSnapshot.Ledger.UnappliedEnergyJ = V->NumberValue;
    }
    if (const SpfTsJValue* V = Ledger->Get("rejected_energy_J"))
    {
        if (V->Type == SpfTsJValue::EType::Number) OutSnapshot.Ledger.RejectedEnergyJ = V->NumberValue;
    }
    if (const SpfTsJValue* V = Ledger->Get("rejection_reason"))
    {
        if (V->Type == SpfTsJValue::EType::String) OutSnapshot.Ledger.RejectionReason = V->StringValue;
    }
    if (!SpfTsGetString(*Checksum, "algorithm", OutSnapshot.ChecksumAlgorithm, Err) ||
        !SpfTsGetString(*Checksum, "value", OutSnapshot.ChecksumValue, Err))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_JSON", Err);
        return false;
    }
    if (const SpfTsJValue* CF = Checksum->Get("canonical_format"))
    {
        if (CF->Type == SpfTsJValue::EType::String) OutSnapshot.ChecksumCanonicalFormat = CF->StringValue;
    }
    if (const SpfTsJValue* Replay = Snap->Get("replay"))
    {
        if (Replay->Type == SpfTsJValue::EType::Object)
        {
            if (const SpfTsJValue* P = Replay->Get("policy"))
                if (P->Type == SpfTsJValue::EType::String) OutSnapshot.ReplayPolicy = P->StringValue;
            if (const SpfTsJValue* Sc = Replay->Get("state_scope"))
                if (Sc->Type == SpfTsJValue::EType::String) OutSnapshot.ReplayStateScope = Sc->StringValue;
        }
    }
    SpfTsOk(OutStatus);
    return true;
}

bool RestoreThermalSession(const std::string& CsvPath, const FThermalSnapshotView& Snapshot,
    FThermalSession& OutSession, FThermalOpStatus& OutStatus)
{
    OutSession = FThermalSession{};
    std::string ExpectedChecksum;
    if (!VerifyThermalSnapshotChecksum(Snapshot, ExpectedChecksum, OutStatus)) return false;
    if (Snapshot.SchemaVersion != "1.0" ||
        Snapshot.ModelId != "lumped_material_state" ||
        Snapshot.SolverId != "adapted_material_profile_enthalpy" ||
        Snapshot.Algorithm != "adapted_material_profile_enthalpy" ||
        Snapshot.SolverVersion != Version ||
        Snapshot.SolverSourceCommit != SourceCommit ||
        Snapshot.NumericDomain != "float32")
    {
        SpfTsFail(OutStatus, "UNSUPPORTED_SOLVER_OR_MODEL",
            "snapshot model/solver/schema does not match this canonical core build");
        return false;
    }
    if (Snapshot.MaterialRevision.SourceCommit != SourceCommit ||
        Snapshot.MaterialRevision.CatalogSourcePath != SourcePath)
    {
        SpfTsFail(OutStatus, "STALE_MATERIAL_REVISION",
            "snapshot material revision source commit/path does not match canonical catalog provenance");
        return false;
    }
    MaterialRecord Rec;
    std::string Err;
    if (!LoadMaterialById(CsvPath, Snapshot.MaterialId, Rec, Err))
    {
        SpfTsFail(OutStatus, "MATERIAL_OR_CATALOG_ERROR", Err);
        return false;
    }
    FThermalMaterialRevisionView CurrentRevision;
    MakeThermalMaterialRevision(Rec, CsvPath, CurrentRevision);
    if (Rec.SourceLine != Snapshot.MaterialRevision.CatalogRow ||
        (!Snapshot.MaterialRevision.RevisionId.empty() &&
            Snapshot.MaterialRevision.RevisionId != CurrentRevision.RevisionId))
    {
        SpfTsFail(OutStatus, "STALE_MATERIAL_REVISION",
            "snapshot catalog_row/revision_id does not match current catalog row " +
            std::to_string(Rec.SourceLine));
        return false;
    }
    const float Mass = static_cast<float>(Snapshot.InputMassKg);
    if (!std::isfinite(Mass) || Mass <= 0.f || !std::isfinite(Snapshot.After.TemperatureK) ||
        !std::isfinite(Snapshot.After.SolidFraction) || !std::isfinite(Snapshot.After.InternalEnergyJ))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_STATE", "restored state contains non-finite values");
        return false;
    }
    FMaterialProfile P = BuildProfileFromRecord(Rec);
    P.Temperature_K = Snapshot.After.TemperatureK;
    P.Phase = Snapshot.After.Phase;
    P.SolidFraction = Snapshot.After.SolidFraction;
    P.InternalEnergy_J = Snapshot.After.InternalEnergyJ;
    if (!SpfTsValidateStateFinite(P))
    {
        SpfTsFail(OutStatus, "INVALID_SNAPSHOT_STATE", "restored state failed finite check");
        return false;
    }
    // Verify the restored enthalpy inverts back to the snapshot state under the canonical solver.
    FMaterialProfile Check = BuildProfileFromRecord(Rec);
    Check.Phase = Snapshot.After.Phase;
    float TCheck = 0.f, SFCheck = 0.f;
    EMaterialPhase PhaseCheck = EMaterialPhase::Solid;
    const float HPerKg = Snapshot.After.InternalEnergyJ / std::max(Mass, SpfTsSmall);
    Check.GetStateFromEnthalpy(HPerKg, TCheck, PhaseCheck);
    const FMaterialEnthalpyAnchors A = BuildEnthalpyAnchors(Check);
    const float Lf = A.HMeltEnd - A.HMeltStart;
    if (Lf > SpfTsSmall)
        SFCheck = FMaterialProfile::Clamp((A.HMeltEnd - HPerKg) / Lf, 0.f, 1.f);
    else
        SFCheck = (PhaseCheck == EMaterialPhase::Solid) ? 1.f : 0.f;
    const float TempTol = std::max(0.05f, 1.0e-5f * std::max(std::abs(TCheck), 1.f));
    if (std::abs(TCheck - Snapshot.After.TemperatureK) > TempTol ||
        PhaseCheck != Snapshot.After.Phase ||
        std::abs(SFCheck - Snapshot.After.SolidFraction) > 1.0e-3f)
    {
        SpfTsFail(OutStatus, "SNAPSHOT_STATE_INCONSISTENT",
            "restored state does not match canonical enthalpy inversion");
        return false;
    }
    OutSession.bValid = true;
    OutSession.Record = Rec;
    OutSession.Profile = P;
    OutSession.MassKg = Mass;
    OutSession.Revision = CurrentRevision;
    SpfTsOk(OutStatus);
    return true;
}

bool ReplayThermalSnapshot(const std::string& CsvPath, const FThermalSnapshotView& Snapshot,
    FThermalSnapshotView& OutReplay, FThermalOpStatus& OutStatus)
{
    if (!BuildThermalSnapshot(CsvPath, Snapshot.MaterialId, Snapshot.InputMassKg,
            Snapshot.InputInitialTemperatureK, Snapshot.InputHeatEnergyJ, OutReplay, OutStatus))
        return false;
    if (OutReplay.ChecksumValue != Snapshot.ChecksumValue)
    {
        SpfTsFail(OutStatus, "REPLAY_MISMATCH",
            "replay checksum differs from snapshot checksum: " + OutReplay.ChecksumValue + " vs " + Snapshot.ChecksumValue);
        return false;
    }
    const float TempTol = std::max(1.0e-4f, 1.0e-5f * std::max(std::abs(Snapshot.After.TemperatureK), 1.f));
    if (OutReplay.After.Phase != Snapshot.After.Phase ||
        std::abs(OutReplay.After.TemperatureK - Snapshot.After.TemperatureK) > TempTol ||
        std::abs(OutReplay.After.SolidFraction - Snapshot.After.SolidFraction) > 1.0e-5f ||
        std::abs(OutReplay.After.InternalEnergyJ - Snapshot.After.InternalEnergyJ) >
            1.0e-5f * std::max(1.f, std::abs(Snapshot.After.InternalEnergyJ)))
    {
        SpfTsFail(OutStatus, "REPLAY_MISMATCH", "replayed state differs from snapshot state");
        return false;
    }
    SpfTsOk(OutStatus);
    return true;
}

} // namespace spf
