#define STB_TRUETYPE_IMPLEMENTATION
#include "font.h"
#include "pathutil.h"
#include "xml.h"
#include "rlgl.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

bool slurp(const std::string& path, std::vector<unsigned char>& out) {
    FILE* f = pu::fopenRead(path);
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return false; }
    out.resize((size_t)n);
    size_t got = fread(out.data(), 1, (size_t)n, f);
    fclose(f);
    return got == (size_t)n;
}

bool loadFace(const std::string& path, Face& f) {
    if (!slurp(path, f.data)) return false;
    int off = stbtt_GetFontOffsetForIndex(f.data.data(), 0);
    f.ok = off >= 0 && stbtt_InitFont(&f.info, f.data.data(), off);
    if (!f.ok) f.data.clear();
    return f.ok;
}

using Set = std::array<std::string, 4>;

void add(std::vector<Set>& v, const std::string& dir, const char* r, const char* b, const char* i, const char* bi) {
    v.push_back({dir + r, dir + b, dir + i, dir + bi});
}

bool loadFamily(const std::vector<Set>& sets, Family& fam) {
    for (auto& s : sets) {
        if (!loadFace(s[0], fam.f[0])) continue;
        for (int i = 1; i < 4; ++i) loadFace(s[i], fam.f[i]);
        return true;
    }
    return false;
}

}  // namespace

bool Fonts::init(std::string& err) {
    Image img = GenImageColor(AW, AH, BLANK);
    tex = LoadTextureFromImage(img);
    UnloadImage(img);
    if (tex.id == 0) { err = "Cannot create glyph atlas texture"; return false; }
    SetTextureFilter(tex, TEXTURE_FILTER_POINT);
    for (int i = 0; i < 256; ++i) lut[i] = (unsigned char)(std::pow(i / 255.0, 0.8) * 255.0 + 0.5);

    std::string base = pu::exeDir(); if (!base.empty()) base += "/";
    std::string win = "C:/Windows/Fonts/";
    if (const char* w = getenv("WINDIR")) { win = w; for (auto& c : win) if (c == '\\') c = '/'; win += "/Fonts/"; }

    std::vector<Set> serif, sans;
    { std::string ef = pu::getenvUtf8("EPUBR_FONT"); if (!ef.empty()) serif.push_back({ef, "", "", ""}); }
    add(serif, base + "fonts/", "serif-regular.ttf", "serif-bold.ttf", "serif-italic.ttf", "serif-bolditalic.ttf");
    add(serif, win, "georgia.ttf", "georgiab.ttf", "georgiai.ttf", "georgiaz.ttf");
    add(serif, win, "times.ttf", "timesbd.ttf", "timesi.ttf", "timesbi.ttf");
    add(serif, "/usr/share/fonts/truetype/liberation/", "LiberationSerif-Regular.ttf", "LiberationSerif-Bold.ttf", "LiberationSerif-Italic.ttf", "LiberationSerif-BoldItalic.ttf");
    add(serif, "/usr/share/fonts/truetype/liberation2/", "LiberationSerif-Regular.ttf", "LiberationSerif-Bold.ttf", "LiberationSerif-Italic.ttf", "LiberationSerif-BoldItalic.ttf");
    add(serif, "/usr/share/fonts/liberation-serif/", "LiberationSerif-Regular.ttf", "LiberationSerif-Bold.ttf", "LiberationSerif-Italic.ttf", "LiberationSerif-BoldItalic.ttf");
    add(serif, "/usr/share/fonts/liberation/", "LiberationSerif-Regular.ttf", "LiberationSerif-Bold.ttf", "LiberationSerif-Italic.ttf", "LiberationSerif-BoldItalic.ttf");
    add(serif, "/usr/share/fonts/truetype/dejavu/", "DejaVuSerif.ttf", "DejaVuSerif-Bold.ttf", "DejaVuSerif-Italic.ttf", "DejaVuSerif-BoldItalic.ttf");
    add(serif, "/usr/share/fonts/TTF/", "DejaVuSerif.ttf", "DejaVuSerif-Bold.ttf", "DejaVuSerif-Italic.ttf", "DejaVuSerif-BoldItalic.ttf");
    add(serif, "/usr/share/fonts/dejavu/", "DejaVuSerif.ttf", "DejaVuSerif-Bold.ttf", "DejaVuSerif-Italic.ttf", "DejaVuSerif-BoldItalic.ttf");
    add(serif, "/usr/share/fonts/truetype/noto/", "NotoSerif-Regular.ttf", "NotoSerif-Bold.ttf", "NotoSerif-Italic.ttf", "NotoSerif-BoldItalic.ttf");
    add(serif, "/System/Library/Fonts/Supplemental/", "Georgia.ttf", "Georgia Bold.ttf", "Georgia Italic.ttf", "Georgia Bold Italic.ttf");

    add(sans, base + "fonts/", "sans-regular.ttf", "sans-bold.ttf", "sans-italic.ttf", "sans-bolditalic.ttf");
    add(sans, win, "segoeui.ttf", "segoeuib.ttf", "segoeuii.ttf", "segoeuiz.ttf");
    add(sans, win, "arial.ttf", "arialbd.ttf", "ariali.ttf", "arialbi.ttf");
    add(sans, "/usr/share/fonts/truetype/liberation/", "LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf", "LiberationSans-Italic.ttf", "LiberationSans-BoldItalic.ttf");
    add(sans, "/usr/share/fonts/truetype/liberation2/", "LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf", "LiberationSans-Italic.ttf", "LiberationSans-BoldItalic.ttf");
    add(sans, "/usr/share/fonts/liberation-sans/", "LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf", "LiberationSans-Italic.ttf", "LiberationSans-BoldItalic.ttf");
    add(sans, "/usr/share/fonts/liberation/", "LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf", "LiberationSans-Italic.ttf", "LiberationSans-BoldItalic.ttf");
    add(sans, "/usr/share/fonts/truetype/dejavu/", "DejaVuSans.ttf", "DejaVuSans-Bold.ttf", "DejaVuSans-Oblique.ttf", "DejaVuSans-BoldOblique.ttf");
    add(sans, "/usr/share/fonts/TTF/", "DejaVuSans.ttf", "DejaVuSans-Bold.ttf", "DejaVuSans-Oblique.ttf", "DejaVuSans-BoldOblique.ttf");
    add(sans, "/usr/share/fonts/dejavu/", "DejaVuSans.ttf", "DejaVuSans-Bold.ttf", "DejaVuSans-Oblique.ttf", "DejaVuSans-BoldOblique.ttf");
    add(sans, "/usr/share/fonts/truetype/noto/", "NotoSans-Regular.ttf", "NotoSans-Bold.ttf", "NotoSans-Italic.ttf", "NotoSans-BoldItalic.ttf");
    add(sans, "/System/Library/Fonts/Supplemental/", "Arial.ttf", "Arial Bold.ttf", "Arial Italic.ttf", "Arial Bold Italic.ttf");

    have[0] = loadFamily(serif, fam[0]);
    have[1] = loadFamily(sans, fam[1]);
    if (!have[0] && !have[1]) {
        err = "No usable font found. Put serif-regular.ttf (and optionally serif-bold/italic/bolditalic.ttf) "
              "in a fonts/ folder next to the executable, or set EPUBR_FONT=/path/to/font.ttf";
        return false;
    }
    cur = have[0] ? 0 : 1;
    return true;
}

