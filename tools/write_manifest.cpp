// Build tool: writes a folder's epubr.manifest, so that building modules never needs the application.
//   epubr-manifest write  <dir> <file>...   the record lists exactly these files (those that exist)
//   epubr-manifest update <dir> <file>...   only these entries change; a missing file is removed from the record
#include <cstdio>
#include <string>
#include <vector>

#include "epubr/version.h"
#include "modpolicy.h"
#include "pathutil.h"

// hash.cpp's file hasher refers to this; the tool never calls it (modpolicy reads files itself).
namespace pu {
FILE* fopenRead(const std::string& path, std::string*) { return fopen(path.c_str(), "rb"); }
}

int main(int argc, char** argv) {
    std::string mode = argc >= 3 ? argv[1] : "";
    if (mode != "write" && mode != "update") {
        fprintf(stderr, "usage: epubr-manifest write|update <dir> <file>...\n");
        return 2;
    }
    std::vector<std::string> files(argv + 3, argv + argc);
    std::string err;
    bool ok = mode == "write" ? modpolicy::writeManifest(argv[2], files, EPUBR_VERSION, err)
                              : modpolicy::updateManifest(argv[2], files, EPUBR_VERSION, err);
    if (!ok) fprintf(stderr, "%s\n", err.c_str());
    return ok ? 0 : 1;
}
