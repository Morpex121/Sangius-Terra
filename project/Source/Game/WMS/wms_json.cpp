#include "wms_json.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>

namespace wms {

JValue JValue::MakeNull() { JValue v; v.type = Type::Null; return v; }
JValue JValue::MakeBool(bool b) { JValue v; v.type = Type::Bool; v.boolean = b; return v; }
JValue JValue::MakeInt(int64_t i) { JValue v; v.type = Type::Number; v.number_is_int = true; v.number_int = i; return v; }
JValue JValue::MakeDouble(double d) { JValue v; v.type = Type::Number; v.number_is_int = false; v.number_double = d; return v; }
JValue JValue::MakeString(const std::string& s) { JValue v; v.type = Type::String; v.str = s; return v; }
JValue JValue::MakeArray() { JValue v; v.type = Type::Array; return v; }
JValue JValue::MakeObject() { JValue v; v.type = Type::Object; return v; }

const JValue* JValue::Find(const std::string& key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& kv : obj) if (kv.first == key) return &kv.second;
    return nullptr;
}
JValue* JValue::FindMut(const std::string& key) {
    if (type != Type::Object) return nullptr;
    for (auto& kv : obj) if (kv.first == key) return &kv.second;
    return nullptr;
}
void JValue::Set(const std::string& key, JValue value) {
    if (type != Type::Object) { type = Type::Object; obj.clear(); }
    for (auto& kv : obj) if (kv.first == key) { kv.second = std::move(value); return; }
    obj.emplace_back(key, std::move(value));
}

