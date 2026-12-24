#define STB_TRUETYPE_IMPLEMENTATION
#include "font.h"
#include "locations.h"
#include "pathutil.h"
#include "xml.h"
#include "rlgl.h"
#include "miniz.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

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

    std::string win = "C:/Windows/Fonts/";
    if (const char* w = getenv("WINDIR")) { win = w; for (auto& c : win) if (c == '\\') c = '/'; win += "/Fonts/"; }

    std::vector<Set> serif, sans;
    { std::string ef = pu::getenvUtf8("EPUBR_FONT"); if (!ef.empty()) serif.push_back({ef, "", "", ""}); }
    for (auto& d : loc::resourceDirs("fonts")) add(serif, d.path + "/", "serif-regular.ttf", "serif-bold.ttf", "serif-italic.ttf", "serif-bolditalic.ttf");   // next to the program, per-user, system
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

    for (auto& d : loc::resourceDirs("fonts")) add(sans, d.path + "/", "sans-regular.ttf", "sans-bold.ttf", "sans-italic.ttf", "sans-bolditalic.ttf");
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
    clearBookFonts();
    if (tex.id) UnloadTexture(tex);
    tex = Texture2D{};
}

bool Fonts::toggleFamily() {
    int n = 1 - cur;
    if (!have[n]) return false;
    cur = n;
    return true;
}

