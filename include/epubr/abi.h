/* epubr module ABI (C, version 1.1).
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
#define EPUBR_ABI_MINOR 1u

/* Size-aware access. Every struct a module hands over begins with its own size. A newer minor version only appends fields,
 * so a field may be read only if the advertised size covers it: EPUBR_HAS_FIELD(p, Type, field). The EPUBR_*_MIN_SIZE
 * constants (in the mod_*.h headers) are the sizes of the 1.0 layout: a table smaller than that is refused. */
#define EPUBR_FIELD_END(type, field) (offsetof(type, field) + sizeof(((type*)0)->field))
#define EPUBR_HAS_FIELD(p, type, field) ((p) != NULL && (p)->struct_size >= EPUBR_FIELD_END(type, field))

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

/* Another module this one needs. versions are module_version numbers; 0 = no limit. */
#define EPUBR_DEP_OPTIONAL 1u
typedef struct EpubrModuleDep {
    const char* name;      /* "store_sqlite" */
    uint32_t flags;        /* EPUBR_DEP_* */
    uint32_t min_version, max_version;
} EpubrModuleDep;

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
    /* 1.1 */
    int (*init)(void);              /* 0 = ready. Called once, after every module it depends on. */
    int (*shutdown_checked)(void);  /* 0 = clean; used instead of shutdown when set */
    const EpubrModuleDep* deps;
    uint32_t n_deps;
} EpubrModuleInfo;

typedef const EpubrModuleInfo* (*EpubrEntryFn)(const EpubrHostApi* host);

/* The descriptor must cover at least the fields up to and including api; shutdown is optional (read it only with
 * EPUBR_HAS_FIELD, as the loader does). */
#define EPUBR_MODULE_INFO_MIN_SIZE EPUBR_FIELD_END(EpubrModuleInfo, api)

#ifdef EPUBR_STATIC_MODULE
/* Static build: a module registers its entry function when the program starts, so nothing has to list it. */
void epubr_register_static_module(const char* name, EpubrEntryFn entry);
#endif

#ifdef __cplusplus
/* Defines the entry function of a module and, in a static build, registers it. Use it exactly once per module:
 *
 *     EPUBR_MODULE_ENTRY(search_example)(const EpubrHostApi* host) { epubr_module_init(host); return &INFO; }
 *
 * (name is the module's name without quotes, as in the module directory.) */
#if defined(EPUBR_STATIC_MODULE)
#define EPUBR_MODULE_ENTRY(name)                                                                          \
    extern "C" const EpubrModuleInfo* EPUBR_ENTRY(name)(const EpubrHostApi*);                             \
    namespace {                                                                                           \
    const struct EpubrStaticRegistration_##name {                                                         \
        EpubrStaticRegistration_##name() { epubr_register_static_module(#name, EPUBR_ENTRY(name)); }      \
    } epubr_static_registration_##name;                                                                   \
    }                                                                                                     \
    extern "C" const EpubrModuleInfo* EPUBR_ENTRY(name)
#else
#define EPUBR_MODULE_ENTRY(name) extern "C" EPUBR_EXPORT const EpubrModuleInfo* EPUBR_ENTRY(name)
#endif
#endif

#ifdef __cplusplus
}
#endif
#endif