bool IsValidUtf8(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) { ++i; continue; }
        int n = 0;
        uint32_t cp = 0;
        if ((c & 0xE0) == 0xC0) { n = 2; cp = c & 0x1F; if (cp < 2) return false; }
        else if ((c & 0xF0) == 0xE0) { n = 3; cp = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { n = 4; cp = c & 0x07; }
        else return false;
        if (i + static_cast<size_t>(n) > s.size()) return false;
        for (int k = 1; k < n; ++k) {
            unsigned char cc = static_cast<unsigned char>(s[i + static_cast<size_t>(k)]);
            if ((cc & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (n == 3 && cp < 0x800) return false;
        if (n == 4 && cp < 0x10000) return false;
        if (cp > 0x10FFFF) return false;
        if (cp >= 0xD800 && cp <= 0xDFFF) return false; // raw surrogate encodings invalid
        i += static_cast<size_t>(n);
    }
    return true;
}

static void AppendUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) out.push_back(static_cast<char>(cp));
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

namespace {
class Parser {
public:
    Parser(const std::string& in, const ParseOptions& o) : s(in), opts(o) {}
    bool Parse(JValue& out, std::string& err_code, std::string& err_detail_val) {
        if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF &&
            static_cast<unsigned char>(s[1]) == 0xBB && static_cast<unsigned char>(s[2]) == 0xBF) {
            return Fail("INVALID_UTF8", "UTF-8 BOM is not allowed", err_code, err_detail_val);
        }
        if (!IsValidUtf8(s)) return Fail("INVALID_UTF8", "input is not valid UTF-8", err_code, err_detail_val);
        SkipWs();
        if (!ParseValue(out, 0, err_code, err_detail_val)) return false;
        SkipWs();
        if (pos != s.size()) return Fail("JSON_SYNTAX_ERROR", "trailing data after JSON root", err_code, err_detail_val);
        return true;
    }
private:
    const std::string& s;
    ParseOptions opts;
    size_t pos = 0;
    size_t node_count = 0;
    size_t total_string_bytes = 0;
    std::string detail;

    bool Fail(const char* code, const std::string& d, std::string& out_code, std::string& out_detail) {
        out_code = code;
        out_detail = d + " at byte " + std::to_string(pos);
        return false;
    }
    void SkipWs() {
        while (pos < s.size()) {
            char c = s[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos; else break;
        }
    }
    bool ParseValue(JValue& out, int depth, std::string& ec, std::string& ed) {
        if (node_count >= opts.max_nodes)
            return Fail("RESOURCE_LIMIT", "parsed node limit exceeded", ec, ed);
        ++node_count;
        if (pos >= s.size()) return Fail("JSON_SYNTAX_ERROR", "unexpected end of input", ec, ed);
        char c = s[pos];
        if (c == 'n') return Literal("null", out, JValue::MakeNull(), ec, ed);
        if (c == 't') return Literal("true", out, JValue::MakeBool(true), ec, ed);
        if (c == 'f') return Literal("false", out, JValue::MakeBool(false), ec, ed);
        if (c == '"') { out.type = JValue::Type::String; return ParseString(out.str, ec, ed); }
        if (c == '[') return ParseArray(out, depth, ec, ed);
        if (c == '{') return ParseObject(out, depth, ec, ed);
        if (c == '-' || (c >= '0' && c <= '9')) return ParseNumber(out, ec, ed);
        return Fail("JSON_SYNTAX_ERROR", std::string("unexpected character '") + c + "'", ec, ed);
    }
    bool Literal(const char* lit, JValue& out, JValue val, std::string& ec, std::string& ed) {
        size_t n = std::strlen(lit);
        if (s.compare(pos, n, lit) != 0) return Fail("JSON_SYNTAX_ERROR", "invalid literal", ec, ed);
        pos += n; out = std::move(val); return true;
    }
    static int HexVal(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }
    bool ParseHex4(uint32_t& out, std::string& ec, std::string& ed) {
        if (pos + 4 > s.size()) return Fail("JSON_SYNTAX_ERROR", "truncated unicode escape", ec, ed);
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            int h = HexVal(s[pos++]);
            if (h < 0) return Fail("JSON_SYNTAX_ERROR", "invalid unicode escape hex", ec, ed);
            v = (v << 4) | static_cast<uint32_t>(h);
        }
        out = v; return true;
    }
    bool ParseString(std::string& out, std::string& ec, std::string& ed) {
        if (s[pos] != '"') return Fail("JSON_SYNTAX_ERROR", "expected string", ec, ed);
        ++pos; out.clear();
        auto check_add = [&](size_t add) -> bool {
            if (out.size() + add > opts.max_single_string_bytes ||
                total_string_bytes + add > opts.max_total_string_bytes)
                return Fail("RESOURCE_LIMIT", "decoded string storage limit exceeded", ec, ed);
            return true;
        };
        while (pos < s.size()) {
            unsigned char c = static_cast<unsigned char>(s[pos++]);
            if (c == '"') return true;
            if (c < 0x20) return Fail("JSON_SYNTAX_ERROR", "unescaped control character in string", ec, ed);
            if (c != '\\') {
                if (!check_add(1)) return false;
                out.push_back(static_cast<char>(c));
                ++total_string_bytes;
                continue;
            }
            if (pos >= s.size()) return Fail("JSON_SYNTAX_ERROR", "unterminated escape", ec, ed);
            char e = s[pos++];
            switch (e) {
                case '"': case '\\': case '/': case 'b': case 'f': case 'n': case 'r': case 't': {
                    if (!check_add(1)) return false;
                    char ch = e == '"' ? '"' : e == '\\' ? '\\' : e == '/' ? '/' : e == 'b' ? '\b' :
                              e == 'f' ? '\f' : e == 'n' ? '\n' : e == 'r' ? '\r' : '\t';
                    out.push_back(ch);
                    ++total_string_bytes;
                    break;
                }
                case 'u': {
                    uint32_t cp = 0;
                    if (!ParseHex4(cp, ec, ed)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (pos + 2 > s.size() || s[pos] != '\\' || s[pos + 1] != 'u')
                            return Fail("LONE_SURROGATE", "high surrogate without low surrogate", ec, ed);
                        pos += 2;
                        uint32_t lo = 0;
                        if (!ParseHex4(lo, ec, ed)) return false;
                        if (lo < 0xDC00 || lo > 0xDFFF)
                            return Fail("LONE_SURROGATE", "invalid low surrogate", ec, ed);
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return Fail("LONE_SURROGATE", "lone low surrogate", ec, ed);
                    }
                    size_t add = cp <= 0x7F ? 1 : cp <= 0x7FF ? 2 : cp <= 0xFFFF ? 3 : 4;
                    if (!check_add(add)) return false;
                    AppendUtf8(out, cp);
                    total_string_bytes += add;
                    break;
                }
                default: return Fail("JSON_SYNTAX_ERROR", "invalid escape character", ec, ed);
            }
        }
        return Fail("JSON_SYNTAX_ERROR", "unterminated string", ec, ed);
    }
    bool ParseNumber(JValue& out, std::string& ec, std::string& ed) {
        size_t start = pos;
        bool is_float = false;
        if (s[pos] == '-') ++pos;
        if (pos >= s.size()) return Fail("JSON_SYNTAX_ERROR", "truncated number", ec, ed);
        if (s[pos] == '0') { ++pos; }
        else if (s[pos] >= '1' && s[pos] <= '9') { while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') ++pos; }
        else return Fail("JSON_SYNTAX_ERROR", "invalid number", ec, ed);
        if (pos < s.size() && s[pos] == '.') {
            is_float = true; ++pos;
            if (pos >= s.size() || s[pos] < '0' || s[pos] > '9') return Fail("JSON_SYNTAX_ERROR", "trailing dot", ec, ed);
            while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') ++pos;
        }
        if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
            is_float = true; ++pos;
            if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) ++pos;
            if (pos >= s.size() || s[pos] < '0' || s[pos] > '9') return Fail("JSON_SYNTAX_ERROR", "invalid exponent", ec, ed);
            while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') ++pos;
        }
        if (pos - start > opts.max_numeric_token_bytes)
            return Fail("RESOURCE_LIMIT", "numeric token length limit exceeded", ec, ed);
        std::string token = s.substr(start, pos - start);
        if (!is_float) {
            bool neg = false; size_t i = 0;
            if (token[0] == '-') { neg = true; i = 1; }
            uint64_t mag = 0;
            if (token.size() - i > 16) return Fail("INTEGER_OUT_OF_SAFE_RANGE", "integer overflow", ec, ed);
            for (; i < token.size(); ++i) {
                mag = mag * 10u + static_cast<uint64_t>(token[i] - '0');
                if (mag > static_cast<uint64_t>(kSafeIntegerMax))
                    return Fail("INTEGER_OUT_OF_SAFE_RANGE", "integer outside safe lossless range", ec, ed);
            }
            int64_t v = neg ? -static_cast<int64_t>(mag) : static_cast<int64_t>(mag);
            out = JValue::MakeInt(v);
            return true;
        }
        bool zero_mantissa = true;
        for (size_t i = 0; i < token.size(); ++i) {
            char c = token[i];
            if (c == 'e' || c == 'E') break;
            if (c >= '1' && c <= '9') { zero_mantissa = false; break; }
        }
        errno = 0;
        char* endp = nullptr;
        double d = std::strtod(token.c_str(), &endp);
        if (endp != token.c_str() + token.size() || !std::isfinite(d))
            return Fail("NONFINITE_OR_OVERFLOW", "number not finite or out of range", ec, ed);
        if (errno == ERANGE && d == 0.0 && !zero_mantissa)
            return Fail("NUMBER_UNDERFLOW", "non-zero number underflows IEEE-754 double", ec, ed);
        out = JValue::MakeDouble(d);
        return true;
    }
    bool ParseArray(JValue& out, int depth, std::string& ec, std::string& ed) {
        int container_depth = depth + 1;
        if (container_depth > opts.max_depth)
            return Fail("JSON_DEPTH_EXCEEDED", "maximum nesting depth exceeded", ec, ed);
        ++pos; out = JValue::MakeArray(); SkipWs();
        if (pos < s.size() && s[pos] == ']') { ++pos; return true; }
        while (true) {
            SkipWs();
            if (out.arr.size() >= opts.max_container_entries)
                return Fail("RESOURCE_LIMIT", "container entry limit exceeded", ec, ed);
            JValue item;
            if (!ParseValue(item, container_depth, ec, ed)) return false;
            out.arr.push_back(std::move(item));
            SkipWs();
            if (pos >= s.size()) return Fail("JSON_SYNTAX_ERROR", "unterminated array", ec, ed);
            if (s[pos] == ',') { ++pos; continue; }
            if (s[pos] == ']') { ++pos; return true; }
            return Fail("JSON_SYNTAX_ERROR", "expected ',' or ']'", ec, ed);
        }
    }
    bool ParseObject(JValue& out, int depth, std::string& ec, std::string& ed) {
        int container_depth = depth + 1;
        if (container_depth > opts.max_depth)
            return Fail("JSON_DEPTH_EXCEEDED", "maximum nesting depth exceeded", ec, ed);
        ++pos; out = JValue::MakeObject(); SkipWs();
        if (pos < s.size() && s[pos] == '}') { ++pos; return true; }
        while (true) {
            SkipWs();
            if (out.obj.size() >= opts.max_container_entries)
                return Fail("RESOURCE_LIMIT", "container entry limit exceeded", ec, ed);
            if (pos >= s.size() || s[pos] != '"') return Fail("JSON_SYNTAX_ERROR", "expected object key string", ec, ed);
            std::string key;
            if (!ParseString(key, ec, ed)) return false;
            for (const auto& kv : out.obj) if (kv.first == key)
                return Fail("DUPLICATE_JSON_KEY", "duplicate object key: " + key, ec, ed);
            SkipWs();
            if (pos >= s.size() || s[pos] != ':') return Fail("JSON_SYNTAX_ERROR", "expected ':'", ec, ed);
            ++pos; SkipWs();
            JValue val;
            if (!ParseValue(val, container_depth, ec, ed)) return false;
            out.obj.emplace_back(std::move(key), std::move(val));
            SkipWs();
            if (pos >= s.size()) return Fail("JSON_SYNTAX_ERROR", "unterminated object", ec, ed);
            if (s[pos] == ',') { ++pos; continue; }
            if (s[pos] == '}') { ++pos; return true; }
            return Fail("JSON_SYNTAX_ERROR", "expected ',' or '}'", ec, ed);
        }
    }
};
} // namespace

