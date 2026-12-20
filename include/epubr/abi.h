/* epubr module ABI (C, version 1.0).
 *
 * A module is a shared library (epubr_<name>.dll on Windows, epubr_<name>.so on Linux) in the "modules" folder next to
 * the program, or the same sources linked into the program (EPUBR_STATIC_MODULE). It exports one function,
 * epubr_module_entry, which returns a descriptor holding a table of function pointers for its kind.
 *
 * Rules for everything that crosses the boundary:
 *  - plain C types only: fixed-width integers, floats, UTF-8 NUL-terminated strings, pointers to such structs, handles.
 *  - memory is released by whoever allocated it: buffers a module returns are released with that module's free function.
 *  - no exceptions cross the boundary; failures are return codes plus an error text.
 *  - every struct starts with struct_size so that it can grow: a newer minor version only appends fields.
 *  - unless a function says otherwise it must be called from the main thread only.
 */
#ifndef EPUBR_ABI_H
#define EPUBR_ABI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EPUBR_ABI_MAJOR 1u
#define EPUBR_ABI_MINOR 0u

#if defined(EPUBR_STATIC_MODULE)
#define EPUBR_EXPORT
#define EPUBR_ENTRY(name) epubr_static_entry_##name
#elif defined(_WIN32)
#define EPUBR_EXPORT __declspec(dllexport)
#define EPUBR_ENTRY(name) epubr_module_entry
#else
#define EPUBR_EXPORT __attribute__((visibility("default")))
#define EPUBR_ENTRY(name) epubr_module_entry
#endif
#define EPUBR_ENTRY_SYMBOL "epubr_module_entry"

#include "version.h"

#define EPUBR_KIND_PLATFORM "platform"
#define EPUBR_KIND_STORE "store"
#define EPUBR_KIND_FORMAT "format"
#define EPUBR_KIND_LAYOUT "layout"
#define EPUBR_KIND_SEARCH "search"

enum { EPUBR_LOG_DEBUG = 0, EPUBR_LOG_INFO = 1, EPUBR_LOG_WARN = 2, EPUBR_LOG_ERROR = 3 };

struct EpubrPlatformApi;

/* What the program offers to every module. Valid from the entry call until shutdown. */
typedef struct EpubrHostApi {
    uint32_t struct_size;
    uint32_t abi_major, abi_minor;
    const char* app_version;
    void (*log)(int level, const char* msg);
    int (*log_once)(int level, const char* key, const char* msg);   /* 1 if it was written now */
    void (*crumb)(const char* step);                                /* remembered for the crash report */
    int (*debug_enabled)(void);
    int (*setting)(const char* key, char* out, size_t cap);         /* length of the value, -1 if not set */
    const struct EpubrPlatformApi* platform;                        /* NULL while the platform module itself is loading */
} EpubrHostApi;

/* What a module returns from its entry function. */
typedef struct EpubrModuleInfo {
    uint32_t struct_size;
    uint32_t abi_major, abi_minor;
    uint32_t module_version;
    const char* name;      /* "search_ecosia" */
    const char* kind;      /* EPUBR_KIND_* */
    const char* build;     /* the application version the module was built with */
    const void* api;       /* the vtable of this kind; it begins with its own struct_size */
    void (*shutdown)(void);
} EpubrModuleInfo;

typedef const EpubrModuleInfo* (*EpubrEntryFn)(const EpubrHostApi* host);

#ifdef __cplusplus
}
#endif
#endif
