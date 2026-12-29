// SPF-MATTER-SEPARATION-CORE-PORT-1 JSON-lines driver for native core / parity / benchmarks.
// No UE/Game/SAR access; does not mutate files; one request JSON object per stdin line.
#include "spf/MatterSeparation.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

namespace
{
struct JValue
{
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type T = Type::Null;
    bool B = false;
    double N = 0.0;
    std::string S;
    std::vector<JValue> A;
    std::map<std::string, JValue> O;

    bool Has(const std::string& K) const { return T == Type::Object && O.find(K) != O.end(); }
    const JValue& At(const std::string& K) const
    {
        auto It = O.find(K);
        if (It == O.end()) throw std::runtime_error("missing key " + K);
        return It->second;
    }
    double Num(const std::string& K, double Default = 0.0) const
    {
        if (!Has(K)) return Default;
        const auto& V = At(K);
        if (V.T != Type::Number) throw std::runtime_error("numeric field expected: " + K);
        return V.N;
    }
    std::string Str(const std::string& K, const std::string& Default = "") const
    {
        if (!Has(K)) return Default;
        const auto& V = At(K);
        if (V.T != Type::String) throw std::runtime_error("string field expected: " + K);
        return V.S;
    }
};

class JParser
{
public:
    explicit JParser(const std::string& In) : S(In) {}
    bool Parse(JValue& Out)
    {
        try
        {
            Skip();
            Out = ParseValue();
            Skip();
            if (Pos != S.size()) return false;
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

private:
    const std::string& S;
    size_t Pos = 0;
    void Skip() { while (Pos < S.size() && (S[Pos] == ' ' || S[Pos] == '\t' || S[Pos] == '\r' || S[Pos] == '\n')) ++Pos; }
    char Peek() { if (Pos >= S.size()) throw std::runtime_error("eof"); return S[Pos]; }
    void Expect(char C) { if (Peek() != C) throw std::runtime_error("expected char"); ++Pos; }
    JValue ParseValue()
    {
        Skip();
        char C = Peek();
        if (C == '{') return ParseObject();
        if (C == '[') return ParseArray();
        if (C == '"') { JValue V; V.T = JValue::Type::String; V.S = ParseString(); return V; }
        if (C == 't') { ExpectWord("true"); JValue V; V.T = JValue::Type::Bool; V.B = true; return V; }
        if (C == 'f') { ExpectWord("false"); JValue V; V.T = JValue::Type::Bool; V.B = false; return V; }
        if (C == 'n') { ExpectWord("null"); return JValue{}; }
        if (C == '-' || (C >= '0' && C <= '9')) return ParseNumber();
        throw std::runtime_error("bad value");
    }
    void ExpectWord(const char* W)
    {
        for (const char* P = W; *P; ++P) Expect(*P);
    }
    std::string ParseString()
    {
        Expect('"');
        std::string O;
        while (true)
        {
            if (Pos >= S.size()) throw std::runtime_error("eof str");
            char C = S[Pos++];
            if (C == '"') break;
            if (C == '\\')
            {
                if (Pos >= S.size()) throw std::runtime_error("eof esc");
                char E = S[Pos++];
                switch (E)
                {
                case '"': O.push_back('"'); break;
                case '\\': O.push_back('\\'); break;
                case '/': O.push_back('/'); break;
                case 'b': O.push_back('\b'); break;
                case 'f': O.push_back('\f'); break;
                case 'n': O.push_back('\n'); break;
                case 'r': O.push_back('\r'); break;
                case 't': O.push_back('\t'); break;
                case 'u':
                {
                    if (Pos + 4 > S.size()) throw std::runtime_error("bad unicode");
                    unsigned Code = std::stoul(S.substr(Pos, 4), nullptr, 16);
                    Pos += 4;
                    if (Code < 0x80) O.push_back(static_cast<char>(Code));
                    else if (Code < 0x800)
                    {
                        O.push_back(static_cast<char>(0xC0 | (Code >> 6)));
                        O.push_back(static_cast<char>(0x80 | (Code & 0x3F)));
                    }
                    else
                    {
                        O.push_back(static_cast<char>(0xE0 | (Code >> 12)));
                        O.push_back(static_cast<char>(0x80 | ((Code >> 6) & 0x3F)));
                        O.push_back(static_cast<char>(0x80 | (Code & 0x3F)));
                    }
                    break;
                }
                default: throw std::runtime_error("bad escape");
                }
            }
            else O.push_back(C);
        }
        return O;
    }
    JValue ParseNumber()
    {
        size_t Start = Pos;
        if (S[Pos] == '-') ++Pos;
        while (Pos < S.size() && ((S[Pos] >= '0' && S[Pos] <= '9') || S[Pos] == '.' || S[Pos] == 'e' || S[Pos] == 'E' || S[Pos] == '+' || S[Pos] == '-')) ++Pos;
        std::string Tok = S.substr(Start, Pos - Start);
        char* End = nullptr;
        double V = std::strtod(Tok.c_str(), &End);
        if (!End || *End != '\0' || !std::isfinite(V)) throw std::runtime_error("bad number");
        JValue Out;
        Out.T = JValue::Type::Number;
        Out.N = V;
        return Out;
    }
    JValue ParseArray()
    {
        Expect('[');
        JValue V;
        V.T = JValue::Type::Array;
        Skip();
        if (Peek() == ']') { ++Pos; return V; }
        while (true)
        {
            V.A.push_back(ParseValue());
            Skip();
            char C = Peek();
            if (C == ',') { ++Pos; continue; }
            Expect(']');
            break;
        }
        return V;
    }
    JValue ParseObject()
    {
        Expect('{');
        JValue V;
        V.T = JValue::Type::Object;
        Skip();
        if (Peek() == '}') { ++Pos; return V; }
        while (true)
        {
            Skip();
            if (Peek() != '"') throw std::runtime_error("key expected");
            std::string K = ParseString();
            Skip();
            Expect(':');
            V.O[K] = ParseValue();
            Skip();
            char C = Peek();
            if (C == ',') { ++Pos; continue; }
            Expect('}');
            break;
        }
        return V;
    }
};

spf::Vec3 ParseVec(const JValue& V)
{
    if (V.T != JValue::Type::Array || V.A.size() != 3) throw std::runtime_error("vec3 expected");
    for (const auto& A : V.A) if (A.T != JValue::Type::Number) throw std::runtime_error("vec number expected");
    return spf::Vec3{V.A[0].N, V.A[1].N, V.A[2].N};
}

spf::Mesh ParseMesh(const JValue& V)
{
    if (!V.Has("vertices_m") || !V.Has("faces")) throw std::runtime_error("mesh fields missing");
    spf::Mesh M;
    for (const auto& P : V.At("vertices_m").A)
    {
        spf::Vec3 Q = ParseVec(P);
        if (!std::isfinite(Q.X) || !std::isfinite(Q.Y) || !std::isfinite(Q.Z))
            throw std::runtime_error("nonfinite coordinate");
        M.Vertices.push_back(Q);
    }
    for (const auto& F : V.At("faces").A)
    {
        if (F.T != JValue::Type::Array || F.A.size() != 3) throw std::runtime_error("face expected");
        std::array<int, 3> T;
        for (int I = 0; I < 3; ++I)
        {
            if (F.A[I].T != JValue::Type::Number) throw std::runtime_error("face index");
            double D = F.A[I].N;
            if (std::floor(D) != D) throw std::runtime_error("face integer");
            T[I] = static_cast<int>(D);
        }
        M.Faces.push_back(T);
    }
    return M;
}

spf::MaterialState ParseMaterialState(const JValue& V)
{
    spf::MaterialState S;
    S.MaterialId = V.Str("material_id");
    S.Phase = V.Str("phase");
    S.DensityKgM3 = V.Num("density_kg_m3", NAN);
    S.TemperatureK = V.Num("temperature_K", NAN);
    S.SpecificInternalEnergyJPerKg = V.Num("specific_internal_energy_J_per_kg", NAN);
    if (V.Has("specific_charge_C_per_kg") && V.At("specific_charge_C_per_kg").T != JValue::Type::Null)
    {
        S.bHasSpecificCharge = true;
        S.SpecificChargeCPerKg = V.At("specific_charge_C_per_kg").N;
    }
    return S;
}

spf::Snapshot ParseSnapshot(const JValue& V)
{
    spf::Snapshot S;
    S.BodyId = V.Has("body_id") ? V.Str("body_id") : "";
    S.SnapshotId = V.Has("snapshot_id") ? V.Str("snapshot_id") : "";
    if (V.Has("origin_m")) S.Origin = ParseVec(V.At("origin_m"));
    S.Geometry = ParseMesh(V.At("geometry"));
    S.bHasLinearVelocity = V.Has("linear_velocity_m_s");
    S.bHasAngularVelocity = V.Has("angular_velocity_rad_s");
    if (S.bHasLinearVelocity) S.LinearVelocity = ParseVec(V.At("linear_velocity_m_s"));
    if (S.bHasAngularVelocity) S.AngularVelocity = ParseVec(V.At("angular_velocity_rad_s"));
    if (V.Has("local_state_complete") && V.At("local_state_complete").T == JValue::Type::Bool)
        S.bLocalStateComplete = V.At("local_state_complete").B;
    if (V.Has("deformation") && V.At("deformation").T == JValue::Type::String) S.Deformation = V.Str("deformation");
    if (V.Has("motion_model") && V.At("motion_model").T == JValue::Type::String) S.MotionModel = V.Str("motion_model");
    if (V.Has("lineage") && V.At("lineage").T == JValue::Type::Array)
    {
        for (const auto& LE : V.At("lineage").A)
        {
            spf::LineageEntry E;
            if (LE.Has("body_id")) E.BodyId = LE.Str("body_id");
            if (LE.Has("parent_body_id")) E.ParentBodyId = LE.Str("parent_body_id");
            if (LE.Has("parent_snapshot_id")) E.ParentSnapshotId = LE.Str("parent_snapshot_id");
            if (LE.Has("operation_id")) E.OperationId = LE.Str("operation_id");
            if (LE.Has("side")) E.Side = LE.Str("side");
            if (LE.Has("component_index")) E.ComponentIndex = static_cast<int>(LE.Num("component_index", 0));
            if (LE.Has("proposal_id")) E.ProposalId = LE.Str("proposal_id");
            S.Lineage.push_back(E);
        }
    }
    const JValue& St = V.At("state");
    S.State.bHasHomogeneousField = St.Has("homogeneous");
    S.State.bHasRegionsField = St.Has("regions");
    if (S.State.bHasHomogeneousField)
    {
        S.State.bHomogeneous = true;
        S.State.Homogeneous = ParseMaterialState(St.At("homogeneous"));
    }
    if (S.State.bHasRegionsField && St.At("regions").T == JValue::Type::Array)
    {
        S.State.bHomogeneous = false;
        for (const auto& R : St.At("regions").A)
        {
            spf::Region Reg;
            Reg.Id = R.Str("id");
            Reg.Geometry = ParseMesh(R.At("geometry"));
            Reg.State = ParseMaterialState(R.At("state"));
            S.State.Regions.push_back(Reg);
        }
    }
    return S;
}

spf::PlaneOperation ParseOperation(const JValue& V)
{
    spf::PlaneOperation Op;
    Op.OperationId = V.Str("operation_id");
    const JValue& PL = V.At("plane");
    Op.Point = ParseVec(PL.At("point_m"));
    Op.Normal = ParseVec(PL.At("normal"));
    if (V.Has("kerf_m") && V.At("kerf_m").T == JValue::Type::Number)
    {
        Op.bHasKerf = true;
        Op.KerfM = V.At("kerf_m").N;
    }
    return Op;
}

std::unordered_set<std::string> DefaultKnownMaterials()
{
    std::unordered_set<std::string> Out;
    const std::string Paths[] = {"Data/Materials/materials.csv", "../Data/Materials/materials.csv"};
    for (const std::string& P : Paths)
    {
        std::ifstream F(P);
        if (!F) continue;
        std::string Line;
        bool bHeader = true;
        while (std::getline(F, Line))
        {
            if (bHeader) { bHeader = false; continue; }
            size_t Comma = Line.find(',');
            if (Comma != std::string::npos && Comma > 0) Out.insert(Line.substr(0, Comma));
        }
        if (!Out.empty()) break;
    }
    if (Out.empty()) { Out.insert("Water"); Out.insert("Copper"); }
    return Out;
}

std::string JStr(const std::string& S)
{
    std::string O = "\"";
    for (unsigned char C : S)
    {
        switch (C)
        {
        case '"': O += "\\\""; break;
        case '\\': O += "\\\\"; break;
        case '\n': O += "\\n"; break;
        case '\r': O += "\\r"; break;
        case '\t': O += "\\t"; break;
        default: O.push_back(static_cast<char>(C));
        }
    }
    O += "\"";
    return O;
}

std::string JNum(double V)
{
    if (!std::isfinite(V)) return "null";
    char Buf[64];
    auto Res = std::to_chars(Buf, Buf + sizeof(Buf), V, std::chars_format::general, 17);
    return std::string(Buf, Res.ptr);
}

double Percentile(const std::vector<double>& Sorted, double P)
{
    if (Sorted.empty()) return 0.0;
    size_t Idx = static_cast<size_t>(std::ceil(P * Sorted.size())) - 1;
    if (Idx >= Sorted.size()) Idx = Sorted.size() - 1;
    return Sorted[Idx];
}

long long PeakWorkingSetBytes()
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS Pcm;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &Pcm, sizeof(Pcm)))
        return static_cast<long long>(Pcm.PeakWorkingSetSize);
#endif
    return -1;
}