bool ParseJsonStrict(const std::string& bytes, JValue& out,
                     std::string& error_code, std::string& detail,
                     const ParseOptions& opts) {
    if (bytes.size() > opts.max_bytes) {
        error_code = "INPUT_TOO_LARGE";
        detail = "input bytes exceed parse read limit";
        return false;
    }
#if defined(_CPPUNWIND)
    try {
        Parser p(bytes, opts);
        error_code.clear(); detail.clear();
        return p.Parse(out, error_code, detail);
    } catch (const std::bad_alloc&) {
        error_code = "RESOURCE_LIMIT";
        detail = "allocation failed while parsing JSON within configured resource limits";
        return false;
    }
#else
    Parser p(bytes, opts);
    error_code.clear(); detail.clear();
    return p.Parse(out, error_code, detail);
#endif
}

static void EncodeString(const std::string& s, std::string& out) {
    static const char* hex = "0123456789abcdef";
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    out += "\\u00";
                    out.push_back(hex[(c >> 4) & 0xF]);
                    out.push_back(hex[c & 0xF]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
}

static std::string CanonicalNumber(const JValue& v) {
    if (v.number_is_int) return std::to_string(v.number_int);
    double d = v.number_double;
    if (!std::isfinite(d)) return "0"; // should not be reachable after strict parse
    if (d == 0.0) return "0";
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.17g", d);
    std::string s(buf);
    size_t epos = s.find_first_of("eE");
    if (epos != std::string::npos) {
        std::string mant = s.substr(0, epos);
        size_t i = epos + 1;
        std::string sign;
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) { if (s[i] == '-') sign = "-"; ++i; }
        std::string exp = s.substr(i);
        size_t nz = 0; while (nz + 1 < exp.size() && exp[nz] == '0') ++nz;
        exp = exp.substr(nz);
        s = mant + "e" + sign + exp;
    }
    return s;
}