void Fonts::shutdown() {
    if (tex.id) UnloadTexture(tex);
    tex = Texture2D{};
}

bool Fonts::toggleFamily() {
    int n = 1 - cur;
    if (!have[n]) return false;
    cur = n;
    return true;
}

Face* Fonts::face(int style) {
    Family& f = fam[cur];
    return f.f[style & 3].ok ? &f.f[style & 3] : &f.f[0];
}

Glyph& Fonts::glyph(int style, int px, uint32_t cp) {
    if (cp == 0xA0 || cp == 0x2009 || cp == 0x2002 || cp == 0x2003) cp = ' ';
    uint64_t key = ((uint64_t)cp << 32) | ((uint64_t)cur << 28) | ((uint64_t)(style & 3) << 26) | (uint64_t)(px & 0x3FFFFFF);
    auto it = map.find(key);
    if (it != map.end()) return it->second;
    Glyph g;
    Face* f = face(style);
    if (cp == 0xAD || (cp >= 0x200B && cp <= 0x200F) || cp == 0xFEFF) {
        g.loaded = true;  // zero width
    } else {
        int gi = stbtt_FindGlyphIndex(&f->info, (int)cp);
        float sc = stbtt_ScaleForMappingEmToPixels(&f->info, (float)px);
        if (gi) {
            int a, l;
            stbtt_GetGlyphHMetrics(&f->info, gi, &a, &l);
            g.adv = a * sc;
            g.has = true;
        } else {
            g.adv = px * 0.5f;
            g.loaded = true;
        }
    }
    return map.emplace(key, g).first->second;
}

