/* Format module: opens one kind of book (EPUB today) and turns its chapters into the neutral block model below.
 * open/info/read/load_chapter/close may be used from several threads at once as long as each thread uses its own book. */
#ifndef EPUBR_MOD_FORMAT_H
#define EPUBR_MOD_FORMAT_H
#include "abi.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct EpubrTocEntry {
    const char* label;
    int32_t spine;       /* index into the spine */
    const char* frag;    /* anchor inside the chapter, may be "" */
    int32_t level;
} EpubrTocEntry;

/* Metadata of an open book; valid until the book is closed. */
typedef struct EpubrBookInfo {
    uint32_t struct_size;
    const char *title, *author, *publisher, *language, *cover_path, *series;
    float series_no;
    const char* const* authors;
    uint32_t n_authors;
    const char* const* spine;      /* paths in reading order */
    uint32_t n_spine;
    const double* sizes;           /* uncompressed bytes per spine item */
    const double* csizes;          /* compressed bytes per spine item */
    const EpubrTocEntry* toc;
    uint32_t n_toc;
    const char* const* font_files; /* fonts the package declares */
    uint32_t n_font_files;
} EpubrBookInfo;

typedef struct EpubrBytes {
    const uint8_t* data;
    size_t size;
    void* priv;                    /* the module's own bookkeeping */
} EpubrBytes;

/* ---- the neutral chapter model: blocks of styled runs, all text in one pool ---- */
typedef struct EpubrRunC {
    uint32_t text_off, text_len;   /* into pool */
    uint8_t style;                 /* ST_* bits */
    int32_t link;                  /* index into links, -1 none */
    float scale;
    uint16_t fam;
} EpubrRunC;

typedef struct EpubrBlockC {
    uint8_t kind;                  /* 0 paragraph, 1 heading, 2 preformatted, 3 rule, 4 image */
    uint8_t level, align, page_break;
    float left_em, right_em, left_frac, right_frac, first_em, first_frac, scale, line_mul, before, after, img_em, img_frac;
    uint32_t run0, n_runs;
    uint32_t img_off, img_len;     /* image path in pool */
} EpubrBlockC;

typedef struct EpubrStrRef {
    uint32_t off, len;
} EpubrStrRef;

typedef struct EpubrAnchorC {
    uint32_t id_off, id_len;
    int32_t block;
} EpubrAnchorC;

typedef struct EpubrChapterC {
    uint32_t struct_size;
    const EpubrBlockC* blocks;
    uint32_t n_blocks;
    const EpubrRunC* runs;
    uint32_t n_runs;
    const char* pool;
    uint32_t pool_len;
    const EpubrAnchorC* anchors;
    uint32_t n_anchors;
    const EpubrStrRef* links;      /* raw href of every link */
    uint32_t n_links;
} EpubrChapterC;

/* ---- embedded fonts: the chapter parser tells the program about @font-face rules and asks which families are usable ---- */
typedef struct EpubrFontSrc {
    const char *path, *format;
    const uint8_t* bytes;
    size_t n_bytes;
    int32_t is_data;
} EpubrFontSrc;

typedef struct EpubrFontFace {
    const char* family;            /* lower case */
    int32_t wlo, whi;
    int32_t italic;
    const EpubrFontSrc* src;
    uint32_t n_src;
} EpubrFontFace;

typedef struct EpubrChapterOptions {
    uint32_t struct_size;
    int32_t use_book_css;
    void* user;
    void (*font_face)(void* user, const EpubrFontFace* face);        /* may be NULL */
    int32_t (*font_family)(void* user, const char* family);          /* id of a usable family, 0 none; may be NULL */
    void (*font_fallback)(void* user, const char* list);             /* may be NULL */
} EpubrChapterOptions;

typedef struct EpubrFormatApi {
    uint32_t struct_size;
    const char* extensions;        /* ".epub" (lower case, space separated) */
    /* NULL on failure, with a short reason in err and extra diagnostics in detail */
    void* (*open)(const char* path, int meta_only, char* err, size_t errcap, char* detail, size_t detailcap);
    void (*close)(void* book);
    const EpubrBookInfo* (*info)(void* book);
    int (*read)(void* book, const char* name, EpubrBytes* out);                                  /* a file inside the book */
    int (*read_font)(void* book, const char* path, EpubrBytes* out, char* err, size_t errcap);   /* de-obfuscated */
    size_t (*find_font)(void* book, const char* path, char* out, size_t cap);
    const EpubrChapterC* (*load_chapter)(void* book, int32_t spine_index, const EpubrChapterOptions* opts, char* err, size_t errcap);
    void (*free_chapter)(const EpubrChapterC* ch);
    void (*free_bytes)(EpubrBytes* b);
} EpubrFormatApi;

#define EPUBR_FORMAT_API_MIN_SIZE EPUBR_FIELD_END(EpubrFormatApi, free_bytes)

#ifdef __cplusplus
}
#endif
#endif
