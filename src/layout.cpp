#include "layout.h"
#include <algorithm>
#include <cmath>
#include "xml.h"

namespace {
struct Tk { uint32_t off; uint16_t len; uint8_t st; float w; bool sp, brk; int link = -1; };
}

void layoutChapter(Fonts& F, const Chapter& ch, const LayoutIn& in, const ImgDims& dims, Layout& L) {
    L.clear();
    float y = in.padTop, gapAfter = 0;
    std::vector<Tk> toks;

    for (const Block& b : ch.blocks) {
        // ---- images and rules
        if (b.kind == Block::Image) {
            int iw, ih;
            if (!dims || !dims(b.img, iw, ih) || iw <= 0 || ih <= 0) { L.blockY.push_back(y); continue; }
            float s = std::min({in.width / iw, in.maxImgH / ih, in.imgCap});
            float w = iw * s, h = ih * s;
            y += std::max(gapAfter, in.px * 0.5f);
            L.blockY.push_back(y);
            Line ln{y, h, y + h, 0, 0, 1, (int)L.images.size(), (in.width - w) / 2, w};
            L.images.push_back(b.img);
            L.lines.push_back(ln);
            y += h;
            gapAfter = in.px * 0.7f;
            continue;
        }
        if (b.kind == Block::Rule) {
            y += std::max(gapAfter, in.px * 0.5f);
            L.blockY.push_back(y);
            L.lines.push_back(Line{y, (float)in.px, y + in.px * 0.5f, 0, 0, 2, -1, in.width * 0.3f, in.width * 0.4f});
            y += in.px;
            gapAfter = in.px * 0.5f;
            continue;
        }

        // ---- text blocks
        static const float HS[7] = {1, 1.7f, 1.45f, 1.25f, 1.12f, 1.0f, 1.0f};
        bool head = b.kind == Block::Heading;
        int px = head ? (int)std::lround(in.px * HS[std::min<int>(b.level, 6)]) : in.px;
        float gapBefore = head ? px * 0.9f : 0;
        float indent = b.indent * in.px * 1.6f;
        float avail = std::max(in.width - indent, in.px * 4.0f);
        float lineH = px * in.spacing;

        toks.clear();
        bool sp = false;
        for (const Run& r : b.runs) {
            int st = r.st | (head ? ST_BOLD : 0);
            const char* p = r.text.data();
            const char* e = p + r.text.size();
            while (p < e) {
                char c = *p;
                if (c == ' ' || c == '\t') { sp = true; ++p; continue; }
                if (c == '\n') { toks.push_back({0, 0, 0, 0, false, true}); sp = false; ++p; continue; }
                const char* s = p;
                while (p < e && *p != ' ' && *p != '\t' && *p != '\n') ++p;
                float w = F.measure(s, p - s, st, px);
                if (w <= avail) {
                    toks.push_back({(uint32_t)L.pool.size(), (uint16_t)(p - s), (uint8_t)st, w, sp, false, r.link});
                    L.pool.append(s, p - s);
                } else {  // overlong word: split by glyph
                    const char* q = s;
                    bool first = true;
                    while (q < p) {
                        const char* c0 = q;
                        float cw = 0;
                        while (q < p) {
                            const char* nx = q;
                            uint32_t cp = u8next(nx, p);
                            float a = F.adv(st, px, cp);
                            if (cw + a > avail && q > c0) break;
                            cw += a; q = nx;
                        }
                        toks.push_back({(uint32_t)L.pool.size(), (uint16_t)(q - c0), (uint8_t)st, cw, first ? sp : false, false, r.link});
                        L.pool.append(c0, q - c0);
                        first = false;
                    }
                }
                sp = false;
            }
        }

        y += std::max(gapAfter, gapBefore);
        L.blockY.push_back(y);
        if (toks.empty()) { gapAfter = 0; continue; }

        float spW = F.adv(0, px, ' ');
        float asc = F.ascent(head ? ST_BOLD : 0, px), desc = F.descent(head ? ST_BOLD : 0, px);
        float baseOff = (lineH - (asc + desc)) / 2 + asc;
        bool justify = in.justify && b.kind == Block::Para && !b.center;

        auto emit = [&](size_t a, size_t z, bool allowJustify) {
            float lw = 0;
            int gaps = 0;
            for (size_t k = a; k < z; ++k) {
                if (k > a && toks[k].sp) { lw += spW; ++gaps; }
                lw += toks[k].w;
            }
            float x = 0, extra = 0;
            if (b.center) x = std::max(0.0f, (avail - lw) / 2);
            else if (allowJustify && justify && gaps > 0) {
                float e = (avail - lw) / gaps;
                if (e > 0 && e <= spW * 1.2f) extra = e;
            }
            uint32_t w0 = (uint32_t)L.words.size();
            for (size_t k = a; k < z; ++k) {
                if (k > a && toks[k].sp) x += spW + extra;
                L.words.push_back({indent + x, toks[k].off, toks[k].len, toks[k].st, (uint16_t)px, toks[k].link});
                x += toks[k].w;
            }
            L.lines.push_back(Line{y, lineH, y + baseOff, w0, (uint16_t)(z - a), 0, -1, 0, 0});
            y += lineH;
        };

        size_t ls = 0;
        float w = 0;
        for (size_t j = 0; j < toks.size(); ++j) {
            const Tk& t = toks[j];
            if (t.brk) { emit(ls, j, false); ls = j + 1; w = 0; continue; }
            float need = (j > ls && t.sp ? spW : 0) + t.w;
            if (j > ls && w + need > avail) { emit(ls, j, true); ls = j; w = t.w; }
            else w += need;
        }
        if (ls < toks.size()) emit(ls, toks.size(), false);
        gapAfter = b.tight ? px * 0.2f : px * 0.7f;
    }
    L.height = y + in.padBottom;
}
