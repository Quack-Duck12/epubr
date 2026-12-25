// Search module: Google. A word or a short phrase is looked up as a definition ("define serendipity"); a longer
// selection is searched as it is.
#include <string>

#include "../common/strout.h"
#include "../common/urlenc.h"
#include "epubr/mod_search.h"
#include "epubr/module_support.h"

namespace {
size_t buildUrl(const char* term, char* out, size_t cap) {
    std::string t = term ? term : "";
    if (t.empty()) return 0;
    int words = 1;
    for (char c : t) if (c == ' ') ++words;
    std::string q = words <= 4 ? "define " + t : t;
    return strout::put("https://www.google.com/search?q=" + urlenc::query(q), out, cap);
}
const EpubrSearchApi API = {sizeof(EpubrSearchApi), "google", "Google (define ...)", "web", buildUrl};
const EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), EPUBR_ABI_MAJOR, EPUBR_ABI_MINOR, 1, "search_google", EPUBR_KIND_SEARCH, EPUBR_VERSION, &API, nullptr, nullptr, nullptr, nullptr, 0};
}  // namespace

EPUBR_MODULE_ENTRY(search_google)(const EpubrHostApi* host) {
    epubr_module_init(host);
    return &INFO;
}
