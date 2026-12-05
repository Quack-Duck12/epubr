#include "bookfonts.h"
#include <cctype>
#include <cstring>
#include <functional>
#include "fontlib.h"
#include "log.h"
#include "pathutil.h"

namespace bookfonts {
namespace {

std::string lowerAscii(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
bool endsWith(const std::string& s, const char* e) {
    size_t n = strlen(e);
    return s.size() > n && s.compare(s.size() - n, n, e) == 0;
}

// The first source that can be read and decoded wins; the rest of the list is the stylesheet's own fallback order.
// Formats stb_truetype cannot read are skipped by name here and refused by content in decodeFontData.
void registerFace(const FontFaceDecl& d, Epub& book, Fonts& fonts) {
    std::string key = d.family + (d.italic ? "|i|" : "|n|") + std::to_string(d.wlo) + "-" + std::to_string(d.whi) + "|";
    for (const FontSrc& s : d.src)
        key += (s.isData ? "data:" + std::to_string(s.bytes.size()) + ":" + std::to_string(std::hash<std::string>{}(s.bytes)) : s.path) + ";";
    if (fonts.hasBookFace(key)) return;

    BookFaceSpec spec{d.family, d.wlo, d.whi, d.italic, key};
    std::string why;
    for (const FontSrc& s : d.src) {
        std::string lp = lowerAscii(s.path);
        if (s.format == "woff2" || endsWith(lp, ".woff2")) { if (why.empty()) why = "WOFF2 is not supported"; continue; }
        if (s.format == "embedded-opentype" || endsWith(lp, ".eot")) { if (why.empty()) why = "Embedded OpenType (.eot) is not supported"; continue; }
        if (s.format == "svg" || endsWith(lp, ".svg")) { if (why.empty()) why = "SVG fonts are not supported"; continue; }
        std::vector<unsigned char> bytes;
        std::string err;
        if (s.isData) bytes.assign(s.bytes.begin(), s.bytes.end());
        else {
            std::string path = book.findFont(s.path);
            if (path.empty()) path = s.path;  // not declared in the manifest: try the archive itself
            std::string raw;
            if (!book.readFont(path, raw, err)) { why = err; continue; }
            bytes.assign(raw.begin(), raw.end());
        }
        if (fonts.addBookFace(spec, std::move(bytes), err)) return;
        why = err;
    }
    fonts.noteBookFaceFailed(key);  // text that asks for this family keeps the reader's own font
    elog::warnOnce("bookfont:" + key, "Embedded font \"" + d.family + "\" not used: " + (why.empty() ? std::string("no usable source") : why));
}

// A family the book does not embed: ask the computer, then epubr's font folders. Looked up once per book (the answer,
// found or not, is remembered in the Fonts registry), and the faces found are registered like embedded ones.
int resolveExternal(const std::string& name, Fonts& fonts, bool sys, bool packed) {
    std::string mark = "extfam|" + name;
    if (fonts.hasBookFace(mark)) return fonts.bookFamily(name);
    fonts.noteBookFaceFailed(mark);
    std::string matched;
    bool fromSys = false;
    std::vector<fontlib::Face> faces = fontlib::find(name, sys, packed, &matched, &fromSys);
    if (faces.empty()) return 0;
    int loaded = 0;
    for (const fontlib::Face& f : faces) {
        std::string key = "ext|" + name + "|" + f.path + "|" + std::to_string(f.ttcIndex);
        if (fonts.hasBookFace(key)) continue;
        std::string err;
        long long sz = pu::fileSize(f.path);
        FILE* fp = (sz > 0 && sz <= 64ll * 1024 * 1024) ? pu::fopenRead(f.path) : nullptr;
        if (!fp) { fonts.noteBookFaceFailed(key); continue; }
        std::vector<unsigned char> bytes((size_t)sz);
        size_t got = fread(bytes.data(), 1, bytes.size(), fp);
        fclose(fp);
        if (got != bytes.size()) { fonts.noteBookFaceFailed(key); continue; }
        BookFaceSpec spec{name, f.weight, f.weight, f.italic, key, f.ttcIndex};
        if (fonts.addBookFace(spec, std::move(bytes), err)) ++loaded;
        else elog::warnOnce("extfont:" + key, "Font file " + f.path + " not used: " + err);
    }
    if (loaded)
        elog::warnOnce("extfam:" + name + (fromSys ? "|s" : "|p"),
                       "Font \"" + name + "\" is not in the book: using " + (matched == name ? std::string("the") : "\"" + matched + "\", a substitute from the") +
                       (fromSys ? " installed fonts" : " epubr font folders"));
    return fonts.bookFamily(name);
}

}  // namespace

void attach(DocEnv& env, Epub* book, Fonts& fonts, const bool* enabled, const bool* useSystem, const bool* usePacked) {
    env.fontFace = [book, &fonts, enabled](const FontFaceDecl& d) {
        if (book && enabled && *enabled) registerFace(d, *book, fonts);
    };
    env.fontFamily = [&fonts, enabled, useSystem, usePacked](const std::string& name) {
        if (!enabled || !*enabled) return 0;
        int id = fonts.bookFamily(name);
        if (id > 0) return id;
        bool sys = useSystem && *useSystem, pk = usePacked && *usePacked;
        return (sys || pk) ? resolveExternal(name, fonts, sys, pk) : 0;
    };
}

}  // namespace bookfonts
