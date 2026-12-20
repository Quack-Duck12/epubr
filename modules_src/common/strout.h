// Helpers for the C "write into a buffer, return the length it needs" convention used by the module interfaces.
#pragma once
#include <cstring>
#include <string>
namespace strout {
inline size_t put(const std::string& s, char* out, size_t cap) {
    if (out && cap) { size_t n = s.size() < cap - 1 ? s.size() : cap - 1; std::memcpy(out, s.data(), n); out[n] = 0; }
    return s.size();
}
inline void err(const std::string& s, char* out, size_t cap) { if (out && cap) put(s, out, cap); }
}  // namespace strout
