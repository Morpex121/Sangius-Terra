#pragma once

#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>

namespace sar {

inline std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    std::ostringstream os;
                    os << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                       << static_cast<int>(static_cast<unsigned char>(c));
                    out += os.str();
                } else {
                    out += c;
                }
        }
    }
    return out;
}

inline std::string JStr(const std::string& s) { return "\"" + JsonEscape(s) + "\""; }

inline std::string JNum(double v, int precision = 6) {
    if (!std::isfinite(v)) { return "null"; }
    std::ostringstream os;
    os.setf(std::ios::fixed);
    os.precision(precision);
    os << v;
    std::string s = os.str();
    // trim trailing zeros but keep at least one decimal digit
    if (s.find('.') != std::string::npos) {
        while (s.size() > 1 && s.back() == '0') { s.pop_back(); }
        if (!s.empty() && s.back() == '.') { s += '0'; }
    }
    return s;
}

inline std::string JInt(long long v) { return std::to_string(v); }
inline std::string JBool(bool b) { return b ? "true" : "false"; }

} // namespace sar
