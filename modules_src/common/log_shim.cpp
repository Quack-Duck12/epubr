// The log functions for a separately built module: everything goes to the program through the HostApi. In a static
// build the real log (host/core/log.cpp) is used and this file is not compiled.
#include "log.h"

#include <cstring>

#include "epubr/module_support.h"

namespace elog {
namespace {
int levelOf(const char* l) {
    if (!l) return EPUBR_LOG_INFO;
    return l[0] == 'D' ? EPUBR_LOG_DEBUG : l[0] == 'I' ? EPUBR_LOG_INFO : l[0] == 'W' ? EPUBR_LOG_WARN : EPUBR_LOG_ERROR;
}
}  // namespace

void init(const std::string&) {}
std::string path() { return std::string(); }
std::string scrub(const std::string& text) { return text; }
void write(const char* level, const std::string& msg) {
    const EpubrHostApi* h = epubr_host();
    if (h && h->log) h->log(levelOf(level), msg.c_str());
}
void setDebug(bool) {}
bool debugOn() { const EpubrHostApi* h = epubr_host(); return h && h->debug_enabled && h->debug_enabled(); }
void setContext(const std::string&) {}
void crumb(const std::string& step) { const EpubrHostApi* h = epubr_host(); if (h && h->crumb) h->crumb(step.c_str()); }
std::string crumbs() { return std::string(); }
void installCrashReport() {}
static bool once(int level, const std::string& key, const std::string& msg) {
    const EpubrHostApi* h = epubr_host();
    return h && h->log_once && h->log_once(level, key.c_str(), msg.c_str()) != 0;
}
bool warnOnce(const std::string& key, const std::string& msg) { return once(EPUBR_LOG_WARN, key, msg); }
bool errorOnce(const std::string& key, const std::string& msg) { return once(EPUBR_LOG_ERROR, key, msg); }
bool debugOnce(const std::string& key, const std::string& msg) { return once(EPUBR_LOG_DEBUG, key, msg); }
void clearOnce(const std::string&) {}
void clear() {}
}  // namespace elog