static void EncodeValue(const JValue& v, std::string& out) {
    switch (v.type) {
        case JValue::Type::Null: out += "null"; break;
        case JValue::Type::Bool: out += v.boolean ? "true" : "false"; break;
        case JValue::Type::Number: out += CanonicalNumber(v); break;
        case JValue::Type::String: EncodeString(v.str, out); break;
        case JValue::Type::Array: {
            out.push_back('[');
            for (size_t i = 0; i < v.arr.size(); ++i) { if (i) out.push_back(','); EncodeValue(v.arr[i], out); }
            out.push_back(']');
            break;
        }
        case JValue::Type::Object: {
            std::vector<const std::pair<std::string, JValue>*> items;
            items.reserve(v.obj.size());
            for (const auto& kv : v.obj) items.push_back(&kv);
            std::sort(items.begin(), items.end(), [](const auto* a, const auto* b) {
                size_t n = std::min(a->first.size(), b->first.size());
                int c = std::memcmp(a->first.data(), b->first.data(), n);
                if (c != 0) return c < 0;
                return a->first.size() < b->first.size();
            });
            out.push_back('{');
            for (size_t i = 0; i < items.size(); ++i) {
                if (i) out.push_back(',');
                EncodeString(items[i]->first, out);
                out.push_back(':');
                EncodeValue(items[i]->second, out);
            }
            out.push_back('}');
            break;
        }
    }
}

