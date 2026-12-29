#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace wms {
constexpr size_t kReadHardLimitBytes = 8u * 1024u * 1024u; // raw input cap before parse
constexpr size_t kCanonicalEnvelopeCapBytes = 4u * 1024u * 1024u; // effective envelope cap
constexpr int kMaxParseDepth = 64; // exactly 64 nested containers allowed (root container = depth 1)
constexpr int64_t kSafeIntegerMax = 9007199254740991LL; // 2^53 - 1
// Deterministic parser resource contract (R1): checked before allocation/growth.
constexpr size_t kMaxParsedNodes = 262144u;          // total JValues including containers/keys/values
constexpr size_t kMaxContainerEntries = 4096u;       // entries per single array/object
constexpr size_t kMaxTotalStringBytes = kReadHardLimitBytes; // decoded bytes across all strings/keys (bounded by raw cap)
constexpr size_t kMaxSingleStringBytes = kReadHardLimitBytes; // one string/key decoded bound (bounded by raw cap)

struct JValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    bool number_is_int = true;
    int64_t number_int = 0;
    double number_double = 0.0;
    std::string str;
    std::vector<JValue> arr;
    std::vector<std::pair<std::string, JValue>> obj;

    const JValue* Find(const std::string& key) const;
    JValue* FindMut(const std::string& key);
    static JValue MakeNull();
    static JValue MakeBool(bool b);
    static JValue MakeInt(int64_t i);
    static JValue MakeDouble(double d);
    static JValue MakeString(const std::string& s);
    static JValue MakeArray();
    static JValue MakeObject();
    void Set(const std::string& key, JValue value);
};

struct ParseOptions {
    size_t max_bytes = kReadHardLimitBytes;
    int max_depth = kMaxParseDepth;
    size_t max_nodes = kMaxParsedNodes;
    size_t max_container_entries = kMaxContainerEntries;
    size_t max_total_string_bytes = kMaxTotalStringBytes;
    size_t max_single_string_bytes = kMaxSingleStringBytes;
    size_t max_numeric_token_bytes = 128;
};

// Strict UTF-8 JSON parser: no BOM, duplicate keys rejected, no NaN/Infinity,
// integers bounded to +/- 2^53-1 (overflow rejected), bounded bytes/depth.
bool ParseJsonStrict(const std::string& bytes, JValue& out,
                     std::string& error_code, std::string& detail,
                     const ParseOptions& opts = ParseOptions());

// WMS-CANONICAL-JSON-1.1 deterministic encoder (see effective contract).
std::string CanonicalJson(const JValue& value);

// Canonical JSON with top-level "integrity" removed (checksum boundary).
std::string CanonicalJsonWithoutTopIntegrity(const JValue& envelope);

bool IsValidUtf8(const std::string& s);
std::string Sha256Hex(const std::string& data);
std::string HexEncode(const std::string& bytes);
} // namespace wms
