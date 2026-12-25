/* The application version: the one source of truth. The release scripts read it (and -Version / -v override it for one
 * build, writing the override here for the compile and restoring the file afterwards). Package.wxs carries the same
 * number; tests/v14/check_version.sh fails if the two differ. */
#ifndef EPUBR_VERSION_H
#define EPUBR_VERSION_H
#ifndef EPUBR_VERSION   /* a test may build a module "as another version" with -DEPUBR_VERSION=\"x\" */
#define EPUBR_VERSION "14.6.0"
#endif
#endif
