#include "bookfonts.h"
#include <cctype>
#include <cstring>
#include <functional>
#include <map>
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
// Stages, in the order they can fail: [format] unsupported container, [lookup] file not in the archive,
// [restore] read or deobfuscate, [parse] reject by the font parser / registration.
void registerFace(const FontFaceDecl& d, Epub& book, Fonts& fonts) {
    std::string key = d.family + (d.italic ? "|i|" : "|n|") + std::to_string(d.wlo) + "-" + std::to_string(d.whi) + "|";
    for (const FontSrc& s : d.src)
        key += (s.isData ? "data:" + std::to_string(s.bytes.size()) + ":" + std::to_string(std::hash<std::string>{}(s.bytes)) : s.path) + ";";
    if (fonts.hasBookFace(key)) return;

    std::string desc = "@font-face \"" + d.family + "\" weight " + std::to_string(d.wlo) + (d.whi != d.wlo ? "-" + std::to_string(d.whi) : std::string()) + (d.italic ? " italic" : "");
    elog::debug(desc + ": " + std::to_string(d.src.size()) + " source(s)");

    BookFaceSpec spec{d.family, d.wlo, d.whi, d.italic, key};
    std::vector<std::string> reasons;
    for (const FontSrc& s : d.src) {
        std::string lp = lowerAscii(s.path), shown = s.isData ? "data: URL (" + std::to_string(s.bytes.size()) + " bytes)" : "\"" + s.path + "\"";
        if (s.format == "woff2" || endsWith(lp, ".woff2")) { reasons.push_back(shown + " [format] WOFF2 is not supported"); continue; }
        if (s.format == "embedded-opentype" || endsWith(lp, ".eot")) { reasons.push_back(shown + " [format] Embedded OpenType (.eot) is not supported"); continue; }
        if (s.format == "svg" || endsWith(lp, ".svg")) { reasons.push_back(shown + " [format] SVG fonts are not supported"); continue; }
        std::vector<unsigned char> bytes;
        std::string err, from = shown;
        if (s.isData) bytes.assign(s.bytes.begin(), s.bytes.end());
        else {
            std::string path = book.findFont(s.path);
            if (path.empty()) {
                path = s.path;  // not declared in the manifest: try the archive itself
                elog::debug(desc + ": " + shown + " is not a manifest font item, trying the archive path directly");
            } else if (path != s.path) elog::debug(desc + ": " + shown + " resolved to manifest font \"" + path + "\"");
            std::string raw;
            if (!book.readFont(path, raw, err)) { reasons.push_back(shown + " [lookup/restore] " + err); continue; }
            bytes.assign(raw.begin(), raw.end());
            from = "\"" + path + "\"";
        }
        size_t n = bytes.size();
        if (fonts.addBookFace(spec, std::move(bytes), err)) {
            elog::info("Embedded font registered: family \"" + d.family + "\" weight " + std::to_string(d.wlo) + (d.whi != d.wlo ? "-" + std::to_string(d.whi) : std::string()) +
                       (d.italic ? " italic" : "") + ", " + std::to_string(n) + " bytes from " + from);
            return;
        }
        reasons.push_back(from + " [parse] " + err);
    }
    fonts.noteBookFaceFailed(key);  // text that asks for this family keeps the reader's own font
    std::string all;
    for (auto& r : reasons) all += (all.empty() ? "" : "; ") + r;
    elog::warnOnce("bookfont:" + key, "Embedded font \"" + d.family + "\" not used, text that asks for it keeps the reader's font: " + (all.empty() ? std::string("no usable source") : all));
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
    int id = fonts.bookFamily(name);
    if (loaded && id > 0) {
        const char* where = fromSys ? "installed font" : "epubr folder font";
        fonts.setBookFamilyOrigin(id, where);
        if (matched == name)   // exactly what the book asked for, just not packed in it: the feature working, not a fallback
            elog::info("Font \"" + name + "\" is not embedded in the book: using the " + where + " of that name");
        else   // a different font standing in for it
            elog::warnOnce("extfam:" + name + (fromSys ? "|s" : "|p"), "Font \"" + name + "\" is not embedded in the book and not available as such: using \"" + matched + "\", a substitute from the " + (fromSys ? "installed fonts" : "epubr font folders") + " [fallback]");
    }
    return id;
}

}  // namespace

