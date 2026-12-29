#include "spf/PropertyFunctions.h"
#include "spf/MaterialCsv.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace spf
{
namespace
{
struct JValue
{
    enum class EType { Null, Bool, Number, String, Array, Object };
    EType Type = EType::Null;
    bool BoolValue = false;
    double NumberValue = 0.0;
    std::string StringValue;
    std::vector<JValue> ArrayValue;
    std::map<std::string, JValue> ObjectValue;

    const JValue* Get(const std::string& Key) const
    {
        if (Type != EType::Object) return nullptr;
        auto It = ObjectValue.find(Key);
        return It == ObjectValue.end() ? nullptr : &It->second;
    }
};

class JsonParser
{
public:
    explicit JsonParser(const std::string& InText) : Text(InText) {}

    bool Parse(JValue& Out, std::string& OutError)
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

    bool Fail(const std::string& Message) { if (Error.empty()) Error = Message; return false; }

    bool ParseValue(JValue& Out)
    {
        SkipWs();
        if (Pos >= Text.size()) return Fail("unexpected end of JSON");
        const char C = Text[Pos];
        if (C == '{') return ParseObject(Out);
        if (C == '[') return ParseArray(Out);
        if (C == '"') { Out.Type = JValue::EType::String; return ParseString(Out.StringValue); }
        if (C == 't' && Text.compare(Pos, 4, "true") == 0) { Pos += 4; Out.Type = JValue::EType::Bool; Out.BoolValue = true; return true; }
        if (C == 'f' && Text.compare(Pos, 5, "false") == 0) { Pos += 5; Out.Type = JValue::EType::Bool; Out.BoolValue = false; return true; }
        if (C == 'n' && Text.compare(Pos, 4, "null") == 0) { Pos += 4; Out.Type = JValue::EType::Null; return true; }
        if (C == '-' || (C >= '0' && C <= '9')) return ParseNumber(Out);
        return Fail("unexpected JSON token");
    }

    bool ParseObject(JValue& Out)
    {
        Out.Type = JValue::EType::Object;
        ++Pos;
        SkipWs();
        if (Pos < Text.size() && Text[Pos] == '}') { ++Pos; return true; }
        while (true)
        {
            SkipWs();
            if (Pos >= Text.size() || Text[Pos] != '"') return Fail("expected object key string");
            std::string Key;
            if (!ParseString(Key)) return false;
            SkipWs();
            if (Pos >= Text.size() || Text[Pos] != ':') return Fail("expected ':' after object key");
            ++Pos;
            JValue Value;
            if (!ParseValue(Value)) return false;
            Out.ObjectValue[Key] = std::move(Value);
            SkipWs();
            if (Pos >= Text.size()) return Fail("unterminated object");
            if (Text[Pos] == ',') { ++Pos; continue; }
            if (Text[Pos] == '}') { ++Pos; return true; }
            return Fail("expected ',' or '}' in object");
        }
    }

    bool ParseArray(JValue& Out)
    {
        Out.Type = JValue::EType::Array;
        ++Pos;
        SkipWs();
        if (Pos < Text.size() && Text[Pos] == ']') { ++Pos; return true; }
        while (true)
        {
            JValue Value;
            if (!ParseValue(Value)) return false;
            Out.ArrayValue.push_back(std::move(Value));
            SkipWs();
            if (Pos >= Text.size()) return Fail("unterminated array");
            if (Text[Pos] == ',') { ++Pos; continue; }
            if (Text[Pos] == ']') { ++Pos; return true; }
            return Fail("expected ',' or ']' in array");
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
                    else { Out.push_back('?'); }
                    break;
                }
                default: return Fail("unknown escape character");
                }
            }
            else
            {
                Out.push_back(C);
            }
        }
        return Fail("unterminated string");
    }

    bool ParseNumber(JValue& Out)
    {
        const char* Start = Text.c_str() + Pos;
        char* End = nullptr;
        errno = 0;
        const double Value = std::strtod(Start, &End);
        if (End == Start || errno == ERANGE || !std::isfinite(Value)) return Fail("invalid JSON number");
        Pos += static_cast<size_t>(End - Start);
        Out.Type = JValue::EType::Number;
        Out.NumberValue = Value;
        return true;
    }
};

