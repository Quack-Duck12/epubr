// Host-side access to the platform module (operating-system services). Everything that is specific to Windows or Linux
// goes through this table; there is no #ifdef _WIN32 in the application.
#pragma once
#include <ctime>
#include <string>
#include <vector>
#include "epubr/mod_platform.h"

// The loaded platform module's table. Defined by the module loader in the program and by module_support.cpp in a
// separately built module. Never null once the platform module is loaded.
const EpubrPlatformApi* epubr_platform();

namespace plat {
// Calls a "write into a buffer, return the length needed" function and returns the text.
template <class F>
std::string text(F fn) {
    char small[512];
    size_t n = fn(small, sizeof small);
    if (n < sizeof small) return std::string(small, n);
    std::string big(n + 1, '\0');
    n = fn(&big[0], big.size());
    big.resize(n < big.size() ? n : big.size() - 1);
    return big;
}
inline const EpubrPlatformApi* api() { return epubr_platform(); }
std::string configDir();
std::string homeDir();
std::tm localTm(long long t);
}  // namespace plat
