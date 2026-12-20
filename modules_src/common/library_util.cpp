#include "library.h"

#include <cctype>

// Helpers declared in library.h, shared by the program and the store module.
std::vector<std::string> seriesParts(const std::string& s) {
    std::vector<std::string> v;
    std::string cur;
    auto push = [&]() {
        size_t a = cur.find_first_not_of(" \t"), b = cur.find_last_not_of(" \t");
        if (a != std::string::npos) v.push_back(cur.substr(a, b - a + 1));
        cur.clear();
    };
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        bool sep = c == '.' && i + 1 < s.size() && s[i + 1] != ' ' && s[i + 1] != '\t' &&
                   !(i > 0 && std::isdigit((unsigned char)s[i - 1]) && std::isdigit((unsigned char)s[i + 1]));
        if (sep) push(); else cur += c;
    }
    push();
    return v;
}
std::string seriesJoin(const std::vector<std::string>& v, size_t n) {
    std::string o;
    for (size_t i = 0; i < n && i < v.size(); ++i) { if (i) o += '.'; o += v[i]; }
    return o;
}
std::string authorText(const Recent& r) {
    std::string o;
    for (auto& a : r.authors) { if (!o.empty()) o += ", "; o += a; }
    return o;
}