bool ParseStrictDouble(const std::string& Text, double& Out)
{
    if (Text.empty()) return false;
    errno = 0;
    char* End = nullptr;
    const double Value = std::strtod(Text.c_str(), &End);
    if (End == Text.c_str() || *End != '\0' || errno == ERANGE || !std::isfinite(Value)) return false;
    Out = Value;
    return true;
}

bool ReadNumber(const JValue& V, double& Out)
{
    if (V.Type != JValue::EType::Number || !std::isfinite(V.NumberValue)) return false;
    Out = V.NumberValue;
    return true;
}

bool ReadString(const JValue& V, std::string& Out)
{
    if (V.Type != JValue::EType::String) return false;
    Out = V.StringValue;
    return true;
}

std::string Trim(const std::string& S)
{
    size_t A = 0;
    while (A < S.size() && std::isspace(static_cast<unsigned char>(S[A]))) ++A;
    size_t B = S.size();
    while (B > A && std::isspace(static_cast<unsigned char>(S[B - 1]))) --B;
    return S.substr(A, B - A);
}

struct Segment
{
    double Min = 0.0;
    double Max = 0.0;
    double Value = 0.0;
};

struct FunctionDef
{
    std::string Id;
    std::string MaterialId;
    std::string Property;
    std::string Kind;
    std::string Unit;
    std::string InterpolationPolicy;
    std::string ExtrapolationPolicy;
    std::string Uncertainty;
    std::string ProvenanceSource;
    std::string Field;
    std::string XVariable;
    bool bMissingIfZero = true;
    bool bHasConstant = false;
    double Constant = 0.0;
    std::vector<std::pair<double, double>> Knots;
    std::vector<Segment> Segments;
    std::map<std::string, double> PhaseValues;
    std::map<std::string, double> ComponentValues;
    std::string Weighting;
    double Undamaged = 0.0;
    double Damaged = 0.0;
};

void FillMetadata(const FunctionDef& Def, FPropertyResult& Out)
{
    Out.FunctionId = Def.Id;
    Out.Property = Def.Property;
    Out.Kind = Def.Kind;
    Out.Unit = Def.Unit;
    Out.InterpolationPolicy = Def.InterpolationPolicy;
    Out.ExtrapolationPolicy = Def.ExtrapolationPolicy;
    Out.Weighting = Def.Weighting;
    Out.Uncertainty = Def.Uncertainty;
    Out.ProvenanceSource = Def.ProvenanceSource;
}

FPropertyResult MakeStatus(const std::string& Status, const std::string& Code, const std::string& Message)
{
    FPropertyResult R;
    R.Status = Status;
    R.ErrorCode = Code;
    R.ErrorMessage = Message;
    R.bHasValue = false;
    return R;
}

bool GetStateNumber(const std::map<std::string, std::string>& State, const std::string& Key,
    double& Out, FPropertyResult& Result)
{
    auto It = State.find(Key);
    if (It == State.end())
    {
        Result.Status = "MISSING_STATE_VARIABLE";
        Result.ErrorCode = "MISSING_STATE_VARIABLE";
        Result.ErrorMessage = "state variable required: " + Key;
        Result.bHasValue = false;
        return false;
    }
    if (!ParseStrictDouble(Trim(It->second), Out))
    {
        Result.Status = "INVALID_STATE";
        Result.ErrorCode = "INVALID_STATE_VARIABLE";
        Result.ErrorMessage = "state variable is not a finite number: " + Key;
        Result.bHasValue = false;
        return false;
    }
    return true;
}