// ------------------------------------------------------------------ font file formats
namespace {

uint32_t be32(const unsigned char* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
uint16_t be16(const unsigned char* p) { return (uint16_t)((p[0] << 8) | p[1]); }
void put32(unsigned char* p, uint32_t v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
void put16(unsigned char* p, uint32_t v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }

const uint32_t TAG_WOFF = 0x774F4646, TAG_WOF2 = 0x774F4632, TAG_OTTO = 0x4F54544F, TAG_TRUE = 0x74727565, TAG_TTCF = 0x74746366;
const size_t MAX_FONT_BYTES = 64u * 1024 * 1024;  // one face
const size_t MAX_BOOK_FONT_BYTES = 256u * 1024 * 1024;  // all faces of one book
const size_t MAX_BOOK_FACES = 256;

// WOFF 1.0 is an sfnt whose tables are individually zlib-compressed. miniz (already in the program for the EPUB zip)
// inflates them; every offset and length is checked, since the file comes from the book.
bool woffToSfnt(const std::vector<unsigned char>& in, std::vector<unsigned char>& out, std::string& err) {
    if (in.size() < 44) { err = "truncated WOFF header"; return false; }
    const unsigned char* d = in.data();
    uint32_t flavor = be32(d + 4), length = be32(d + 8), total = be32(d + 16);
    unsigned n = be16(d + 12);
    if (length > in.size() || n == 0 || n > 64) { err = "damaged WOFF header"; return false; }
    if (total < 12 + 16u * n || total > MAX_FONT_BYTES) { err = "implausible WOFF size"; return false; }
    if (in.size() < 44 + 20u * n) { err = "truncated WOFF table directory"; return false; }
    struct T { uint32_t tag, off, comp, orig; };
    std::vector<T> tabs(n);
    uint64_t sum = 12 + 16ull * n;
    for (unsigned i = 0; i < n; ++i) {
        const unsigned char* e = d + 44 + 20 * i;
        tabs[i] = {be32(e), be32(e + 4), be32(e + 8), be32(e + 12)};
        if ((uint64_t)tabs[i].off + tabs[i].comp > in.size() || tabs[i].comp > tabs[i].orig) { err = "damaged WOFF table"; return false; }
        sum += ((uint64_t)tabs[i].orig + 3) & ~3ull;
        if (sum > MAX_FONT_BYTES) { err = "implausible WOFF size"; return false; }
    }
    out.assign((size_t)sum, 0);
    unsigned sel = 0;
    while ((2u << sel) <= n) ++sel;
    unsigned searchRange = 16u << sel;
    put32(out.data(), flavor);
    put16(out.data() + 4, n);
    put16(out.data() + 6, searchRange);
    put16(out.data() + 8, sel);
    put16(out.data() + 10, 16 * n - searchRange);
    size_t pos = 12 + 16 * (size_t)n;
    for (unsigned i = 0; i < n; ++i) {
        const T& t = tabs[i];
        unsigned char* dst = out.data() + pos;
        if (t.comp == t.orig) memcpy(dst, d + t.off, t.orig);
        else {
            mz_ulong got = t.orig;
            if (mz_uncompress(dst, &got, d + t.off, t.comp) != MZ_OK || got != t.orig) { err = "a WOFF table does not decompress"; return false; }
        }
        unsigned char* ent = out.data() + 12 + 16 * i;
        put32(ent, t.tag);
        put32(ent + 4, 0);  // checksum: stb_truetype does not verify it
        put32(ent + 8, (uint32_t)pos);
        put32(ent + 12, t.orig);
        pos += ((size_t)t.orig + 3) & ~(size_t)3;
    }
    return true;
}

uint64_t fnv(const std::vector<unsigned char>& v) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : v) { h ^= c; h *= 1099511628211ull; }
    return h ^ ((uint64_t)v.size() << 1);
}

// 1 (lightest) .. 9 weights: how far a face is from the wanted weight, 400 for regular and 700 for bold
int weightDistance(int lo, int hi, int want) {
    int w = std::clamp(want, lo, hi);
    return std::abs(w - want);
}

// stb_truetype trusts the font file. Before handing it a book's font, check that the table directory and the tables
// that glyph lookups index into lie inside the file, so a truncated or corrupt font is refused instead of read past
// its end. (This is a sanity check, not a guarantee against a deliberately crafted font.)
bool sfntSane(const std::vector<unsigned char>& v, size_t off, std::string& err) {
    const unsigned char* d = v.data();
    size_t N = v.size();
    if (off + 12 > N) { err = "truncated font header"; return false; }
    unsigned n = be16(d + off + 4);
    if (n == 0 || n > 512 || off + 12 + 16ull * n > N) { err = "damaged font table directory"; return false; }
    struct Span { uint32_t off = 0, len = 0; bool has = false; } glyf, loca, head, maxp, hhea, hmtx, cmap;
    for (unsigned i = 0; i < n; ++i) {
        const unsigned char* e = d + off + 12 + 16 * i;
        uint32_t tag = be32(e), o = be32(e + 8), l = be32(e + 12);
        if ((uint64_t)o + l > N) { err = "a font table lies outside the file"; return false; }
        Span* sp = tag == 0x676C7966 ? &glyf : tag == 0x6C6F6361 ? &loca : tag == 0x68656164 ? &head : tag == 0x6D617870 ? &maxp
                 : tag == 0x68686561 ? &hhea : tag == 0x686D7478 ? &hmtx : tag == 0x636D6170 ? &cmap : nullptr;
        if (sp) *sp = Span{o, l, true};
    }
    if (!cmap.has || !head.has || !hhea.has || !hmtx.has || cmap.len < 4 || head.len < 54 || hhea.len < 36) { err = "required font tables are missing"; return false; }
    unsigned numH = be16(d + hhea.off + 34);
    if (numH == 0 || (uint64_t)numH * 4 > hmtx.len) { err = "the font's metrics table is truncated"; return false; }
    if (glyf.has) {  // TrueType outlines: every glyph offset must fall inside the glyf table
        if (!loca.has || !maxp.has || maxp.len < 6) { err = "required font tables are missing"; return false; }
        int fmt = (int16_t)be16(d + head.off + 50);
        unsigned ng = be16(d + maxp.off + 4);
        size_t es = fmt == 0 ? 2 : 4;
        if ((uint64_t)(ng + 1) * es > loca.len) { err = "the font's glyph index table is truncated"; return false; }
        for (unsigned i = 0; i <= ng; ++i) {
            uint32_t pos = fmt == 0 ? (uint32_t)be16(d + loca.off + 2 * i) * 2u : be32(d + loca.off + 4 * i);
            if (pos > glyf.len) { err = "the font's glyph index points outside its outlines"; return false; }
        }
    }
    return true;
}

}  // namespace

bool decodeFontData(std::vector<unsigned char>& data, std::string& err) {
    if (data.size() < 12) { err = "file too small to be a font"; return false; }
    if (data.size() > MAX_FONT_BYTES) { err = "font file too large"; return false; }
    uint32_t tag = be32(data.data());
    if (tag == TAG_WOFF) {
        std::vector<unsigned char> sfnt;
        if (!woffToSfnt(data, sfnt, err)) return false;
        data.swap(sfnt);
        return true;
    }
    if (tag == TAG_WOF2) { err = "WOFF2 fonts are not supported (add a .ttf, .otf or .woff source to the stylesheet)"; return false; }
    if (data.size() > 36 && data[34] == 0x4C && data[35] == 0x50) { err = "Embedded OpenType (.eot) fonts are not supported"; return false; }
    if (tag == 0x00010000 || tag == TAG_TRUE || tag == TAG_OTTO || tag == TAG_TTCF) return true;
    err = "not a TrueType, OpenType or WOFF font";
    return false;
}

