// Types shared by the host and the format modules.
#pragma once
#include <string>
struct TocEntry {
    std::string label;
    int spine;          // index into the book's spine
    std::string frag;   // anchor inside the chapter, may be empty
    int level;
};