bool LoadFunctionDef(const JValue& J, FunctionDef& Def, std::string& Err)
{
    auto RequireString = [&](const char* Key, std::string& Out) -> bool
    {
        const JValue* V = J.Get(Key);
        if (!V || !ReadString(*V, Out) || Out.empty())
        {
            Err = std::string("function missing non-empty string: ") + Key;
            return false;
        }
        return true;
    };
    if (J.Type != JValue::EType::Object) { Err = "function entry must be object"; return false; }
    if (!RequireString("id", Def.Id) || !RequireString("material_id", Def.MaterialId) ||
        !RequireString("property", Def.Property) || !RequireString("kind", Def.Kind) ||
        !RequireString("unit", Def.Unit) || !RequireString("interpolation_policy", Def.InterpolationPolicy) ||
        !RequireString("extrapolation_policy", Def.ExtrapolationPolicy) || !RequireString("uncertainty", Def.Uncertainty))
    {
        return false;
    }
    const JValue* Prov = J.Get("provenance");
    if (!Prov || Prov->Type != JValue::EType::Object)
    {
        Err = "function " + Def.Id + " missing provenance object";
        return false;
    }
    if (!RequireString("provenance", Def.ProvenanceSource))
    {
        // provenance is an object; read its source field explicitly.
        const JValue* Src = Prov->Get("source");
        if (!Src || !ReadString(*Src, Def.ProvenanceSource) || Def.ProvenanceSource.empty())
        {
            Err = "function " + Def.Id + " provenance missing source";
            return false;
        }
    }
    if (Def.ExtrapolationPolicy != "refuse" && Def.ExtrapolationPolicy != "clamp")
    {
        Err = "function " + Def.Id + " unsupported extrapolation_policy: " + Def.ExtrapolationPolicy;
        return false;
    }
    static const std::unordered_set<std::string> KnownKinds = {
        "constant_catalog", "constant", "tabulated", "temperature_dependent",
        "piecewise", "phase_dependent", "composition_dependent", "damage_dependent"
    };
    if (!KnownKinds.count(Def.Kind))
    {
        Err = "function " + Def.Id + " unknown kind: " + Def.Kind;
        return false;
    }
    if (const JValue* Req = J.Get("required_state_variables"))
    {
        if (Req->Type != JValue::EType::Array) { Err = "function " + Def.Id + " required_state_variables must be array"; return false; }
        for (const JValue& X : Req->ArrayValue)
        {
            std::string S;
            if (!ReadString(X, S)) { Err = "function " + Def.Id + " required_state_variables entries must be strings"; return false; }
        }
    }
    if (Def.Kind == "constant_catalog")
    {
        if (!RequireString("field", Def.Field)) return false;
        if (const JValue* Z = J.Get("missing_if_zero"))
        {
            if (Z->Type != JValue::EType::Bool) { Err = "missing_if_zero must be boolean"; return false; }
            Def.bMissingIfZero = Z->BoolValue;
        }
    }
    else if (Def.Kind == "constant")
    {
        const JValue* V = J.Get("value");
        if (!V || !ReadNumber(*V, Def.Constant)) { Err = "constant function missing numeric value"; return false; }
        Def.bHasConstant = true;
    }
    else if (Def.Kind == "tabulated" || Def.Kind == "temperature_dependent")
    {
        if (Def.Kind == "temperature_dependent")
        {
            Def.XVariable = "temperature_K";
            if (const JValue* X = J.Get("x_variable"))
            {
                if (!ReadString(*X, Def.XVariable)) { Err = "x_variable must be string"; return false; }
            }
        }
        else if (!RequireString("x_variable", Def.XVariable)) return false;
        if (Def.Kind == "temperature_dependent" && Def.XVariable != "temperature_K")
        {
            Err = "temperature_dependent x_variable must be temperature_K";
            return false;
        }
        if (Def.InterpolationPolicy != "linear")
        {
            Err = "function " + Def.Id + " only linear interpolation is implemented";
            return false;
        }
        const JValue* Knots = J.Get("knots");
        if (!Knots || Knots->Type != JValue::EType::Array || Knots->ArrayValue.size() < 2)
        {
            Err = "function " + Def.Id + " requires at least two knots";
            return false;
        }
        for (const JValue& K : Knots->ArrayValue)
        {
            double X = 0.0, Y = 0.0;
            if (K.Type == JValue::EType::Array && K.ArrayValue.size() == 2 &&
                ReadNumber(K.ArrayValue[0], X) && ReadNumber(K.ArrayValue[1], Y))
            {
            }
            else if (K.Type == JValue::EType::Object)
            {
                const JValue* KX = K.Get("x");
                const JValue* KY = K.Get("y");
                if (!KX || !KY || !ReadNumber(*KX, X) || !ReadNumber(*KY, Y))
                {
                    Err = "function " + Def.Id + " malformed knot";
                    return false;
                }
            }
            else
            {
                Err = "function " + Def.Id + " malformed knot";
                return false;
            }
            if (!Def.Knots.empty() && X <= Def.Knots.back().first)
            {
                Err = "function " + Def.Id + " knots must have strictly increasing x";
                return false;
            }
            Def.Knots.push_back({X, Y});
        }
    }
    else if (Def.Kind == "piecewise")
    {
        if (!RequireString("x_variable", Def.XVariable)) return false;
        if (Def.InterpolationPolicy != "piecewise_constant")
        {
            Err = "function " + Def.Id + " piecewise requires interpolation_policy piecewise_constant";
            return false;
        }
        const JValue* Segs = J.Get("segments");
        if (!Segs || Segs->Type != JValue::EType::Array || Segs->ArrayValue.empty())
        {
            Err = "function " + Def.Id + " requires segments";
            return false;
        }
        for (const JValue& S : Segs->ArrayValue)
        {
            if (S.Type != JValue::EType::Object) { Err = "piecewise segment must be object"; return false; }
            const JValue* A = S.Get("min");
            const JValue* B = S.Get("max");
            const JValue* V = S.Get("value");
            Segment Seg;
            if (!A || !B || !V || !ReadNumber(*A, Seg.Min) || !ReadNumber(*B, Seg.Max) || !ReadNumber(*V, Seg.Value) ||
                !(Seg.Min < Seg.Max))
            {
                Err = "function " + Def.Id + " malformed segment";
                return false;
            }
            if (!Def.Segments.empty() && Seg.Min < Def.Segments.back().Max - 1.0e-12)
            {
                Err = "function " + Def.Id + " segments overlap or are unsorted";
                return false;
            }
            if (!Def.Segments.empty() && Seg.Min < Def.Segments.back().Min)
            {
                Err = "function " + Def.Id + " segments unsorted";
                return false;
            }
            Def.Segments.push_back(Seg);
        }
    }
    else if (Def.Kind == "phase_dependent")
    {
        const JValue* Vals = J.Get("values_by_phase");
        if (!Vals || Vals->Type != JValue::EType::Object || Vals->ObjectValue.empty())
        {
            Err = "function " + Def.Id + " requires values_by_phase";
            return false;
        }
        for (const auto& KV : Vals->ObjectValue)
        {
            double V = 0.0;
            if (!ReadNumber(KV.second, V)) { Err = "phase value must be finite number: " + KV.first; return false; }
            Def.PhaseValues[KV.first] = V;
        }
    }
    else if (Def.Kind == "composition_dependent")
    {
        if (!RequireString("weighting", Def.Weighting)) return false;
        if (Def.Weighting != "mass" && Def.Weighting != "volume")
        {
            Err = "composition weighting must be mass or volume";
            return false;
        }
        const JValue* Vals = J.Get("component_values");
        if (!Vals || Vals->Type != JValue::EType::Object || Vals->ObjectValue.empty())
        {
            Err = "function " + Def.Id + " requires component_values";
            return false;
        }
        for (const auto& KV : Vals->ObjectValue)
        {
            double V = 0.0;
            if (!ReadNumber(KV.second, V)) { Err = "component value must be finite number: " + KV.first; return false; }
            Def.ComponentValues[KV.first] = V;
        }
    }
    else if (Def.Kind == "damage_dependent")
    {
        const JValue* U = J.Get("undamaged_value");
        const JValue* D = J.Get("damaged_value");
        if (!U || !D || !ReadNumber(*U, Def.Undamaged) || !ReadNumber(*D, Def.Damaged))
        {
            Err = "damage_dependent requires numeric undamaged_value and damaged_value";
            return false;
        }
    }
    return true;
}

} // namespace

