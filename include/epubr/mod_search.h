/* Search module: turns selected text into a web address for "Search online". */
#ifndef EPUBR_MOD_SEARCH_H
#define EPUBR_MOD_SEARCH_H
#include "abi.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct EpubrSearchApi {
    uint32_t struct_size;
    const char* id;       /* "ecosia" */
    const char* label;    /* "Ecosia" */
    const char* kind;     /* "web" or "dictionary" */
    /* Writes the address for the (already cleaned, UTF-8) term; returns its length (like snprintf), 0 on failure. */
    size_t (*build_url)(const char* term, char* out, size_t cap);
} EpubrSearchApi;

#define EPUBR_SEARCH_API_MIN_SIZE EPUBR_FIELD_END(EpubrSearchApi, build_url)

#ifdef __cplusplus
}
#endif
#endif