void EmitError(const std::string& CaseId, const std::string& Code, const std::string& Message)
{
    std::cout << "{\"case_id\":" << JStr(CaseId) << ",\"status\":\"DRIVER_ERROR\",\"error_code\":" << JStr(Code)
              << ",\"error\":" << JStr(Message) << "}\n";
}
} // namespace

int main()
{
    std::ios::sync_with_stdio(false);
    std::string Line;
    while (std::getline(std::cin, Line))
    {
        if (Line.empty()) continue;
        JValue Root;
        JParser Parser(Line);
        if (!Parser.Parse(Root) || Root.T != JValue::Type::Object)
        {
            EmitError("", "INVALID_DRIVER_JSON", "request must be a JSON object");
            continue;
        }
        std::string CaseId = Root.Has("case_id") ? Root.Str("case_id") : "";
        std::string Mode = Root.Has("mode") ? Root.Str("mode") : "cut";
        try
        {
            std::unordered_set<std::string> Known = DefaultKnownMaterials();
            if (Root.Has("known_materials") && Root.At("known_materials").T == JValue::Type::Array)
            {
                Known.clear();
                for (const auto& V : Root.At("known_materials").A) if (V.T == JValue::Type::String) Known.insert(V.S);
            }
            if (Mode == "cut" || Mode == "ledger")
            {
                spf::Snapshot Snap = ParseSnapshot(Root.At("snapshot"));
                spf::PlaneOperation Op = ParseOperation(Root.At("operation"));
                spf::CutResult Result;
                if (Mode == "cut")
                {
                    spf::ComputeCut(Snap, Op, Known, Result);
                    std::cout << spf::SerializeCutResultJson(Result, CaseId) << "\n";
                }
                else
                {
                    int Repeats = Root.Has("repeats") ? static_cast<int>(Root.Num("repeats", 1.0)) : 1;
                    spf::ReferenceLedger Ledger;
                    std::vector<bool> ReplayFlags;
                    std::string ProposalId;
                    std::string Status;
                    for (int I = 0; I < Repeats; ++I)
                    {
                        spf::CutResult R;
                        spf::ComputeCut(Snap, Op, Known, R);
                        Status = R.Status;
                        ProposalId = R.ProposalId;
                        auto CR = Ledger.Commit(R);
                        ReplayFlags.push_back(CR.bIdempotentReplay);
                    }
                    std::cout << "{\"case_id\":" << JStr(CaseId) << ",\"status\":" << JStr(Status)
                              << ",\"proposal_id\":" << JStr(ProposalId)
                              << ",\"entry_count\":" << Ledger.EntryCount() << ",\"replay_flags\":[";
                    for (size_t I = 0; I < ReplayFlags.size(); ++I)
                    {
                        if (I) std::cout << ",";
                        std::cout << (ReplayFlags[I] ? "true" : "false");
                    }
                    std::cout << "]}\n";
                }
            }
            else if (Mode == "bench")
            {
                if (!Root.Has("cases") || Root.At("cases").T != JValue::Type::Array)
                {
                    EmitError(CaseId, "BENCH_CASES_REQUIRED", "cases array required");
                    continue;
                }
                int Warmup = Root.Has("warmup") ? static_cast<int>(Root.Num("warmup", 5.0)) : 5;
                int Repeats = Root.Has("repeats") ? static_cast<int>(Root.Num("repeats", 30.0)) : 30;
                std::cout << "{\"case_id\":" << JStr(CaseId) << ",\"mode\":\"bench\",\"warmup\":" << Warmup
                          << ",\"repeats\":" << Repeats << ",\"results\":[";
                for (size_t Ci = 0; Ci < Root.At("cases").A.size(); ++Ci)
                {
                    const auto& C = Root.At("cases").A[Ci];
                    std::string Fixture = C.Has("fixture") ? C.Str("fixture") : ("case_" + std::to_string(Ci));
                    spf::Snapshot Snap = ParseSnapshot(C.At("snapshot"));
                    spf::PlaneOperation Op = ParseOperation(C.At("operation"));
                    bool bHasSecond = C.Has("second_operation");
                    spf::PlaneOperation Op2;
                    if (bHasSecond) Op2 = ParseOperation(C.At("second_operation"));
                    auto RunWorkload = [&](const spf::Snapshot& InSnap, const spf::PlaneOperation& InOp, spf::CutResult& R1, spf::CutResult& R2)
                    {
                        spf::ComputeCut(InSnap, InOp, Known, R1);
                        if (!bHasSecond) return;
                        if (R1.Status != "PARTITION_OK" || R1.Parts.empty()) { R2 = spf::CutResult{}; return; }
                        // Sequential fixture uses homogeneous parent state; derive child snapshot in-frame from child A result.
                        const spf::PieceResult& CA = R1.Parts[0];
                        spf::Snapshot Child;
                        Child.BodyId = CA.ChildId;
                        Child.SnapshotId = "bench_child_snap";
                        Child.Origin = InSnap.Origin;
                        Child.Geometry = CA.Geometry;
                        Child.State = InSnap.State;
                        Child.LinearVelocity = CA.LinearVelocity;
                        Child.AngularVelocity = CA.AngularVelocity;
                        Child.Lineage = CA.Lineage;
                        spf::ComputeCut(Child, Op2, Known, R2);
                    };
                    spf::CutResult Probe1, Probe2;
                    RunWorkload(Snap, Op, Probe1, Probe2);
                    bool bExpectedOk = Probe1.Status == "PARTITION_OK" && (!bHasSecond || Probe2.Status == "PARTITION_OK");
                    for (int W = 0; W < Warmup; ++W)
                    {
                        spf::CutResult R1, R2;
                        RunWorkload(Snap, Op, R1, R2);
                    }
                    std::vector<double> RawMs;
                    RawMs.reserve(Repeats);
                    bool bCorrect = true;
                    for (int I = 0; I < Repeats; ++I)
                    {
                        spf::CutResult R1, R2;
                        auto T0 = std::chrono::steady_clock::now();
                        RunWorkload(Snap, Op, R1, R2);
                        auto T1 = std::chrono::steady_clock::now();
                        double Ms = std::chrono::duration<double, std::milli>(T1 - T0).count();
                        RawMs.push_back(Ms);
                        bool ok = (R1.Status == "PARTITION_OK") == true && R1.Validation.bPass &&
                            (!bHasSecond || (R2.Status == "PARTITION_OK" && R2.Validation.bPass));
                        if (!bExpectedOk || !ok) bCorrect = false;
                    }
                    std::vector<double> Sorted = RawMs;
                    std::sort(Sorted.begin(), Sorted.end());
                    if (Ci) std::cout << ",";
                    long long Peak = PeakWorkingSetBytes();
                    std::cout << "{\"fixture\":" << JStr(Fixture) << ",\"operation_count\":" << Repeats
                              << ",\"warmup\":" << Warmup << ",\"repeats\":" << Repeats
                              << ",\"correct\":" << (bCorrect ? "true" : "false")
                              << ",\"raw_core_ms\":[";
                    for (size_t I = 0; I < RawMs.size(); ++I) { if (I) std::cout << ","; std::cout << JNum(RawMs[I]); }
                    std::cout << "],\"median_ms\":" << JNum(Percentile(Sorted, 0.5))
                              << ",\"p95_ms\":" << JNum(Percentile(Sorted, 0.95))
                              << ",\"peak_working_set_bytes\":";
                    if (Peak >= 0) std::cout << Peak; else std::cout << "null";
                    std::cout << "}";
                }
                std::cout << "]}\n";
            }
            else
            {
                EmitError(CaseId, "UNKNOWN_MODE", Mode);
            }
        }
        catch (const std::exception& E)
        {
            EmitError(CaseId, "DRIVER_EXCEPTION", E.what());
        }
    }
    return 0;
}