struct PropertyExtension::Impl
{
    bool bLoaded = false;
    std::string SchemaVersion;
    std::string ExtensionVersion;
    std::vector<FunctionDef> Functions;
    std::map<std::string, size_t> ById;

    const FunctionDef* Find(const std::string& Id) const
    {
        auto It = ById.find(Id);
        return It == ById.end() ? nullptr : &Functions[It->second];
    }
};

PropertyExtension::PropertyExtension() : Impl_(std::make_unique<Impl>()) {}
PropertyExtension::~PropertyExtension() = default;
PropertyExtension::PropertyExtension(PropertyExtension&&) noexcept = default;
PropertyExtension& PropertyExtension::operator=(PropertyExtension&&) noexcept = default;

bool PropertyExtension::Load(const std::string& Path, std::string& OutError)
{
    std::ifstream In(Path, std::ios::binary);
    if (!In) { OutError = "cannot open property functions file: " + Path; return false; }
    std::ostringstream Buffer;
    Buffer << In.rdbuf();
    const std::string JsonText = Buffer.str();
    JValue Root;
    std::string ParseError;
    JsonParser Parser(JsonText);
    if (!Parser.Parse(Root, ParseError)) { OutError = ParseError; return false; }
    if (Root.Type != JValue::EType::Object) { OutError = "property functions root must be object"; return false; }
    const JValue* Schema = Root.Get("schema_version");
    std::string SchemaVersion;
    if (!Schema || !ReadString(*Schema, SchemaVersion)) { OutError = "property functions missing schema_version"; return false; }
    if (SchemaVersion != "1.0")
    {
        OutError = "unsupported property functions schema_version: " + SchemaVersion;
        return false;
    }
    const JValue* ExtVer = Root.Get("extension_version");
    std::string ExtensionVersion;
    if (!ExtVer || !ReadString(*ExtVer, ExtensionVersion) || ExtensionVersion.empty())
    {
        OutError = "property functions missing extension_version";
        return false;
    }
    const JValue* Functions = Root.Get("functions");
    if (!Functions || Functions->Type != JValue::EType::Array)
    {
        OutError = "property functions missing functions array";
        return false;
    }
    Impl NewImpl;
    NewImpl.bLoaded = true;
    NewImpl.SchemaVersion = SchemaVersion;
    NewImpl.ExtensionVersion = ExtensionVersion;
    std::unordered_set<std::string> Seen;
    for (const JValue& J : Functions->ArrayValue)
    {
        FunctionDef Def;
        std::string Err;
        if (!LoadFunctionDef(J, Def, Err)) { OutError = Err; return false; }
        if (!Seen.insert(Def.Id).second) { OutError = "duplicate property function id: " + Def.Id; return false; }
        NewImpl.ById[Def.Id] = NewImpl.Functions.size();
        NewImpl.Functions.push_back(std::move(Def));
    }
    Impl_ = std::make_unique<Impl>(std::move(NewImpl));
    return true;
}

