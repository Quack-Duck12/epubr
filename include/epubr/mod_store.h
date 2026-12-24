/* Store module: the library database. Records are flat; strings are UTF-8 and valid for the duration of the call
 * (or, for load_all, until free_loaded). Writers must be called from the main thread. */
#ifndef EPUBR_MOD_STORE_H
#define EPUBR_MOD_STORE_H
#include "abi.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct EpubrStoreBook {
    const char* path;
    const char* title;
    int32_t chap;
    float frac, prog;
    const char* const* authors;
    uint32_t n_authors;
    const char* cat;
    const char* tags;        /* comma separated */
    const char* series;      /* "Top.Sub.Subsub" */
    float series_no;
    int64_t last, added;
    int32_t total_pages, last_page;
    int64_t db_id;           /* in/out: 0 = not stored yet; set by save_book */
    const uint8_t* hash;     /* 32 bytes, or NULL */
    uint32_t hash_len;
    int64_t fsize, fmtime;
    int32_t total_chapters;
} EpubrStoreBook;

typedef struct EpubrStoreMark {
    const char* path;
    int32_t chap;
    float frac;
    const char* label;
    int32_t page;
    int64_t book_id;
} EpubrStoreMark;

typedef struct EpubrStoreKV {
    const char* key;
    const char* value;
} EpubrStoreKV;

typedef struct EpubrStoreLoaded {
    const EpubrStoreBook* books;
    uint32_t n_books;
    const EpubrStoreMark* marks;       /* newest first */
    uint32_t n_marks;
    const char* const* ignored;
    uint32_t n_ignored;
    const EpubrStoreKV* settings;
    uint32_t n_settings;
} EpubrStoreLoaded;

typedef struct EpubrStoreApi {
    uint32_t struct_size;
    int (*open)(const char* path, char* err, size_t errcap);           /* creates or upgrades the schema */
    void (*close)(void);
    int (*is_open)(void);
    size_t (*path)(char* out, size_t cap);
    const EpubrStoreLoaded* (*load_all)(char* err, size_t errcap);     /* NULL on failure */
    void (*free_loaded)(const EpubrStoreLoaded* l);
    void* (*tx_begin)(void);                                            /* writes between begin and end are one transaction; nesting is fine */
    void (*tx_fail)(void* tx);                                          /* roll back instead of committing */
    void (*tx_end)(void* tx);
    int (*save_book)(EpubrStoreBook* b, char* err, size_t errcap);
    int (*remove_book)(EpubrStoreBook* b);                              /* clears db_id on success */
    int (*save_marks)(const EpubrStoreMark* m, uint32_t n);
    int (*save_ignored)(const char* const* paths, uint32_t n);
    int (*save_settings)(const EpubrStoreKV* kv, uint32_t n);
    int (*clear_library)(void);
    void (*prune_orphans)(void);
    int (*export_to)(const char* path, char* err, size_t errcap);
    int (*is_library_file)(const char* path);
    int64_t (*count_books)(void);
    size_t (*find_ids_by_hash)(const uint8_t* digest, uint32_t len, int64_t* out, size_t cap);   /* returns how many ids were found */
    size_t (*explain_hash_lookup)(char* out, size_t cap);
} EpubrStoreApi;

#define EPUBR_STORE_API_MIN_SIZE EPUBR_FIELD_END(EpubrStoreApi, explain_hash_lookup)

#ifdef __cplusplus
}
#endif
#endif
