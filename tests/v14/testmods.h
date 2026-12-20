// Tests run with the modules built in (static mode): the same module sources, one program, no files to find.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>
#include "modules.h"
inline void testInitModules() {
    std::string f;
    if (!modules::loadPlatform(f) || !modules::loadRest(f)) { fprintf(stderr, "modules: %s\n", f.c_str()); exit(2); }
}
