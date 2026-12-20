#include "app.h"

namespace app {


// ---------------------------------------------------------------- persistence
std::string configDir() { return plat::configDir(); }

bool samePath(const std::string& a, const std::string& b) { return a == b || pu::key(a) == pu::key(b); }
Recent* findRecKey(const std::string& p) {
    std::string k = pu::key(p);
    for (auto& e : A.saved) {
        if (e.pkey.empty()) e.pkey = pu::key(e.path);
        if (e.pkey == k) return &e;
    }
    return nullptr;
}
bool isIgnored(const std::string& p) { for (auto& i : A.ignored) if (samePath(i, p)) return true; return false; }
void unignore(const std::string& p) { A.ignored.erase(std::remove_if(A.ignored.begin(), A.ignored.end(), [&](const std::string& i) { return samePath(i, p); }), A.ignored.end()); }

std::string baseName(const std::string& p) {
    size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}
}  // namespace app
