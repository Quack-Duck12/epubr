// XHTML chapter -> flat list of styled blocks.
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

enum { ST_BOLD = 1, ST_ITALIC = 2 };

struct Run { std::string text; uint8_t st = 0; int link = -1; };  // link: index into Chapter::links, -1 none

struct Block {
    enum Kind : uint8_t { Para, Heading, Pre, Rule, Image } kind = Para;
    uint8_t level = 0;    // heading level 1..6
    uint8_t indent = 0;   // nesting depth (quotes + lists)
    bool center = false;
    bool tight = false;   // list item: small gap after
    std::vector<Run> runs;
    std::string img;      // zip path for Image blocks
};

struct Chapter {
    std::vector<Block> blocks;
    std::unordered_map<std::string, int> anchors;  // id -> block index
    std::vector<std::string> links;                // raw href of each <a href> in this chapter
};

void parseChapter(const std::string& html, const std::string& dir, Chapter& out);
