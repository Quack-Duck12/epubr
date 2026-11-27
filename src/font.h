// TrueType text: lazy glyph rasterization into one GPU atlas, batched quads via rlgl.
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include "raylib.h"
#include "stb_truetype.h"

struct Glyph {
    float adv = 0;
    int16_t x0 = 0, y0 = 0;
    uint16_t w = 0, h = 0;
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    bool loaded = false, has = false;
};

struct Face {
    std::vector<unsigned char> data;
    stbtt_fontinfo info;
    bool ok = false;
};
struct Family { Face f[4]; };  // index: bit0 bold, bit1 italic

class Fonts {
public:
    bool init(std::string& err);   // needs an open window (GL context)
    void shutdown();
    bool toggleFamily();           // serif <-> sans, false if only one found
    bool isSans() const { return cur == 1; }
    bool hasSans() const { return have[1]; }
    int rawFamily() const { return cur; }
    void rawFamily(int f) { if (have[f]) cur = f; }
    void setSans(bool s) { if (have[s ? 1 : 0]) cur = s ? 1 : 0; }

    float adv(int style, int px, uint32_t cp);
    float measure(const char* s, size_t n, int style, int px);
    float ascent(int style, int px);
    float descent(int style, int px);   // positive number
    void draw(const char* s, size_t n, float x, float baseline, int style, int px, Color c);
    void flush();                       // submit pending quads

private:
    static const int AW = 2048, AH = 1024;
    Texture2D tex{};
    Family fam[2];
    bool have[2] = {false, false};
    int cur = 0;
    unsigned char lut[256];
    std::unordered_map<uint64_t, Glyph> map;
    int penX = 1, penY = 1, rowH = 0;

    Face* face(int style);
    Glyph& glyph(int style, int px, uint32_t cp);
    void raster(Glyph& g, int style, int px, uint32_t cp);
    void resetAtlas();
};
