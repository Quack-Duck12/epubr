// TrueType text: lazy glyph rasterization into one GPU atlas, batched quads via rlgl.
//
// Two kinds of faces share the same rasterizer and the same atlas:
//  * the reader's own families (serif / sans, loaded from system fonts at start), and
//  * "book families": fonts embedded in the open EPUB and declared by its @font-face rules. They are registered by
//    the chapter parser, addressed by a small 1-based id (0 = the reader's own font) and dropped with clearBookFonts().
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "raylib.h"
#include "stb_truetype.h"

struct Glyph {
    float adv = 0;
    int16_t x0 = 0, y0 = 0;
    uint16_t w = 0, h = 0;
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    bool loaded = false, has = false;
    bool fb = false;  // drawn from the reader's font because the embedded face has no glyph for this character
};

struct Face {
    std::vector<unsigned char> data;
    stbtt_fontinfo info;
    bool ok = false;
    int ttc = 0;   // which font of a .ttc collection this face is
};
struct Family { Face f[4]; };  // index: bit0 bold, bit1 italic

// One @font-face face of the open book.
struct BookFaceSpec {
    std::string family;          // lower-case family name from the stylesheet
    int wlo = 400, whi = 400;    // font-weight (a range for variable fonts)
    bool italic = false;
    std::string key;             // identity of the declaration, so a face is only loaded once
    int ttcIndex = 0;            // font number inside a .ttc/.otc collection
};

// Turns raw font file bytes into a TrueType/OpenType (sfnt) buffer stb_truetype can read: plain TTF/OTF/TTC pass
// through, WOFF is unpacked, WOFF2, EOT and anything else is refused with a reason in err.
bool decodeFontData(std::vector<unsigned char>& data, std::string& err);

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

    // bf: book family id (0 = the reader's serif/sans). Measuring and drawing resolve the face the same way.
    float adv(int style, int px, uint32_t cp, int bf = 0);
    float measure(const char* s, size_t n, int style, int px, int bf = 0);
    float ascent(int style, int px, int bf = 0);
    float descent(int style, int px, int bf = 0);   // positive number
    void draw(const char* s, size_t n, float x, float baseline, int style, int px, Color c, int bf = 0);
    void flush();                       // submit pending quads

    // ---- fonts embedded in the open book
    bool hasBookFace(const std::string& key) const { return bookKeys.count(key) != 0; }
    // Decodes, validates and registers one face. data is consumed. False (reason in err) if the font is unusable;
    // the key is remembered either way so a bad font is not retried for every chapter.
    bool addBookFace(const BookFaceSpec& spec, std::vector<unsigned char>&& data, std::string& err);
    void noteBookFaceFailed(const std::string& key) { bookKeys.insert(key); }
    int bookFamily(const std::string& lowerName) const;   // id (>= 1) of a registered family, 0 if none
    // for diagnostics: how often text asked for each registered family
    struct BookFamInfo { std::string name; size_t faces = 0, requests = 0, runs = 0; std::string origin; };   // origin: "" = embedded in the book
    std::vector<BookFamInfo> bookFamilies() const;
    void setBookFamilyOrigin(int id, const std::string& origin);   // not embedded: found among installed fonts / epubr's folders
    size_t noteBookRequest(int id);                        // a CSS font-family resolved to this family; returns the running count
    void noteBookRuns(int id, size_t n);                   // n text runs of a parsed chapter use this family
    void clearBookFonts();                                 // the book closed: release every embedded face
    size_t bookFaceCount() const { return bookFaces; }
    size_t bookFamilyCount() const { return book.size(); }
    int pickFaceUidForTest(int bf, int style) { return pick(style, bf).uid; }  // for tests: identity of the face used

private:
    static const int AW = 2048, AH = 1024;
    static const int FIRST_BOOK_UID = 8;   // uids 0..7 are the reader's own faces (family * 4 + style)
    Texture2D tex{};
    Family fam[2];
    bool have[2] = {false, false};
    int cur = 0;
    unsigned char lut[256];
    std::unordered_map<uint64_t, Glyph> map;
    int penX = 1, penY = 1, rowH = 0;

    struct BookEntry { std::shared_ptr<Face> face; int uid; int wlo, whi; bool italic; };
    struct BookFam { std::string name; std::vector<BookEntry> e; int pick[4] = {-1, -1, -1, -1}; size_t requests = 0, runs = 0; std::string origin; };
    std::vector<BookFam> book;
    std::unordered_set<std::string> bookKeys;
    std::unordered_map<uint64_t, std::vector<std::shared_ptr<Face>>> bookByHash;  // identical files are loaded once
    int nextUid = FIRST_BOOK_UID;
    size_t bookFaces = 0, bookBytes = 0;

    struct Pick { Face* f; int uid; };
    Pick pick(int style, int bf);
    Pick readerPick(int style);
    Glyph& glyph(int style, int px, uint32_t cp, int bf);
    void raster(Glyph& g, int style, int px, uint32_t cp, int bf);
    void resetAtlas();
    void repick(BookFam& f);
};