// ------------------------------------------------------------------ book fonts
// Which of the four style slots (bit0 bold, bit1 italic) a family answers with. Slots that no face covers borrow the
// closest face, in the order a browser would: a style match comes first, then the weight.
void Fonts::repick(BookFam& f) {
    static const int ORDER[4][4] = {{0, 1, 2, 3}, {1, 0, 3, 2}, {2, 3, 0, 1}, {3, 2, 1, 0}};  // regular, bold, italic, bold-italic
    int best[4];
    for (int slot = 0; slot < 4; ++slot) {
        bool wantBold = slot & 1, wantItalic = (slot & 2) != 0;
        int bi = -1, bd = 1 << 30;
        for (size_t i = 0; i < f.e.size(); ++i) {
            const BookEntry& e = f.e[i];
            if (e.italic != wantItalic) continue;
            if (wantBold ? e.whi < 600 : e.wlo > 500) continue;  // a face covers "bold" from 600 up, "regular" up to 500
            int dist = weightDistance(e.wlo, e.whi, wantBold ? 700 : 400);
            if (dist < bd) { bd = dist; bi = (int)i; }
        }
        best[slot] = bi;
    }
    for (int slot = 0; slot < 4; ++slot) {
        f.pick[slot] = -1;
        for (int k = 0; k < 4 && f.pick[slot] < 0; ++k) f.pick[slot] = best[ORDER[slot][k]];
    }
}

bool Fonts::addBookFace(const BookFaceSpec& spec, std::vector<unsigned char>&& raw, std::string& err) {
    bookKeys.insert(spec.key);
    std::vector<unsigned char> data(std::move(raw));
    if (bookFaces >= MAX_BOOK_FACES) { err = "too many embedded fonts in this book"; return false; }
    if (bookBytes + data.size() > MAX_BOOK_FONT_BYTES) { err = "the book's embedded fonts are too large"; return false; }
    if (!decodeFontData(data, err)) return false;

    // an identical file already loaded (declared under several families or weights) is shared, not loaded again
    uint64_t h = fnv(data);
    std::shared_ptr<Face> face;
    auto& same = bookByHash[h];
    for (auto& f : same) if (f->ttc == spec.ttcIndex && f->data == data) { face = f; break; }
    int uid = -1;
    if (!face) {
        face = std::make_shared<Face>();
        face->data = std::move(data);
        if (face->data.size() < 16) { err = "file too small to be a font"; return false; }
        int off = stbtt_GetFontOffsetForIndex(face->data.data(), spec.ttcIndex);
        face->ttc = spec.ttcIndex;
        if (off < 0) { err = "not a usable TrueType/OpenType font"; return false; }
        if (!sfntSane(face->data, (size_t)off, err)) return false;
        face->ok = stbtt_InitFont(&face->info, face->data.data(), off) != 0;
        if (!face->ok) { err = "not a usable TrueType/OpenType font (damaged, or a format stb_truetype cannot read)"; return false; }
        if (!stbtt_FindGlyphIndex(&face->info, ' ') && !stbtt_FindGlyphIndex(&face->info, 'a') && !stbtt_FindGlyphIndex(&face->info, 'A')) {
            err = "the font has no Unicode character map for ordinary text";
            return false;
        }
        bookBytes += face->data.size();
        ++bookFaces;
        same.push_back(face);
        uid = nextUid++;
    } else {
        for (auto& f : book) for (auto& e : f.e) if (e.face == face) uid = e.uid;
        if (uid < 0) uid = nextUid++;
    }
    BookFam* bf = nullptr;
    for (auto& f : book) if (f.name == spec.family) { bf = &f; break; }
    if (!bf) { book.push_back(BookFam{}); bf = &book.back(); bf->name = spec.family; }
    bf->e.push_back(BookEntry{face, uid, std::clamp(std::min(spec.wlo, spec.whi), 1, 1000), std::clamp(std::max(spec.wlo, spec.whi), 1, 1000), spec.italic});
    repick(*bf);
    return true;
}

std::vector<Fonts::BookFamInfo> Fonts::bookFamilies() const {
    std::vector<BookFamInfo> v;
    for (auto& f : book) v.push_back(BookFamInfo{f.name, f.e.size(), f.requests, f.runs, f.origin});
    return v;
}
void Fonts::setBookFamilyOrigin(int id, const std::string& origin) { if (id >= 1 && id <= (int)book.size()) book[id - 1].origin = origin; }
size_t Fonts::noteBookRequest(int id) { return (id >= 1 && id <= (int)book.size()) ? ++book[id - 1].requests : 0; }
void Fonts::noteBookRuns(int id, size_t n) { if (id >= 1 && id <= (int)book.size()) book[id - 1].runs += n; }

