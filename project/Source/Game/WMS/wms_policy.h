#pragma once

#include <cstddef>
#include <string>

namespace wms {

// Normative identifier/file-component policy for WMS-01B-R1.
//
// Storage namespace identifiers (world_id / zone_id) are NOT arbitrary paths.
// They are canonical ASCII path components with an explicit grammar:
//   - 1..maxlen bytes, ASCII only;
//   - first and last character: [A-Za-z0-9_];
//   - interior characters:    [A-Za-z0-9_.-];
//   - no leading dot, no trailing dot/space, no consecutive dots ("..");
//   - no path separators, colon/ADS, NUL/control or other punctuation;
//   - base component (before first dot) must not be a Windows reserved device
//     name (CON, PRN, AUX, NUL, COM0..9, LPT0..9, CONIN$, CONOUT$, CLOCK$),
//     compared case-insensitively in ASCII.
// The grammar is injective on bytes; exact namespace identity is still
// verified against committed metadata because Windows file systems are
// case-insensitive/alias-capable (see DurableStore metadata checks).
inline bool IsReservedWindowsBaseName(const std::string& base_lower_ascii) {
    std::string b;
    b.reserve(base_lower_ascii.size());
    for (unsigned char c : base_lower_ascii) {
        if (c >= 'A' && c <= 'Z') b.push_back(static_cast<char>(c - 'A' + 'a'));
        else b.push_back(static_cast<char>(c));
    }
    if (b == "con" || b == "prn" || b == "aux" || b == "nul" ||
        b == "conin$" || b == "conout$" || b == "clock$") return true;
    if (b.size() == 4 && (b.compare(0, 3, "com") == 0 || b.compare(0, 3, "lpt") == 0) &&
        b[3] >= '0' && b[3] <= '9') return true;
    return false;
}

inline bool IsAsciiAlnumUnderscore(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '_';
}
inline bool IsAsciiWordDotDash(unsigned char c) {
    return IsAsciiAlnumUnderscore(c) || c == '.' || c == '-';
}

// Storage namespace component (world_id / zone_id).
inline bool IsSafeStorageId(const std::string& s, size_t maxlen = 64) {
    if (s.empty() || s.size() > maxlen) return false;
    if (!IsAsciiAlnumUnderscore(static_cast<unsigned char>(s.front()))) return false;
    if (!IsAsciiAlnumUnderscore(static_cast<unsigned char>(s.back()))) return false;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (!IsAsciiWordDotDash(c)) return false;
        if (c == '.' && i + 1 < s.size() && s[i + 1] == '.') return false;
    }
    // Reject reserved device names in any extension form (base before first dot).
    size_t dot = s.find('.');
    std::string base = dot == std::string::npos ? s : s.substr(0, dot);
    if (IsReservedWindowsBaseName(base)) return false;
    return true;
}

// Metadata file component (generation_id / generation_file / previous_generation_id / evidence names).
// Same ASCII component rules; no separators/dot-dot/trailing dot/reserved aliases.
inline bool IsSafeFileComponent(const std::string& s, size_t maxlen = 200) {
    if (s.empty() || s.size() > maxlen) return false;
    if (!IsAsciiAlnumUnderscore(static_cast<unsigned char>(s.front()))) return false;
    if (!IsAsciiAlnumUnderscore(static_cast<unsigned char>(s.back()))) return false;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (!IsAsciiWordDotDash(c)) return false;
        if (c == '.' && i + 1 < s.size() && s[i + 1] == '.') return false;
    }
    size_t dot = s.find('.');
    std::string base = dot == std::string::npos ? s : s.substr(0, dot);
    if (IsReservedWindowsBaseName(base)) return false;
    return true;
}

// Generation file reference: safe component + exact ".wms" suffix + optional id match.
inline bool IsSafeGenerationFileRef(const std::string& file, const std::string& id) {
    if (!IsSafeFileComponent(file, 200)) return false;
    if (file.size() <= 4 || file.compare(file.size() - 4, 4, ".wms") != 0) return false;
    if (!IsSafeFileComponent(id, 160)) return false;
    if (file.compare(0, file.size() - 4, id) != 0) return false;
    if (file.size() != id.size() + 4) return false;
    return true;
}

// Logical body IDs are NOT filesystem path components; keep the historical
// effective-envelope grammar (ASCII [A-Za-z0-9_.-], 1..maxlen) so existing
// TT5_Copper / child / tombstone IDs remain valid.
inline bool IsSafeLogicalBodyId(const std::string& s, size_t maxlen = 96) {
    if (s.empty() || s.size() > maxlen) return false;
    for (unsigned char c : s) {
        if (!IsAsciiWordDotDash(c)) return false;
    }
    return true;
}

// Identity namespace grammar (logical namespace, not a path component).
inline bool IsSafeIdentityNamespace(const std::string& s, size_t maxlen = 96) {
    if (s.empty() || s.size() > maxlen) return false;
    for (unsigned char c : s) {
        if (!(IsAsciiWordDotDash(c) || c == '/')) return false;
    }
    return true;
}

// Generator identifier grammar (logical identifier, not a path component).
inline bool IsSafeLogicalIdent(const std::string& s, size_t maxlen = 96) {
    return IsSafeLogicalBodyId(s, maxlen);
}

} // namespace wms
