// Search module: Wiktionary, the free dictionary. Opens the entry for the word directly.
#include <string>

#include "../common/strout.h"
#include "../common/urlenc.h"
#include "epubr/mod_search.h"
#include "epubr/module_support.h"

namespace {
size_t buildUrl(const char* term, char* out, size_t cap) {
    std::string t = term ? term : "";
    if (t.empty()) return 0;
    return strout::put("https://en.wiktionary.org/wiki/Special:Search?go=Go&search=" + urlenc::query(t), out, cap);
}
const EpubrSearchApi API = {sizeof(EpubrSearchApi), "wiktionary", "Wiktionary (dictionary)", "dictionary", buildUrl};
const EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), EPUBR_ABI_MAJOR, EPUBR_ABI_MINOR, 1, "search_wiktionary", EPUBR_KIND_SEARCH, EPUBR_VERSION, &API, nullptr};
}  // namespace

extern "C" EPUBR_EXPORT const EpubrModuleInfo* EPUBR_ENTRY(search_wiktionary)(const EpubrHostApi* host) {
    epubr_module_init(host);
    return &INFO;
}
