// Percent-encoding for the query part of a web address (spaces become +).
#pragma once
#include <cctype>
#include <string>
namespace urlenc {
inline std::string query(const std::string& q) {
    static const char* HEX = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : q) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') o += (char)c;
        else if (c == ' ') o += '+';
        else { o += '%'; o += HEX[c >> 4]; o += HEX[c & 15]; }
    }
    return o;
}
inline std::string path(const std::string& q) {   // for a path segment: spaces become %20
    std::string o = query(q), r;
    for (char c : o) r += (c == '+') ? std::string("%20") : std::string(1, c);
    return r;
}
}  // namespace urlenc
