/* Support code for a separately built module: it keeps the HostApi that the program passed to the entry function. */
#ifndef EPUBR_MODULE_SUPPORT_H
#define EPUBR_MODULE_SUPPORT_H
#include "abi.h"
#ifdef __cplusplus
extern "C" {
#endif
void epubr_module_init(const EpubrHostApi* host);   /* every module entry function calls this first */
const EpubrHostApi* epubr_host(void);
#ifdef __cplusplus
}
#endif
#endif
