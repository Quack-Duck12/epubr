/* Platform module: everything that is specific to an operating system. One implementation per OS
 * (platform_win, platform_linux) plus platform_null for tests. All text is UTF-8. Functions that return text
 * write at most cap bytes (with a NUL) into out and return the length the full text needs, like snprintf. */
#ifndef EPUBR_MOD_PLATFORM_H
#define EPUBR_MOD_PLATFORM_H
#include "abi.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { EPUBR_PICK_EPUB = 0, EPUBR_PICK_FOLDER = 1, EPUBR_PICK_BACKUP_OPEN = 2, EPUBR_PICK_BACKUP_SAVE = 3 };
enum {
    EPUBR_PLAT_TILDE_HOME = 1,    /* "~" in a typed path means the home folder */
    EPUBR_PLAT_SCAN_ROOT_BOOKS = 2 /* /Books is scanned as well as ~/Books */
};

typedef struct EpubrPlatformApi {
    uint32_t struct_size;
    const char* os_name;          /* "Windows", "Linux/Unix" */
    uint32_t flags;               /* EPUBR_PLAT_* */

    /* dialogs: 1 = a path was chosen (in out), 0 = cancelled or unavailable (err may say why) */
    int (*pick)(int what, char* out, size_t cap, char* err, size_t errcap);
    int (*confirm_move_book)(void);
    int (*open_url)(const char* url, char* err, size_t errcap);          /* 1 on success */

    /* paths and files */
    size_t (*repair_path)(const char* in, char* out, size_t cap);        /* Windows: ANSI file names to UTF-8; elsewhere a copy */
    size_t (*path_key)(const char* in, char* out, size_t cap);           /* for comparing paths (Windows: case and slash insensitive) */
    size_t (*absolute_path)(const char* in, char* out, size_t cap);
    void* (*fopen_read)(const char* path, char* err, size_t errcap);     /* a FILE* opened "rb", NULL on failure */
    size_t (*getenv_utf8)(const char* name, char* out, size_t cap);
    int (*command_line)(int argc, char** argv, void (*each)(void* ud, const char* arg), void* ud);   /* 1 if read from the wide command line */
    size_t (*exe_dir)(char* out, size_t cap);
    unsigned (*code_page)(void);                                         /* Windows ANSI code page, 0 elsewhere */

    /* well-known folders */
    size_t (*config_dir)(char* out, size_t cap);                         /* the epubr settings folder, "" if unknown */
    size_t (*home_dir)(char* out, size_t cap);
    void (*system_font_dirs)(void (*each)(void* ud, const char* dir), void* ud);

    /* time and crashes */
    void (*local_time)(int64_t t, int* fields9);                         /* sec, min, hour, mday, mon, year-1900, wday, yday, isdst */
    void (*install_crash_handler)(void (*report)(const char* what));
} EpubrPlatformApi;

#define EPUBR_PLATFORM_API_MIN_SIZE EPUBR_FIELD_END(EpubrPlatformApi, install_crash_handler)

#ifdef __cplusplus
}
#endif
#endif
