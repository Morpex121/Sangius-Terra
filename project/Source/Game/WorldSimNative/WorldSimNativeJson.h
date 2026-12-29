// WORLD-SIMULATION-NATIVE-1: canonical JSON value, parser and Python-compatible float text.
// Canonical form: sorted keys, compact separators, ASCII escapes, finite doubles only.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace WorldSimNative
{
    struct FWsJson
    {
        enum class EType : uint8_t { Null, Bool, Int, UInt, Double, String, Array, Object };

        EType Type = EType::Null;
        bool BoolValue = false;
        int64_t IntValue = 0;
        uint64_t UIntValue = 0;
        double DoubleValue = 0.0;
        std::string StringValue;
        std::vector<FWsJson> ArrayValue;
        std::map<std::string, FWsJson> ObjectValue;

        static FWsJson MakeNull();
        static FWsJson MakeBool(bool Value);
        static FWsJson MakeInt(int64_t Value);
        static FWsJson MakeUInt(uint64_t Value);
        static FWsJson MakeDouble(double Value);
        static FWsJson MakeString(const std::string& Value);
        static FWsJson MakeArray();
        static FWsJson MakeObject();

        bool IsNull() const { return Type == EType::Null; }
        bool IsBool() const { return Type == EType::Bool; }
        bool IsInt() const { return Type == EType::Int; }
        bool IsUInt() const { return Type == EType::UInt; }
        bool IsDouble() const { return Type == EType::Double; }
        bool IsNumber() const { return Type == EType::Int || Type == EType::UInt || Type == EType::Double; }
        bool IsString() const { return Type == EType::String; }
        bool IsArray() const { return Type == EType::Array; }
        bool IsObject() const { return Type == EType::Object; }

        double AsDouble() const;
        int64_t AsInt() const;
        const FWsJson* Find(const std::string& Key) const;
        FWsJson* Find(const std::string& Key);
        FWsJson& Set(const std::string& Key, FWsJson Value);
        void Push(FWsJson Value);
    };

    bool WsJsonNormalize(const FWsJson& In, FWsJson& Out, std::string& OutError);
    bool WsCanonicalJson(const FWsJson& In, std::string& OutText, std::string& OutError);
    std::string WsCanonicalJsonOrEmpty(const FWsJson& In);

    bool WsParseJsonStrict(const std::string& Text, FWsJson& OutValue, std::string& OutError);

    // Python repr(float) compatible text for shortest round-trip decimals.
    std::string WsFormatPythonFloat(double Value);

    // Python round(x, digits): round half to even.
    double WsPythonRound(double Value, int Digits);

    // Structural equality for parsed/serialized JSON values (Int and Double are distinct).
    bool WsJsonEqual(const FWsJson& A, const FWsJson& B);
}
