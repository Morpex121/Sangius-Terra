// Minimal JSON value/parser/serializer for the standalone SAR C++17 Core.
// Standard library only. Used by the canonical SPF-SAR-2.0 wire adapter boundary.
#pragma once

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace sar {

class JsonValue {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    JsonValue() : type_(Type::Null) {}
    JsonValue(std::nullptr_t) : type_(Type::Null) {}
    JsonValue(bool b) : type_(Type::Bool), b_(b) {}
    JsonValue(double n) : type_(Type::Number), n_(n) {}
    JsonValue(int n) : type_(Type::Number), n_(static_cast<double>(n)) {}
    JsonValue(long long n) : type_(Type::Number), n_(static_cast<double>(n)) {}
    JsonValue(const char* s) : type_(Type::String), s_(s) {}
    JsonValue(const std::string& s) : type_(Type::String), s_(s) {}

    static JsonValue Array() {
        JsonValue v;
        v.type_ = Type::Array;
        return v;
    }
    static JsonValue Object() {
        JsonValue v;
        v.type_ = Type::Object;
        return v;
    }

    Type type() const { return type_; }
    bool IsNull() const { return type_ == Type::Null; }
    bool IsBool() const { return type_ == Type::Bool; }
    bool IsNumber() const { return type_ == Type::Number; }
    bool IsString() const { return type_ == Type::String; }
    bool IsArray() const { return type_ == Type::Array; }
    bool IsObject() const { return type_ == Type::Object; }

    bool AsBool(bool def = false) const { return IsBool() ? b_ : def; }
    double AsNumber(double def = 0.0) const { return IsNumber() ? n_ : def; }
    int AsInt(int def = 0) const { return IsNumber() ? static_cast<int>(n_) : def; }
    const std::string& AsString() const { return s_; }
    const std::vector<JsonValue>& AsArray() const { return arr_; }
    std::vector<JsonValue>& AsArrayMutable() { return arr_; }
    const std::map<std::string, JsonValue>& AsObject() const { return obj_; }
    std::map<std::string, JsonValue>& AsObjectMutable() { return obj_; }

    bool Has(const std::string& key) const {
        return type_ == Type::Object && obj_.find(key) != obj_.end();
    }
    const JsonValue& Get(const std::string& key) const {
        static const JsonValue kNull;
        if (type_ != Type::Object) { return kNull; }
        auto it = obj_.find(key);
        return it == obj_.end() ? kNull : it->second;
    }
    JsonValue& Set(const std::string& key, const JsonValue& value) {
        if (type_ != Type::Object) { type_ = Type::Object; obj_.clear(); }
        obj_[key] = value;
        return *this;
    }
    void Push(const JsonValue& value) {
        if (type_ != Type::Array) { type_ = Type::Array; arr_.clear(); }
        arr_.push_back(value);
    }
    std::string Dump() const {
        std::ostringstream os;
        DumpTo(os);
        return os.str();
    }

    static JsonValue Parse(const std::string& text) {
        Parser p(text);
        JsonValue v = p.ParseValue();
        p.SkipWs();
        if (!p.AtEnd()) { throw std::runtime_error("JSON trailing data"); }
        return v;
    }

private:
    static void AppendEscaped(std::ostringstream& os, const std::string& s) {
        os << '"';
        for (unsigned char c : s) {
            switch (c) {
                case '"': os << "\\\""; break;
                case '\\': os << "\\\\"; break;
                case '\n': os << "\\n"; break;
                case '\r': os << "\\r"; break;
                case '\t': os << "\\t"; break;
                case '\b': os << "\\b"; break;
                case '\f': os << "\\f"; break;
                default:
                    if (c < 0x20) {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<int>(c));
                        os << buf;
                    } else {
                        os << static_cast<char>(c);
                    }
            }
        }
        os << '"';
    }
    void DumpTo(std::ostringstream& os) const {
        switch (type_) {
            case Type::Null: os << "null"; break;
            case Type::Bool: os << (b_ ? "true" : "false"); break;
            case Type::Number:
                if (!std::isfinite(n_)) { os << "null"; }
                else {
                    std::ostringstream ns;
                    ns.precision(15);
                    ns << n_;
                    os << ns.str();
                }
                break;
            case Type::String: AppendEscaped(os, s_); break;
            case Type::Array:
                os << '[';
                for (size_t i = 0; i < arr_.size(); ++i) {
                    if (i) { os << ','; }
                    arr_[i].DumpTo(os);
                }
                os << ']';
                break;
            case Type::Object: {
                os << '{';
                bool first = true;
                for (const auto& kv : obj_) {
                    if (!first) { os << ','; }
                    first = false;
                    AppendEscaped(os, kv.first);
                    os << ':';
                    kv.second.DumpTo(os);
                }
                os << '}';
                break;
            }
        }
    }

    class Parser {
    public:
        explicit Parser(const std::string& s) : s_(s) {}
        bool AtEnd() const { return i_ >= s_.size(); }
        void SkipWs() {
            while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\n' || s_[i_] == '\r' || s_[i_] == '\t')) {
                ++i_;
            }
        }
        JsonValue ParseValue() {
            SkipWs();
            if (AtEnd()) { throw std::runtime_error("JSON unexpected end"); }
            char c = s_[i_];
            if (c == '{') { return ParseObject(); }
            if (c == '[') { return ParseArray(); }
            if (c == '"') { return JsonValue(ParseString()); }
            if (c == 't') { Expect("true"); return JsonValue(true); }
            if (c == 'f') { Expect("false"); return JsonValue(false); }
            if (c == 'n') { Expect("null"); return JsonValue(nullptr); }
            if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) { return JsonValue(ParseNumber()); }
            throw std::runtime_error("JSON invalid value");
        }

    private:
        void Expect(const char* lit) {
            const std::string t(lit);
            if (s_.compare(i_, t.size(), t) != 0) { throw std::runtime_error("JSON invalid literal"); }
            i_ += t.size();
        }
        JsonValue ParseObject() {
            ++i_;
            JsonValue v = JsonValue::Object();
            SkipWs();
            if (i_ < s_.size() && s_[i_] == '}') { ++i_; return v; }
            while (true) {
                SkipWs();
                if (AtEnd() || s_[i_] != '"') { throw std::runtime_error("JSON expected object key"); }
                std::string key = ParseString();
                SkipWs();
                if (AtEnd() || s_[i_] != ':') { throw std::runtime_error("JSON expected ':'"); }
                ++i_;
                v.Set(key, ParseValue());
                SkipWs();
                if (AtEnd()) { throw std::runtime_error("JSON unterminated object"); }
                if (s_[i_] == ',') { ++i_; continue; }
                if (s_[i_] == '}') { ++i_; break; }
                throw std::runtime_error("JSON expected ',' or '}'");
            }
            return v;
        }
        JsonValue ParseArray() {
            ++i_;
            JsonValue v = JsonValue::Array();
            SkipWs();
            if (i_ < s_.size() && s_[i_] == ']') { ++i_; return v; }
            while (true) {
                v.Push(ParseValue());
                SkipWs();
                if (AtEnd()) { throw std::runtime_error("JSON unterminated array"); }
                if (s_[i_] == ',') { ++i_; continue; }
                if (s_[i_] == ']') { ++i_; break; }
                throw std::runtime_error("JSON expected ',' or ']'");
            }
            return v;
        }
        static void AppendUtf8(std::string& out, uint32_t cp) {
            if (cp <= 0x7F) { out.push_back(static_cast<char>(cp)); }
            else if (cp <= 0x7FF) {
                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else if (cp <= 0xFFFF) {
                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        }
        uint32_t ParseHex4() {
            if (i_ + 4 > s_.size()) { throw std::runtime_error("JSON bad unicode escape"); }
            uint32_t v = 0;
            for (int k = 0; k < 4; ++k) {
                char c = s_[i_++];
                v <<= 4;
                if (c >= '0' && c <= '9') { v |= static_cast<uint32_t>(c - '0'); }
                else if (c >= 'a' && c <= 'f') { v |= static_cast<uint32_t>(10 + c - 'a'); }
                else if (c >= 'A' && c <= 'F') { v |= static_cast<uint32_t>(10 + c - 'A'); }
                else { throw std::runtime_error("JSON bad unicode hex"); }
            }
            return v;
        }
        std::string ParseString() {
            ++i_; // opening quote
            std::string out;
            while (i_ < s_.size()) {
                char c = s_[i_++];
                if (c == '"') { return out; }
                if (c == '\\') {
                    if (AtEnd()) { throw std::runtime_error("JSON bad escape"); }
                    char e = s_[i_++];
                    switch (e) {
                        case '"': out.push_back('"'); break;
                        case '\\': out.push_back('\\'); break;
                        case '/': out.push_back('/'); break;
                        case 'b': out.push_back('\b'); break;
                        case 'f': out.push_back('\f'); break;
                        case 'n': out.push_back('\n'); break;
                        case 'r': out.push_back('\r'); break;
                        case 't': out.push_back('\t'); break;
                        case 'u': {
                            uint32_t cp = ParseHex4();
                            if (cp >= 0xD800 && cp <= 0xDBFF && i_ + 1 < s_.size() &&
                                s_[i_] == '\\' && s_[i_ + 1] == 'u') {
                                i_ += 2;
                                uint32_t lo = ParseHex4();
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            }
                            AppendUtf8(out, cp);
                            break;
                        }
                        default: throw std::runtime_error("JSON unknown escape");
                    }
                } else {
                    out.push_back(c);
                }
            }
            throw std::runtime_error("JSON unterminated string");
        }
        double ParseNumber() {
            size_t start = i_;
            if (s_[i_] == '-') { ++i_; }
            while (i_ < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[i_])) ||
                                      s_[i_] == '.' || s_[i_] == 'e' || s_[i_] == 'E' ||
                                      s_[i_] == '+' || s_[i_] == '-')) {
                ++i_;
            }
            const std::string num = s_.substr(start, i_ - start);
            char* end = nullptr;
            double v = std::strtod(num.c_str(), &end);
            if (!end || *end != '\0') { throw std::runtime_error("JSON bad number"); }
            return v;
        }

        const std::string& s_;
        size_t i_ = 0;
    };

    Type type_ = Type::Null;
    bool b_ = false;
    double n_ = 0.0;
    std::string s_;
    std::vector<JsonValue> arr_;
    std::map<std::string, JsonValue> obj_;
};

} // namespace sar