float Fonts::adv(int style, int px, uint32_t cp) { return glyph(style, px, cp).adv; }

float Fonts::measure(const char* s, size_t n, int style, int px) {
    float w = 0;
    const char* e = s + n;
    while (s < e) w += glyph(style, px, u8next(s, e)).adv;
    return w;
}

float Fonts::ascent(int style, int px) {
    Face* f = face(style);
    int a, d, g;
    stbtt_GetFontVMetrics(&f->info, &a, &d, &g);
    return a * stbtt_ScaleForMappingEmToPixels(&f->info, (float)px);
}

float Fonts::descent(int style, int px) {
    Face* f = face(style);
    int a, d, g;
    stbtt_GetFontVMetrics(&f->info, &a, &d, &g);
    return -d * stbtt_ScaleForMappingEmToPixels(&f->info, (float)px);
}

void Fonts::resetAtlas() {
    flush();  // pending quads still reference the old layout
    for (auto& kv : map) if (kv.second.has) kv.second.loaded = false;
    penX = penY = 1;
    rowH = 0;
}

void Fonts::raster(Glyph& g, int style, int px, uint32_t cp) {
    g.loaded = true;
    if (!g.has) return;
    if (cp == 0xA0 || cp == 0x2009 || cp == 0x2002 || cp == 0x2003) cp = ' ';
    Face* f = face(style);
    float sc = stbtt_ScaleForMappingEmToPixels(&f->info, (float)px);
    int gi = stbtt_FindGlyphIndex(&f->info, (int)cp);
    int w, h, xo, yo;
    unsigned char* bm = stbtt_GetGlyphBitmap(&f->info, sc, sc, gi, &w, &h, &xo, &yo);
    if (!bm) return;
    if (w <= 0 || h <= 0 || w > AW / 2 || h > AH / 2) { stbtt_FreeBitmap(bm, nullptr); return; }
    if (penX + w + 1 > AW) { penX = 1; penY += rowH + 1; rowH = 0; }
    if (penY + h + 1 > AH) { resetAtlas(); }
    std::vector<uint32_t> px32((size_t)w * h);
    for (int i = 0; i < w * h; ++i) px32[i] = 0x00FFFFFFu | ((uint32_t)lut[bm[i]] << 24);  // RGBA32 little-endian: A in top byte
    stbtt_FreeBitmap(bm, nullptr);
    UpdateTextureRec(tex, Rectangle{(float)penX, (float)penY, (float)w, (float)h}, px32.data());
    g.x0 = (int16_t)xo; g.y0 = (int16_t)yo; g.w = (uint16_t)w; g.h = (uint16_t)h;
    g.u0 = (float)penX / AW; g.v0 = (float)penY / AH;
    g.u1 = (float)(penX + w) / AW; g.v1 = (float)(penY + h) / AH;
    penX += w + 1;
    if (h > rowH) rowH = h;
}

void Fonts::draw(const char* s, size_t n, float x, float baseline, int style, int px, Color c) {
    const char* e = s + n;
    float by = std::floor(baseline + 0.5f);
    bool started = false;
    while (s < e) {
        uint32_t cp = u8next(s, e);
        Glyph* g = &glyph(style, px, cp);
        if (!g->loaded) {
            if (started) { rlEnd(); rlSetTexture(0); started = false; }
            raster(*g, style, px, cp);
            g = &glyph(style, px, cp);
        }
        if (g->w) {
            if (!started) { rlSetTexture(tex.id); rlBegin(RL_QUADS); rlColor4ub(c.r, c.g, c.b, c.a); started = true; }
            float gx = std::floor(x + 0.5f) + g->x0, gy = by + g->y0;
            float gx1 = gx + g->w, gy1 = gy + g->h;
            rlTexCoord2f(g->u0, g->v0); rlVertex2f(gx, gy);
            rlTexCoord2f(g->u0, g->v1); rlVertex2f(gx, gy1);
            rlTexCoord2f(g->u1, g->v1); rlVertex2f(gx1, gy1);
            rlTexCoord2f(g->u1, g->v0); rlVertex2f(gx1, gy);
        }
        x += g->adv;
    }
    if (started) { rlEnd(); rlSetTexture(0); }
}

void Fonts::flush() { rlDrawRenderBatchActive(); }
