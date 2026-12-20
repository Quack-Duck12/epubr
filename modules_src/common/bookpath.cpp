// Path helpers for links inside a book (shared by the host and the format modules).
#include "bookpath.h"
#include <cstdlib>
#include <vector>

namespace {
std::string urlDecode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() + 0 && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else o += s[i];
    }
    return o;
}
}  // namespace

std::string resolvePath(const std::string& dir, const std::string& href) {
    std::string h = href;
    size_t q = h.find_first_of("#?");
    if (q != std::string::npos) h.erase(q);
    h = urlDecode(h);
    std::string full = (!h.empty() && h[0] == '/') ? h.substr(1) : (dir.empty() ? h : dir + "/" + h);
    std::vector<std::string> parts;
    size_t i = 0;
    while (i <= full.size()) {
        size_t j = full.find('/', i);
        if (j == std::string::npos) j = full.size();
        std::string seg = full.substr(i, j - i);
        if (seg == "..") { if (!parts.empty()) parts.pop_back(); }
        else if (!seg.empty() && seg != ".") parts.push_back(seg);
        i = j + 1;
    }
    std::string out;
    for (size_t k = 0; k < parts.size(); ++k) { if (k) out += '/'; out += parts[k]; }
    return out;
}

std::string fragOf(const std::string& href) {
    size_t h = href.find('#');
    return h == std::string::npos ? "" : urlDecode(href.substr(h + 1));
}