bool PropertyExtension::IsLoaded() const { return Impl_ && Impl_->bLoaded; }
const std::string& PropertyExtension::SchemaVersion() const { return Impl_->SchemaVersion; }
const std::string& PropertyExtension::ExtensionVersion() const { return Impl_->ExtensionVersion; }
bool PropertyExtension::HasFunction(const std::string& FunctionId) const { return Impl_ && Impl_->Find(FunctionId) != nullptr; }

std::vector<std::string> PropertyExtension::FunctionIds() const
{
    std::vector<std::string> Out;
    if (!Impl_) return Out;
    for (const FunctionDef& F : Impl_->Functions) Out.push_back(F.Id);
    return Out;
}

bool PropertyExtension::EvaluateImplicitConstant(const std::string& CatalogCsv, const std::string& MaterialId,
    const std::string& Property, const std::string& Unit,
    const std::map<std::string, std::string>& State,
    FPropertyResult& Out, std::string& OutError) const
{
    (void)State;
    MaterialRecord Rec;
    std::string LoadErr;
    if (!LoadMaterialById(CatalogCsv, MaterialId, Rec, LoadErr))
    {
        OutError = LoadErr;
        return false;
    }
    Out = FPropertyResult{};
    Out.FunctionId = "catalog." + Rec.Id + "." + Property;
    Out.MaterialId = Rec.Id;
    Out.Property = Property;
    Out.Kind = "constant_catalog";
    Out.Unit = Unit.empty() ? "catalog_source_unit" : Unit;
    Out.InterpolationPolicy = "none";
    Out.ExtrapolationPolicy = "refuse";
    Out.Uncertainty = "NOT_PROVIDED_BY_SOURCE";
    Out.ProvenanceSource = "Data/Materials/materials.csv";
    Out.SchemaVersion = "1.0";
    Out.ExtensionVersion = "implicit_catalog_constant_v1";
    auto It = Rec.Raw.find(Property);
    if (It == Rec.Raw.end())
    {
        Out.Status = "DATA_MISSING";
        Out.ErrorCode = "CATALOG_FIELD_NOT_PRESENT";
        Out.ErrorMessage = "catalog field not present: " + Property;
        return true;
    }
    std::string Text = Trim(It->second);
    if (Text.empty())
    {
        Out.Status = "DATA_MISSING";
        Out.ErrorCode = "CATALOG_FIELD_EMPTY";
        Out.ErrorMessage = "catalog field is empty: " + Property;
        return true;
    }
    double Value = 0.0;
    if (!ParseStrictDouble(Text, Value))
    {
        Out.Status = "DATA_MISSING";
        Out.ErrorCode = "CATALOG_FIELD_NOT_NUMERIC";
        Out.ErrorMessage = "catalog field is not numeric: " + Property;
        return true;
    }
    if (Value == 0.0 && (Property == "t_boil" || Property == "t_melt" || Property == "kth" || Property == "density"))
    {
        Out.Status = "DATA_MISSING";
        Out.ErrorCode = "CATALOG_FIELD_ZERO_MISSING";
        Out.ErrorMessage = "catalog field is zero/missing by schema convention: " + Property;
        return true;
    }
    Out.Status = "OK";
    Out.bHasValue = true;
    Out.Value = Value;
    return true;
}