void attach(DocEnv& env, Epub* book, Fonts& fonts, const bool* enabled, const bool* useSystem, const bool* usePacked) {
    env.fontFace = [book, &fonts, enabled](const FontFaceDecl& d) {
        if (book && enabled && *enabled) registerFace(d, *book, fonts);
    };
    env.fontFamily = [&fonts, enabled, useSystem, usePacked](const std::string& name) {
        if (!enabled || !*enabled) return 0;
        int id = fonts.bookFamily(name);
        if (id > 0) {
            if (fonts.noteBookRequest(id) == 1 && elog::debugOn()) elog::debug("CSS font-family \"" + name + "\" resolves to the font registered under that name");
            return id;
        }
        bool sys = useSystem && *useSystem, pk = usePacked && *usePacked;
        id = (sys || pk) ? resolveExternal(name, fonts, sys, pk) : 0;
        if (id > 0) fonts.noteBookRequest(id);
        else if (elog::debugOn()) elog::debugOnce("cssfam:" + name, "CSS font-family \"" + name + "\": no embedded font" + (sys || pk ? ", no installed or epubr font" : "") + " by that name (reported once per book)");
        return id;
    };
    env.fontFallback = [enabled](const std::string& list) {
        if (!enabled || !*enabled) return;
        elog::warnOnce("fontfb:" + list, "The book's CSS asks for font-family: " + list + " but none of the named fonts is embedded, installed or in epubr's font folders: the reader's own font is used");
    };
}

void noteChapter(Fonts& fonts, const Chapter& ch, int chapter1, const std::string& path) {
    std::map<int, size_t> byFam;
    size_t total = 0;
    for (const Block& b : ch.blocks) for (const Run& r : b.runs) { ++total; if (r.fam > 0) ++byFam[r.fam]; }
    std::string list;
    auto info = fonts.bookFamilies();
    for (auto& f : byFam) {
        bool first = f.first >= 1 && f.first <= (int)info.size() && info[f.first - 1].runs == 0;
        std::string nm = f.first <= (int)info.size() ? info[f.first - 1].name : "?";
        list += (list.empty() ? "" : ", ") + std::string("\"") + nm + "\" x" + std::to_string(f.second);
        std::string what = f.first <= (int)info.size() && !info[f.first - 1].origin.empty() ? info[f.first - 1].origin : "embedded font";
        if (first) elog::info("Text uses the " + what + " \"" + nm + "\": " + std::to_string(f.second) + " of " + std::to_string(total) + " text runs in chapter " + std::to_string(chapter1) + " (first use in this book)");
        fonts.noteBookRuns(f.first, f.second);
    }
    if (byFam.empty() && !info.empty() && total > 0) {
        std::string names;
        for (auto& f : info) names += (names.empty() ? "" : ", ") + std::string("\"") + f.name + "\"";
        // chapter by chapter this is normal (covers, contents, copyright pages): the verdict is the summary when the book closes
        elog::debugOnce("bookfont-idle:" + std::to_string(chapter1) + names, "Embedded font(s) " + names + " are loaded and ready, but none of chapter " + std::to_string(chapter1) +
                       "'s text uses them: no style that applies to it names them in font-family (that is how the book is styled, not a loading problem). Later chapters may differ");
    }
    elog::debug("Chapter " + std::to_string(chapter1) + " \"" + path + "\": " + std::to_string(total) + " text runs, book fonts used: " + (list.empty() ? std::string("none (all runs use the reader's font)") : list));
}

void summarize(Fonts& fonts) {
    for (auto& f : fonts.bookFamilies()) {
        std::string what = f.origin.empty() ? "Embedded font" : (f.origin == "installed font" ? "Installed font" : "Epubr folder font");
        if (f.runs > 0) elog::info(what + " \"" + f.name + "\": requested by CSS " + std::to_string(f.requests) + " time(s), used by " + std::to_string(f.runs) + " text run(s) in the chapters read");
        else if (f.requests > 0) elog::debug(what + " \"" + f.name + "\": requested by CSS " + std::to_string(f.requests) + " time(s) but no text run in the chapters read used it");
        else elog::info(what + " \"" + f.name + "\" loaded fine but no style in the chapters read uses it (no font-family value names it): the book's text keeps the reader's font in those chapters");
    }
}

}  // namespace bookfonts
