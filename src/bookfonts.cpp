#include "bookfonts.h"
#include <cctype>
#include <cstring>
#include <functional>
#include "log.h"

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

}  // namespace

void attach(DocEnv& env, Epub* book, Fonts& fonts, const bool* enabled) {
    env.fontFace = [book, &fonts, enabled](const FontFaceDecl& d) {
        if (book && enabled && *enabled) registerFace(d, *book, fonts);
    };
    env.fontFamily = [&fonts, enabled](const std::string& name) { return enabled && *enabled ? fonts.bookFamily(name) : 0; };
}

}  // namespace bookfonts
