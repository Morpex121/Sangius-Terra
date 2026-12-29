#include "WorldSimNative/WorldSimNativeJson.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <system_error>

namespace WorldSimNative
{
    namespace WsJsonDetail
    {
        const char* const HexDigits = "0123456789abcdef";

        void AppendEscaped(std::string& Out, const std::string& S)
        {
            Out.push_back('"');
            for (size_t i = 0; i < S.size(); ++i)
            {
                const unsigned char C = static_cast<unsigned char>(S[i]);
                switch (C)
                {
                case '"': Out += "\\\""; break;
                case '\\': Out += "\\\\"; break;
                case '\b': Out += "\\b"; break;
                case '\f': Out += "\\f"; break;
                case '\n': Out += "\\n"; break;
                case '\r': Out += "\\r"; break;
                case '\t': Out += "\\t"; break;
                default:
                    if (C < 0x20)
                    {
                        Out += "\\u00";
                        Out.push_back(HexDigits[(C >> 4) & 0xf]);
                        Out.push_back(HexDigits[C & 0xf]);
                    }
                    else if (C < 0x80)
                    {
                        Out.push_back(static_cast<char>(C));
                    }
                    else
                    {
                        uint32_t Cp = 0;
                        size_t Need = 0;
                        if ((C & 0xE0) == 0xC0) { Cp = C & 0x1F; Need = 1; }
                        else if ((C & 0xF0) == 0xE0) { Cp = C & 0x0F; Need = 2; }
                        else if ((C & 0xF8) == 0xF0) { Cp = C & 0x07; Need = 3; }
                        else { Cp = 0xFFFD; Need = 0; }
                        for (size_t k = 1; k <= Need && i + k < S.size(); ++k)
                            Cp = (Cp << 6) | (static_cast<unsigned char>(S[i + k]) & 0x3F);
                        i += Need;
                        auto AppendU = [&Out](uint32_t Unit)
                        {
                            Out += "\\u";
                            for (int sh = 12; sh >= 0; sh -= 4) Out.push_back(HexDigits[(Unit >> sh) & 0xf]);
                        };
                        if (Cp <= 0xFFFF) AppendU(Cp);
                        else
                        {
                            Cp -= 0x10000;
                            AppendU(0xD800 + (Cp >> 10));
                            AppendU(0xDC00 + (Cp & 0x3FF));
                        }
                    }
                    break;
                }
            }
            Out.push_back('"');
        }

        void SerializeInto(const FWsJson& V, std::string& Out)
        {
            switch (V.Type)
            {
            case FWsJson::EType::Null: Out += "null"; break;
            case FWsJson::EType::Bool: Out += V.BoolValue ? "true" : "false"; break;
            case FWsJson::EType::Int: Out += std::to_string(V.IntValue); break;
            case FWsJson::EType::UInt: Out += std::to_string(V.UIntValue); break;
            case FWsJson::EType::Double: Out += WsFormatPythonFloat(V.DoubleValue); break;
            case FWsJson::EType::String: AppendEscaped(Out, V.StringValue); break;
            case FWsJson::EType::Array:
                Out.push_back('[');
                for (size_t i = 0; i < V.ArrayValue.size(); ++i)
                {
                    if (i) Out.push_back(',');
                    SerializeInto(V.ArrayValue[i], Out);
                }
                Out.push_back(']');
                break;
            case FWsJson::EType::Object:
                Out.push_back('{');
                bool bFirst = true;
                for (const auto& Pair : V.ObjectValue)
                {
                    if (!bFirst) Out.push_back(',');
                    bFirst = false;
                    AppendEscaped(Out, Pair.first);
                    Out.push_back(':');
                    SerializeInto(Pair.second, Out);
                }
                Out.push_back('}');
                break;
            }
        }

        struct FParser
        {
            const std::string& Text;
            size_t Pos = 0;
            std::string Error;

            explicit FParser(const std::string& InText) : Text(InText) {}

            void SkipWs()
            {
                while (Pos < Text.size())
                {
                    const char C = Text[Pos];
                    if (C == ' ' || C == '\t' || C == '\n' || C == '\r') ++Pos;
                    else break;
                }
            }

