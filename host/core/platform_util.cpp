// Small helpers over the platform module.
#include "platform.h"

namespace plat {
std::string configDir() { return text([](char* o, size_t c) { return epubr_platform()->config_dir(o, c); }); }
std::string homeDir() { return text([](char* o, size_t c) { return epubr_platform()->home_dir(o, c); }); }
std::tm localTm(long long t) {
    int f[9] = {0};
    epubr_platform()->local_time(t, f);
    std::tm r{};
    r.tm_sec = f[0]; r.tm_min = f[1]; r.tm_hour = f[2]; r.tm_mday = f[3]; r.tm_mon = f[4];
    r.tm_year = f[5]; r.tm_wday = f[6]; r.tm_yday = f[7]; r.tm_isdst = f[8];
    return r;
}
}  // namespace plat
