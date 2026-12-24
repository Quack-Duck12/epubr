/* Layout module: neutral chapter blocks to positioned words and lines. Pure computation; text is measured through
 * callbacks into the program, so the module never touches fonts or drawing. */
#ifndef EPUBR_MOD_LAYOUT_H
#define EPUBR_MOD_LAYOUT_H
#include "abi.h"
#include "mod_format.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct EpubrMeasure {
    void* user;
    float (*advance)(void* user, int style, int px, uint32_t cp, int fam);
    float (*width)(void* user, const char* s, size_t n, int style, int px, int fam);
    float (*ascent)(void* user, int style, int px, int fam);
    float (*descent)(void* user, int style, int px, int fam);
    int (*image_size)(void* user, const char* path, int* w, int* h);   /* 1 if known */
} EpubrMeasure;

typedef struct EpubrLayoutParams {
    uint32_t struct_size;
    float width;           /* column width in px */
    int32_t px;            /* body em size in px */
    float spacing;         /* line height multiplier */
    float max_img_h, img_cap;
    float pad_top, pad_bottom;
    uint8_t align;         /* 0 the book's own, 1 justify, 2 left */
    uint8_t book_lines;
} EpubrLayoutParams;

typedef struct EpubrWordC {
    float x;
    uint32_t off;
    uint16_t len;
    uint8_t style;
    uint16_t px;
    int32_t link;
    uint16_t fam;
} EpubrWordC;

typedef struct EpubrLineC {
    float y, h, base;
    uint32_t w0;
    uint16_t n;
    uint8_t kind;          /* 0 text, 1 image, 2 rule */
    int32_t img;
    float x, w;
} EpubrLineC;

typedef struct EpubrLayoutC {
    uint32_t struct_size;
    const char* pool;
    uint32_t pool_len;
    const EpubrWordC* words;
    uint32_t n_words;
    const EpubrLineC* lines;
    uint32_t n_lines;
    const float* block_y;
    uint32_t n_block_y;
    const char* const* images;
    uint32_t n_images;
    float height;
} EpubrLayoutC;

typedef struct EpubrLayoutApi {
    uint32_t struct_size;
    const EpubrLayoutC* (*layout)(const EpubrChapterC* ch, const EpubrLayoutParams* in, const EpubrMeasure* m);
    void (*free_layout)(const EpubrLayoutC* l);
} EpubrLayoutApi;

#define EPUBR_LAYOUT_API_MIN_SIZE EPUBR_FIELD_END(EpubrLayoutApi, free_layout)

#ifdef __cplusplus
}
#endif
#endif
