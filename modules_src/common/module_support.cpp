// Linked into every separately built module (not in a static build, where the program provides these).
#include "epubr/module_support.h"
#include "platform.h"

namespace {
const EpubrHostApi* g_host = nullptr;
}
extern "C" void epubr_module_init(const EpubrHostApi* host) { g_host = host; }
extern "C" const EpubrHostApi* epubr_host(void) { return g_host; }
const EpubrPlatformApi* epubr_platform() { return g_host ? g_host->platform : nullptr; }