int Fonts::bookFamily(const std::string& lowerName) const {
    for (size_t i = 0; i < book.size(); ++i) if (book[i].name == lowerName) return (int)i + 1;
    return 0;
}

void Fonts::clearBookFonts() {
    if (book.empty() && bookKeys.empty()) return;
    flush();  // quads already queued only hold coordinates, but keep the batch tidy before faces go away
    for (auto it = map.begin(); it != map.end();) {
        int uid = (int)((it->first >> 27) & 0xFFFF);
        if (uid >= FIRST_BOOK_UID) it = map.erase(it);
        else ++it;
    }
    book.clear();
    bookKeys.clear();
    bookByHash.clear();
    nextUid = FIRST_BOOK_UID;
    bookFaces = bookBytes = 0;
}

// ------------------------------------------------------------------ face selection and glyphs
Fonts::Pick Fonts::readerPick(int style) {
    Family& f = fam[cur];
    int s = style & 3;
    return Pick{f.f[s].ok ? &f.f[s] : &f.f[0], cur * 4 + s};
}

Fonts::Pick Fonts::pick(int style, int bf) {
    if (bf > 0 && bf <= (int)book.size()) {
        BookFam& b = book[bf - 1];
        int i = b.pick[style & 3];
        if (i >= 0) return Pick{b.e[i].face.get(), b.e[i].uid};
    }
    return readerPick(style);
}

// The key holds the character, the face (uid), whether the serif or the sans family is active (an embedded face may
// borrow glyphs from it) and the pixel size.
static uint64_t glyphKey(uint32_t cp, int uid, int cur, int px) {
    return ((uint64_t)cp << 43) | ((uint64_t)(uid & 0xFFFF) << 27) | ((uint64_t)(cur & 1) << 26) | (uint64_t)(px & 0x3FFFFFF);
}

Glyph& Fonts::glyph(int style, int px, uint32_t cp, int bf) {
    if (cp == 0xA0 || cp == 0x2009 || cp == 0x2002 || cp == 0x2003) cp = ' ';
    Pick p = pick(style, bf);
    uint64_t key = glyphKey(cp, p.uid, cur, px);
    auto it = map.find(key);
    if (it != map.end()) return it->second;
    Glyph g;
    Face* f = p.f;
    if (cp == 0xAD || (cp >= 0x200B && cp <= 0x200F) || cp == 0xFEFF) {
        g.loaded = true;  // zero width
    } else {
        int gi = stbtt_FindGlyphIndex(&f->info, (int)cp);
        if (!gi && p.uid >= FIRST_BOOK_UID) {  // the embedded font lacks this character: use the reader's font for it
            Pick r = readerPick(style);
            int rg = stbtt_FindGlyphIndex(&r.f->info, (int)cp);
            if (rg) { f = r.f; gi = rg; g.fb = true; }
        }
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

float Fonts::adv(int style, int px, uint32_t cp, int bf) { return glyph(style, px, cp, bf).adv; }

float Fonts::measure(const char* s, size_t n, int style, int px, int bf) {
    float w = 0;
    const char* e = s + n;
    while (s < e) w += glyph(style, px, u8next(s, e), bf).adv;
    return w;
}

float Fonts::ascent(int style, int px, int bf) {
    Face* f = pick(style, bf).f;
    int a, d, g;
    stbtt_GetFontVMetrics(&f->info, &a, &d, &g);
    return a * stbtt_ScaleForMappingEmToPixels(&f->info, (float)px);
}

float Fonts::descent(int style, int px, int bf) {
    Face* f = pick(style, bf).f;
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

void Fonts::raster(Glyph& g, int style, int px, uint32_t cp, int bf) {
    g.loaded = true;
    if (!g.has) return;
    if (cp == 0xA0 || cp == 0x2009 || cp == 0x2002 || cp == 0x2003) cp = ' ';
    Face* f = g.fb ? readerPick(style).f : pick(style, bf).f;  // the same face glyph() measured with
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

void Fonts::draw(const char* s, size_t n, float x, float baseline, int style, int px, Color c, int bf) {
    const char* e = s + n;
    float by = std::floor(baseline + 0.5f);
    bool started = false;
    while (s < e) {
        uint32_t cp = u8next(s, e);
        Glyph* g = &glyph(style, px, cp, bf);
        if (!g->loaded) {
            if (started) { rlEnd(); rlSetTexture(0); started = false; }
            raster(*g, style, px, cp, bf);
            g = &glyph(style, px, cp, bf);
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