bool PropertyExtension::Evaluate(const std::string& CatalogCsv, const FPropertyRequest& Request,
    FPropertyResult& Out, std::string& OutError) const
{
    if (!IsLoaded()) { OutError = "property extension not loaded"; return false; }
    const FunctionDef* Def = Impl_->Find(Request.FunctionId);
    if (!Def) { OutError = "PROPERTY_FUNCTION_NOT_FOUND: " + Request.FunctionId; return false; }
    if (!Request.MaterialId.empty() && Def->MaterialId != Request.MaterialId)
    {
        OutError = "property function " + Def->Id + " is bound to material " + Def->MaterialId +
            ", not " + Request.MaterialId;
        return false;
    }
    MaterialRecord Rec;
    std::string LoadErr;
    if (!LoadMaterialById(CatalogCsv, Def->MaterialId, Rec, LoadErr))
    {
        OutError = LoadErr;
        return false;
    }
    Out = FPropertyResult{};
    FillMetadata(*Def, Out);
    Out.MaterialId = Rec.Id;
    Out.SchemaVersion = Impl_->SchemaVersion;
    Out.ExtensionVersion = Impl_->ExtensionVersion;

    auto FailStatus = [&](const std::string& Status, const std::string& Code, const std::string& Message) -> bool
    {
        Out.Status = Status;
        Out.ErrorCode = Code;
        Out.ErrorMessage = Message;
        Out.bHasValue = false;
        return true;
    };

    if (Def->Kind == "constant_catalog")
    {
        auto It = Rec.Raw.find(Def->Field);
        if (It == Rec.Raw.end()) return FailStatus("DATA_MISSING", "CATALOG_FIELD_NOT_PRESENT", "catalog field not present: " + Def->Field);
        const std::string Text = Trim(It->second);
        if (Text.empty()) return FailStatus("DATA_MISSING", "CATALOG_FIELD_EMPTY", "catalog field is empty: " + Def->Field);
        double Value = 0.0;
        if (!ParseStrictDouble(Text, Value)) return FailStatus("DATA_MISSING", "CATALOG_FIELD_NOT_NUMERIC", "catalog field is not numeric: " + Def->Field);
        if (Def->bMissingIfZero && Value == 0.0) return FailStatus("DATA_MISSING", "CATALOG_FIELD_ZERO_MISSING", "catalog field is zero/missing by policy: " + Def->Field);
        Out.Status = "OK";
        Out.bHasValue = true;
        Out.Value = Value;
        return true;
    }
    if (Def->Kind == "constant")
    {
        Out.Status = "OK";
        Out.bHasValue = true;
        Out.Value = Def->Constant;
        return true;
    }
    if (Def->Kind == "phase_dependent")
    {
        auto It = Request.State.find("phase");
        if (It == Request.State.end() || Trim(It->second).empty())
            return FailStatus("MISSING_STATE_VARIABLE", "MISSING_STATE_VARIABLE", "state variable required: phase");
        const std::string Phase = Trim(It->second);
        auto Pv = Def->PhaseValues.find(Phase);
        if (Pv == Def->PhaseValues.end())
        {
            Out.bOutOfRange = true;
            return FailStatus("OUT_OF_RANGE", "PHASE_NOT_DEFINED", "phase has no value in property function: " + Phase);
        }
        Out.Status = "OK";
        Out.bHasValue = true;
        Out.Value = Pv->second;
        return true;
    }
    if (Def->Kind == "damage_dependent")
    {
        double Damage = 0.0;
        if (!GetStateNumber(Request.State, "damage", Damage, Out)) return true;
        if (Damage < 0.0 || Damage > 1.0)
        {
            Out.bOutOfRange = true;
            return FailStatus("OUT_OF_RANGE", "DAMAGE_OUT_OF_RANGE", "damage must be within [0,1]");
        }
        Out.Status = "OK";
        Out.bHasValue = true;
        Out.Value = Def->Undamaged + (Def->Damaged - Def->Undamaged) * Damage;
        return true;
    }
    if (Def->Kind == "composition_dependent")
    {
        double Sum = 0.0;
        double Weighted = 0.0;
        for (const auto& KV : Def->ComponentValues)
        {
            const std::string Key = "comp_" + KV.first;
            double Weight = 0.0;
            if (!GetStateNumber(Request.State, Key, Weight, Out)) return true;
            if (Weight < 0.0)
                return FailStatus("INVALID_STATE", "NEGATIVE_COMPOSITION_WEIGHT", "negative composition weight: " + Key);
            Sum += Weight;
            Weighted += Weight * KV.second;
        }
        if (std::abs(Sum - 1.0) > 1.0e-6)
            return FailStatus("INVALID_STATE", "COMPOSITION_WEIGHTS_NOT_NORMALIZED", "composition weights must sum to 1 within 1e-6");
        Out.Status = "OK";
        Out.bHasValue = true;
        Out.Value = Weighted;
        return true;
    }
    if (Def->Kind == "tabulated" || Def->Kind == "temperature_dependent")
    {
        double X = 0.0;
        if (!GetStateNumber(Request.State, Def->XVariable, X, Out)) return true;
        const double MinX = Def->Knots.front().first;
        const double MaxX = Def->Knots.back().first;
        if (X < MinX || X > MaxX)
        {
            if (Def->ExtrapolationPolicy == "clamp")
            {
                X = std::max(MinX, std::min(MaxX, X));
                Out.bClamped = true;
                Out.bOutOfRange = true;
                Out.Warnings.push_back("CLAMPED_OUT_OF_RANGE");
            }
            else
            {
                Out.bOutOfRange = true;
                return FailStatus("OUT_OF_RANGE", "INPUT_OUT_OF_RANGE",
                    "state variable outside valid knot range: " + Def->XVariable);
            }
        }
        double Value = 0.0;
        if (X <= MinX) Value = Def->Knots.front().second;
        else if (X >= MaxX) Value = Def->Knots.back().second;
        else
        {
            for (size_t I = 0; I + 1 < Def->Knots.size(); ++I)
            {
                const auto& A = Def->Knots[I];
                const auto& B = Def->Knots[I + 1];
                if (X >= A.first && X <= B.first)
                {
                    const double T = (X - A.first) / (B.first - A.first);
                    Value = A.second + (B.second - A.second) * T;
                    break;
                }
            }
        }
        Out.Status = "OK";
        Out.bHasValue = true;
        Out.Value = Value;
        return true;
    }
    if (Def->Kind == "piecewise")
    {
        double X = 0.0;
        if (!GetStateNumber(Request.State, Def->XVariable, X, Out)) return true;
        const double MinX = Def->Segments.front().Min;
        const double MaxX = Def->Segments.back().Max;
        if (X < MinX || X > MaxX)
        {
            if (Def->ExtrapolationPolicy == "clamp")
            {
                X = std::max(MinX, std::min(MaxX, X));
                Out.bClamped = true;
                Out.bOutOfRange = true;
                Out.Warnings.push_back("CLAMPED_OUT_OF_RANGE");
            }
            else
            {
                Out.bOutOfRange = true;
                return FailStatus("OUT_OF_RANGE", "INPUT_OUT_OF_RANGE",
                    "state variable outside valid piecewise range: " + Def->XVariable);
            }
        }
        for (size_t I = 0; I < Def->Segments.size(); ++I)
        {
            const Segment& S = Def->Segments[I];
            const bool bLast = I + 1 == Def->Segments.size();
            if (X >= S.Min && (X < S.Max || (bLast && X <= S.Max)))
            {
                Out.Status = "OK";
                Out.bHasValue = true;
                Out.Value = S.Value;
                return true;
            }
        }
        Out.bOutOfRange = true;
        return FailStatus("OUT_OF_RANGE", "PIECEWISE_GAP", "piecewise segments do not cover input value");
    }
    OutError = "unreachable property evaluation kind";
    return false;
}

} // namespace spf