            bool Fail(const char* Msg)
            {
                if (Error.empty()) Error = std::string(Msg) + " at offset " + std::to_string(Pos);
                return false;
            }

            bool ParseValue(FWsJson& Out, int Depth)
            {
                if (Depth > 256) return Fail("nesting too deep");
                SkipWs();
                if (Pos >= Text.size()) return Fail("unexpected end of input");
                const char C = Text[Pos];
                if (C == '{') return ParseObject(Out, Depth);
                if (C == '[') return ParseArray(Out, Depth);
                if (C == '"')
                {
                    Out = FWsJson::MakeString(std::string());
                    return ParseString(Out.StringValue);
                }
                if (C == 't' && Text.compare(Pos, 4, "true") == 0) { Pos += 4; Out = FWsJson::MakeBool(true); return true; }
                if (C == 'f' && Text.compare(Pos, 5, "false") == 0) { Pos += 5; Out = FWsJson::MakeBool(false); return true; }
                if (C == 'n' && Text.compare(Pos, 4, "null") == 0) { Pos += 4; Out = FWsJson::MakeNull(); return true; }
                if (C == '-' || (C >= '0' && C <= '9')) return ParseNumber(Out);
                return Fail("unexpected character");
            }

            bool ParseString(std::string& Out)
            {
                if (Pos >= Text.size() || Text[Pos] != '"') return Fail("expected string");
                ++Pos;
                Out.clear();
                while (Pos < Text.size())
                {
                    const unsigned char C = static_cast<unsigned char>(Text[Pos++]);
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
                            if (Pos + 4 > Text.size()) return Fail("bad unicode escape");
                            uint32_t Unit = 0;
                            for (int i = 0; i < 4; ++i)
                            {
                                const char H = Text[Pos++];
                                Unit <<= 4;
                                if (H >= '0' && H <= '9') Unit |= uint32_t(H - '0');
                                else if (H >= 'a' && H <= 'f') Unit |= uint32_t(H - 'a' + 10);
                                else if (H >= 'A' && H <= 'F') Unit |= uint32_t(H - 'A' + 10);
                                else return Fail("bad hex in escape");
                            }
                            if (Unit <= 0x7F) Out.push_back(static_cast<char>(Unit));
                            else if (Unit <= 0x7FF)
                            {
                                Out.push_back(static_cast<char>(0xC0 | (Unit >> 6)));
                                Out.push_back(static_cast<char>(0x80 | (Unit & 0x3F)));
                            }
                            else
                            {
                                Out.push_back(static_cast<char>(0xE0 | (Unit >> 12)));
                                Out.push_back(static_cast<char>(0x80 | ((Unit >> 6) & 0x3F)));
                                Out.push_back(static_cast<char>(0x80 | (Unit & 0x3F)));
                            }
                            break;
                        }
                        default: return Fail("unknown escape");
                        }
                    }
                    else
                    {
                        if (C < 0x20) return Fail("raw control char in string");
                        Out.push_back(static_cast<char>(C));
                    }
                }
                return Fail("unterminated string");
            }

            bool ParseNumber(FWsJson& Out)
            {
                const size_t Start = Pos;
                if (Text[Pos] == '-') ++Pos;
                if (Pos >= Text.size()) return Fail("bad number");
                if (Text[Pos] == '0') ++Pos;
                else if (Text[Pos] >= '1' && Text[Pos] <= '9')
                {
                    while (Pos < Text.size() && Text[Pos] >= '0' && Text[Pos] <= '9') ++Pos;
                }
                else return Fail("bad number");
                bool bIsDouble = false;
                if (Pos < Text.size() && Text[Pos] == '.')
                {
                    bIsDouble = true; ++Pos;
                    if (Pos >= Text.size() || Text[Pos] < '0' || Text[Pos] > '9') return Fail("bad fraction");
                    while (Pos < Text.size() && Text[Pos] >= '0' && Text[Pos] <= '9') ++Pos;
                }
                if (Pos < Text.size() && (Text[Pos] == 'e' || Text[Pos] == 'E'))
                {
                    bIsDouble = true; ++Pos;
                    if (Pos < Text.size() && (Text[Pos] == '+' || Text[Pos] == '-')) ++Pos;
                    if (Pos >= Text.size() || Text[Pos] < '0' || Text[Pos] > '9') return Fail("bad exponent");
                    while (Pos < Text.size() && Text[Pos] >= '0' && Text[Pos] <= '9') ++Pos;
                }
                const std::string Token = Text.substr(Start, Pos - Start);
                if (!bIsDouble)
                {
                    int64_t I = 0;
                    const auto Res = std::from_chars(Token.data(), Token.data() + Token.size(), I);
                    if (Res.ec == std::errc() && Res.ptr == Token.data() + Token.size())
                    {
                        Out = FWsJson::MakeInt(I);
                        return true;
                    }
                    if (!Token.empty() && Token[0] != '-')
                    {
                        uint64_t U = 0;
                        const auto URes = std::from_chars(Token.data(), Token.data() + Token.size(), U);
                        if (URes.ec == std::errc() && URes.ptr == Token.data() + Token.size())
                        {
                            Out = FWsJson::MakeUInt(U);
                            return true;
                        }
                    }
                }
                char* End = nullptr;
                const double D = std::strtod(Token.c_str(), &End);
                if (!End || End != Token.c_str() + Token.size() || !std::isfinite(D)) return Fail("non finite or bad number");
                Out = FWsJson::MakeDouble(D);
                return true;
            }

            bool ParseArray(FWsJson& Out, int Depth)
            {
                ++Pos;
                Out = FWsJson::MakeArray();
                SkipWs();
                if (Pos < Text.size() && Text[Pos] == ']') { ++Pos; return true; }
                while (true)
                {
                    FWsJson Item;
                    if (!ParseValue(Item, Depth + 1)) return false;
                    Out.ArrayValue.push_back(std::move(Item));
                    SkipWs();
                    if (Pos >= Text.size()) return Fail("unterminated array");
                    if (Text[Pos] == ',') { ++Pos; continue; }
                    if (Text[Pos] == ']') { ++Pos; return true; }
                    return Fail("expected ',' or ']'");
                }
            }

            bool ParseObject(FWsJson& Out, int Depth)
            {
                ++Pos;
                Out = FWsJson::MakeObject();
                SkipWs();
                if (Pos < Text.size() && Text[Pos] == '}') { ++Pos; return true; }
                while (true)
                {
                    SkipWs();
                    std::string Key;
                    if (!ParseString(Key)) return false;
                    SkipWs();
                    if (Pos >= Text.size() || Text[Pos] != ':') return Fail("expected ':'");
                    ++Pos;
                    FWsJson Val;
                    if (!ParseValue(Val, Depth + 1)) return false;
                    if (Out.ObjectValue.count(Key)) return Fail("duplicate object key");
                    Out.ObjectValue.emplace(std::move(Key), std::move(Val));
                    SkipWs();
                    if (Pos >= Text.size()) return Fail("unterminated object");
                    if (Text[Pos] == ',') { ++Pos; continue; }
                    if (Text[Pos] == '}') { ++Pos; return true; }
                    return Fail("expected ',' or '}'");
                }
            }
        };
    }

    FWsJson FWsJson::MakeNull() { return FWsJson(); }
    FWsJson FWsJson::MakeBool(bool Value) { FWsJson J; J.Type = EType::Bool; J.BoolValue = Value; return J; }
    FWsJson FWsJson::MakeInt(int64_t Value) { FWsJson J; J.Type = EType::Int; J.IntValue = Value; return J; }
    FWsJson FWsJson::MakeUInt(uint64_t Value) { FWsJson J; J.Type = EType::UInt; J.UIntValue = Value; return J; }
    FWsJson FWsJson::MakeDouble(double Value) { FWsJson J; J.Type = EType::Double; J.DoubleValue = Value; return J; }
    FWsJson FWsJson::MakeString(const std::string& Value) { FWsJson J; J.Type = EType::String; J.StringValue = Value; return J; }
    FWsJson FWsJson::MakeArray() { FWsJson J; J.Type = EType::Array; return J; }
    FWsJson FWsJson::MakeObject() { FWsJson J; J.Type = EType::Object; return J; }

    double FWsJson::AsDouble() const
    {
        if (Type == EType::Double) return DoubleValue;
        if (Type == EType::Int) return static_cast<double>(IntValue);
        if (Type == EType::UInt) return static_cast<double>(UIntValue);
        return 0.0;
    }

    int64_t FWsJson::AsInt() const
    {
        if (Type == EType::Int) return IntValue;
        if (Type == EType::UInt) return static_cast<int64_t>(UIntValue);
        if (Type == EType::Double) return static_cast<int64_t>(DoubleValue);
        return 0;
    }

    const FWsJson* FWsJson::Find(const std::string& Key) const
    {
        if (Type != EType::Object) return nullptr;
        const auto It = ObjectValue.find(Key);
        return It == ObjectValue.end() ? nullptr : &It->second;
    }

    FWsJson* FWsJson::Find(const std::string& Key)
    {
        if (Type != EType::Object) return nullptr;
        const auto It = ObjectValue.find(Key);
        return It == ObjectValue.end() ? nullptr : &It->second;
    }

    FWsJson& FWsJson::Set(const std::string& Key, FWsJson Value)
    {
        if (Type != EType::Object) { Type = EType::Object; ObjectValue.clear(); }
        ObjectValue[Key] = std::move(Value);
        return *this;
    }

    void FWsJson::Push(FWsJson Value)
    {
        if (Type != EType::Array) { Type = EType::Array; ArrayValue.clear(); }
        ArrayValue.push_back(std::move(Value));
    }

    bool WsJsonNormalize(const FWsJson& In, FWsJson& Out, std::string& OutError)
    {
        OutError.clear();
        switch (In.Type)
        {
        case FWsJson::EType::Null:
        case FWsJson::EType::Bool:
        case FWsJson::EType::Int:
        case FWsJson::EType::UInt:
        case FWsJson::EType::String:
            Out = In;
            return true;
        case FWsJson::EType::Double:
            if (!std::isfinite(In.DoubleValue))
            {
                OutError = "non-finite float not allowed";
                return false;
            }
            Out = In;
            if (In.DoubleValue == 0.0) Out.DoubleValue = 0.0;
            return true;
        case FWsJson::EType::Array:
            Out = FWsJson::MakeArray();
            Out.ArrayValue.reserve(In.ArrayValue.size());
            for (const auto& Item : In.ArrayValue)
            {
                FWsJson Norm;
                if (!WsJsonNormalize(Item, Norm, OutError)) return false;
                Out.ArrayValue.push_back(std::move(Norm));
            }
            return true;
        case FWsJson::EType::Object:
            Out = FWsJson::MakeObject();
            for (const auto& Pair : In.ObjectValue)
            {
                FWsJson Norm;
                if (!WsJsonNormalize(Pair.second, Norm, OutError)) return false;
                Out.ObjectValue.emplace(Pair.first, std::move(Norm));
            }
            return true;
        }
        OutError = "unsupported type";
        return false;
    }

    bool WsCanonicalJson(const FWsJson& In, std::string& OutText, std::string& OutError)
    {
        FWsJson Norm;
        if (!WsJsonNormalize(In, Norm, OutError)) return false;
        OutText.clear();
        WsJsonDetail::SerializeInto(Norm, OutText);
        return true;
    }

    std::string WsCanonicalJsonOrEmpty(const FWsJson& In)
    {
        std::string Text, Err;
        if (!WsCanonicalJson(In, Text, Err)) return std::string();
        return Text;
    }

    bool WsParseJsonStrict(const std::string& Text, FWsJson& OutValue, std::string& OutError)
    {
        WsJsonDetail::FParser Parser(Text);
        FWsJson Value;
        if (!Parser.ParseValue(Value, 0))
        {
            OutError = Parser.Error;
            return false;
        }
        Parser.SkipWs();
        if (Parser.Pos != Text.size())
        {
            OutError = "trailing characters at offset " + std::to_string(Parser.Pos);
            return false;
        }
        OutValue = std::move(Value);
        OutError.clear();
        return true;
    }

    std::string WsFormatPythonFloat(double Value)
    {
        if (!std::isfinite(Value)) return "null";
        if (Value == 0.0) return "0.0";
        const bool bNegative = std::signbit(Value);
        const double Abs = bNegative ? -Value : Value;
        char Buffer[64];
        const auto Res = std::to_chars(Buffer, Buffer + sizeof(Buffer), Abs, std::chars_format::scientific);
        if (Res.ec != std::errc()) return "0.0";
        const std::string Sci(Buffer, Res.ptr);
        const size_t EPos = Sci.find('e');
        if (EPos == std::string::npos) return Sci;
        std::string Mant = Sci.substr(0, EPos);
        const int Exp = std::atoi(Sci.c_str() + EPos + 1);
        std::string Digits;
        for (char C : Mant) if (C >= '0' && C <= '9') Digits.push_back(C);
        while (Digits.size() > 1 && Digits.back() == '0') Digits.pop_back();
        std::string Out;
        if (bNegative) Out.push_back('-');
        if (Exp < -4 || Exp >= 16)
        {
            Out.push_back(Digits[0]);
            if (Digits.size() > 1)
            {
                Out.push_back('.');
                Out += Digits.substr(1);
            }
            Out.push_back('e');
            Out.push_back(Exp < 0 ? '-' : '+');
            int AbsExp = Exp < 0 ? -Exp : Exp;
            if (AbsExp < 10) Out.push_back('0');
            Out += std::to_string(AbsExp);
        }
        else if (Exp >= 0)
        {
            const size_t IntDigits = static_cast<size_t>(Exp) + 1;
            if (Digits.size() <= IntDigits)
            {
                Out += Digits;
                Out.append(IntDigits - Digits.size(), '0');
                Out += ".0";
            }
            else
            {
                Out += Digits.substr(0, IntDigits);
                Out.push_back('.');
                Out += Digits.substr(IntDigits);
            }
        }
        else
        {
            Out += "0.";
            Out.append(static_cast<size_t>(-Exp - 1), '0');
            Out += Digits;
        }
        return Out;
    }

    double WsPythonRound(double Value, int Digits)
    {
        if (!std::isfinite(Value)) return Value;
        double Scale = 1.0;
        for (int i = 0; i < Digits; ++i) Scale *= 10.0;
        if (Value == 0.0) return 0.0;
        const double R = std::nearbyint(Value * Scale) / Scale;
        return R == 0.0 ? 0.0 : R;
    }

    bool WsJsonEqual(const FWsJson& A, const FWsJson& B)
    {
        if (A.Type != B.Type) return false;
        switch (A.Type)
        {
        case FWsJson::EType::Null: return true;
        case FWsJson::EType::Bool: return A.BoolValue == B.BoolValue;
        case FWsJson::EType::Int: return A.IntValue == B.IntValue;
        case FWsJson::EType::UInt: return A.UIntValue == B.UIntValue;
        case FWsJson::EType::Double: return A.DoubleValue == B.DoubleValue;
        case FWsJson::EType::String: return A.StringValue == B.StringValue;
        case FWsJson::EType::Array:
            if (A.ArrayValue.size() != B.ArrayValue.size()) return false;
            for (size_t i = 0; i < A.ArrayValue.size(); ++i)
                if (!WsJsonEqual(A.ArrayValue[i], B.ArrayValue[i])) return false;
            return true;
        case FWsJson::EType::Object:
            if (A.ObjectValue.size() != B.ObjectValue.size()) return false;
            for (const auto& Pair : A.ObjectValue)
            {
                const auto It = B.ObjectValue.find(Pair.first);
                if (It == B.ObjectValue.end() || !WsJsonEqual(Pair.second, It->second)) return false;
            }
            return true;
        }
        return false;
    }
}