std::string CanonicalJson(const JValue& value) {
    std::string out;
    EncodeValue(value, out);
    return out;
}

std::string CanonicalJsonWithoutTopIntegrity(const JValue& envelope) {
    if (envelope.type != JValue::Type::Object) return CanonicalJson(envelope);
    JValue copy;
    copy.type = JValue::Type::Object;
    for (const auto& kv : envelope.obj) {
        if (kv.first == "integrity") continue;
        copy.obj.push_back(kv);
    }
    return CanonicalJson(copy);
}

std::string HexEncode(const std::string& bytes) {
    static const char* hex = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (unsigned char c : bytes) { out.push_back(hex[(c >> 4) & 0xF]); out.push_back(hex[c & 0xF]); }
    return out;
}

// Minimal SHA-256 (FIPS 180-4); not a signature/authentication primitive.
namespace {
const uint32_t K256[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};
inline uint32_t Rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }
} // namespace

std::string Sha256Hex(const std::string& data) {
    uint32_t h[8] = {0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    std::string msg = data;
    uint64_t bitlen = static_cast<uint64_t>(msg.size()) * 8u;
    msg.push_back(static_cast<char>(0x80));
    while (msg.size() % 64 != 56) msg.push_back('\0');
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<char>((bitlen >> (i * 8)) & 0xFF));
    for (size_t chunk = 0; chunk < msg.size(); chunk += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            const unsigned char* p = reinterpret_cast<const unsigned char*>(msg.data() + chunk + i * 4);
            w[i] = (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = Rotr(w[i-15],7) ^ Rotr(w[i-15],18) ^ (w[i-15] >> 3);
            uint32_t s1 = Rotr(w[i-2],17) ^ Rotr(w[i-2],19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = Rotr(e,6) ^ Rotr(e,11) ^ Rotr(e,25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t temp1 = hh + S1 + ch + K256[i] + w[i];
            uint32_t S0 = Rotr(a,2) ^ Rotr(a,13) ^ Rotr(a,22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t temp2 = S0 + maj;
            hh=g; g=f; f=e; e=d+temp1; d=c; c=b; b=a; a=temp1+temp2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    std::string out;
    out.reserve(64);
    static const char* hex = "0123456789abcdef";
    for (int i = 0; i < 8; ++i) for (int b = 3; b >= 0; --b) {
        unsigned v = (h[i] >> (b * 8)) & 0xFFu;
        out.push_back(hex[(v >> 4) & 0xF]); out.push_back(hex[v & 0xF]);
    }
    return out;
}

} // namespace wms
