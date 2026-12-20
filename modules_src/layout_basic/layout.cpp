#include "layout_impl.h"
#include <algorithm>
#include <cmath>
#include "xml.h"

namespace {

// One drawable piece of a word. A small-caps word becomes several pieces that must not be split across lines
// (only the first piece of a word has cb, "can break before").
struct Tk {
    uint32_t off;
    uint16_t len;
    uint8_t st;
    uint16_t px;
    float w;
    bool sp, brk, cb;
    int link;
    uint16_t fam;
};

float measureTok(const EpubrMeasure& F, const char* s, size_t n, int st, int px, int fam) {
    if (st & ST_UC) {
        std::string u = mapCase(s, n, 1);
        return F.width(F.user, u.data(), u.size(), st, px, fam);
    }
    return F.width(F.user, s, n, st, px, fam);
}
float advTok(const EpubrMeasure& F, int st, int px, uint32_t cp, int fam) { return F.advance(F.user, st, px, (st & ST_UC) ? upperCp(cp) : cp, fam); }

}  // namespace

void layoutChapterImpl(const EpubrMeasure& F, const Chapter& ch, const LayoutIn& in, const ImgDims& dims, Layout& L) {
    L.clear();
    float y = in.padTop, gapAfter = 0;
    std::vector<Tk> toks;
    std::vector<float> gw;
    auto rpx = [&](float scale) { return std::clamp((int)std::lround(in.px * scale), 6, std::max(8, in.px * 6)); };

    for (const Block& b : ch.blocks) {
        float indent = std::max(0.0f, b.leftEm * in.px + b.leftFrac * in.width);
        float rightIn = std::max(0.0f, b.rightEm * in.px + b.rightFrac * in.width);
        float avail = std::max(in.width - indent - rightIn, in.px * 4.0f);
        float before = b.before * in.px + (b.pageBreak ? in.px * 2.0f : 0.0f);

        // ---- images and rules
        if (b.kind == Block::Image) {
            int iw, ih;
            if (!dims || !dims(b.img, iw, ih) || iw <= 0 || ih <= 0) { L.blockY.push_back(y); continue; }
            float s = std::min({avail / iw, in.maxImgH / ih, in.imgCap});
            if (b.imgFrac > 0 || b.imgEm > 0) {  // the book asked for a width
                float want = b.imgFrac > 0 ? avail * b.imgFrac : in.px * b.imgEm;
                s = std::min({want / iw, avail / iw, in.maxImgH / ih});
            }
            float w = iw * s, h = ih * s;
            y += std::max({gapAfter, before, in.px * 0.5f});
            L.blockY.push_back(y);
            Line ln{y, h, y + h, 0, 0, 1, (int)L.images.size(), indent + (avail - w) / 2, w};
            L.images.push_back(b.img);
            L.lines.push_back(ln);
            y += h;
            gapAfter = std::max(b.after * in.px, in.px * 0.7f);
            continue;
        }
        if (b.kind == Block::Rule) {
            y += std::max(gapAfter, before);
            L.blockY.push_back(y);
            L.lines.push_back(Line{y, (float)in.px, y + in.px * 0.5f, 0, 0, 2, -1, in.width * 0.3f, in.width * 0.4f});
            y += in.px;
            gapAfter = b.after * in.px;
            continue;
        }

        // ---- text blocks
        int bpx = rpx(b.scale);
        float firstPx = std::max(b.firstEm * in.px + b.firstFrac * in.width, -indent);
        toks.clear();

        auto addPiece = [&](const char* s, const char* p, int st, int px, bool sp, int link, bool cb, uint16_t fam) {
            float w = measureTok(F, s, p - s, st, px, fam);
            if (w <= avail) {
                toks.push_back({(uint32_t)L.pool.size(), (uint16_t)(p - s), (uint8_t)st, (uint16_t)px, w, sp, false, cb, link, fam});
                L.pool.append(s, p - s);
                return;
            }
            const char* q = s;  // overlong: split by glyph
            bool first = true;
            while (q < p) {
                const char* c0 = q;
                float cw = 0;
                while (q < p) {
                    const char* nx = q;
                    uint32_t cp = u8next(nx, p);
                    float a = advTok(F, st, px, cp, fam);
                    if (cw + a > avail && q > c0) break;
                    cw += a; q = nx;
                }
                toks.push_back({(uint32_t)L.pool.size(), (uint16_t)(q - c0), (uint8_t)st, (uint16_t)px, cw, first ? sp : false, false, first ? cb : true, link, fam});
                L.pool.append(c0, q - c0);
                first = false;
            }
        };

        bool sp = false;
        for (const Run& r : b.runs) {
            int px = rpx(r.scale);
            int st = r.st & ~ST_SC;
            bool sc = (r.st & ST_SC) != 0;
            const char* p = r.text.data();
            const char* e = p + r.text.size();
            while (p < e) {
                char c = *p;
                if (c == ' ' || c == '\t') { sp = true; ++p; continue; }
                if (c == '\n') { toks.push_back({0, 0, 0, (uint16_t)px, 0, false, true, true, -1, r.fam}); sp = false; ++p; continue; }
                const char* s = p;
                while (p < e && *p != ' ' && *p != '\t' && *p != '\n') ++p;
                if (!sc) addPiece(s, p, st, px, sp, r.link, true, r.fam);
                else {  // small caps: lowercase letters become capitals at a smaller size
                    int spx = std::max(6, (int)std::lround(px * 0.8));
                    const char* q = s;
                    bool firstPiece = true;
                    while (q < p) {
                        const char* a = q;
                        const char* nx = q;
                        bool low = isLowerCp(u8next(nx, p));
                        q = nx;
                        while (q < p) {
                            nx = q;
                            if (isLowerCp(u8next(nx, p)) != low) break;
                            q = nx;
                        }
                        addPiece(a, q, low ? (st | ST_UC) : st, low ? spx : px, firstPiece ? sp : false, r.link, firstPiece, r.fam);
                        firstPiece = false;
                    }
                }
                sp = false;
            }
        }

        y += std::max(gapAfter, before);
        L.blockY.push_back(y);
        if (toks.empty()) { gapAfter = 0; continue; }

        // the line height follows the largest text in the block; spaces follow the main text size
        int maxPx = 0, domPx = 0;
        uint16_t maxFam = 0, domFam = 0;  // the book font of the largest text, and of the main text
        for (const Tk& t : toks) {
            if (t.brk) continue;
            if (t.px > maxPx) { maxPx = t.px; maxFam = t.fam; }
            if (!domPx && !(t.st & (ST_SUP | ST_SUB))) { domPx = t.px; domFam = t.fam; }
        }
        if (!maxPx) maxPx = bpx;
        if (!domPx) { domPx = maxPx; domFam = maxFam; }
        float lineH = maxPx * ((in.bookLines && b.lineMul > 0) ? b.lineMul : in.spacing);
        float spW = F.advance(F.user, 0, domPx, ' ', domFam);
        float asc = F.ascent(F.user, 0, maxPx, maxFam), desc = F.descent(F.user, 0, maxPx, maxFam);
        float baseOff = (lineH - (asc + desc)) / 2 + asc;

        int mode = 0;  // 0 left, 2 center, 3 right
        bool justify = false;
        if (b.align == 2) mode = 2;
        else if (b.align == 3) mode = 3;
        else if (b.align == 4) justify = in.align != 2 && b.kind != Block::Pre;           // the book asks for it; "Left" overrides
        else if (b.align == 0 || b.align == 1) justify = in.align == 1 && b.kind == Block::Para;  // only when the reader forces it

        // width of each unbreakable group (a word, or the pieces of a small-caps word)
        gw.assign(toks.size(), 0.0f);
        for (size_t j = toks.size(); j-- > 0;) gw[j] = toks[j].w + ((j + 1 < toks.size() && !toks[j + 1].cb && !toks[j + 1].brk) ? gw[j + 1] : 0.0f);

        int lineNo = 0;
        auto emit = [&](size_t a, size_t z, bool allowJustify) {
            bool firstLine = lineNo == 0;
            float la = firstLine ? avail - firstPx : avail;
            float lw = 0;
            int gaps = 0;
            for (size_t k = a; k < z; ++k) {
                if (k > a && toks[k].sp) { lw += spW; ++gaps; }
                lw += toks[k].w;
            }
            float x = 0, extra = 0;
            if (mode == 2) x = std::max(0.0f, (la - lw) / 2);
            else if (mode == 3) x = std::max(0.0f, la - lw);
            else if (allowJustify && justify && gaps > 0) {
                float e = (la - lw) / gaps;
                if (e > 0 && e <= spW * 1.8f) extra = e;
            }
            float x0 = indent + (firstLine ? firstPx : 0.0f);
            uint32_t w0 = (uint32_t)L.words.size();
            for (size_t k = a; k < z; ++k) {
                if (k > a && toks[k].sp) x += spW + extra;
                L.words.push_back({x0 + x, toks[k].off, toks[k].len, toks[k].st, toks[k].px, toks[k].link, toks[k].fam});
                x += toks[k].w;
            }
            L.lines.push_back(Line{y, lineH, y + baseOff, w0, (uint16_t)(z - a), 0, -1, 0, 0});
            y += lineH;
            ++lineNo;
        };

        size_t ls = 0;
        float w = 0;
        for (size_t j = 0; j < toks.size(); ++j) {
            const Tk& t = toks[j];
            if (t.brk) { emit(ls, j, false); ls = j + 1; w = 0; continue; }
            if (!t.cb) continue;  // belongs to the group started before it; its width is already counted
            float la = lineNo == 0 ? avail - firstPx : avail;
            float need = (j > ls && t.sp ? spW : 0) + gw[j];
            if (j > ls && w + need > la) { emit(ls, j, true); ls = j; w = gw[j]; }
            else w += need;
        }
        if (ls < toks.size()) emit(ls, toks.size(), false);
        gapAfter = b.after * in.px;
    }
    L.height = y + in.padBottom;
}
