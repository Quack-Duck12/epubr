#include "fontlib.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include "pathutil.h"
#include "log.h"

namespace fontlib {
namespace {

namespace fs = std::filesystem;

struct Entry {
    std::string path;
    int ttc = 0, weight = 400, rank = 0;
    bool italic = false;
    std::vector<std::string> names;   // normalised family names (name IDs 1 and 16)
};

struct Index {
    std::vector<Entry> e;
    std::map<std::string, std::vector<int>> byName;
    bool built = false;
};

Index g_sys, g_pack;
std::vector<std::string> g_packDirs;
std::string g_packSig;
std::vector<std::pair<std::string, std::vector<std::string>>> g_userAliases;   // aliases.txt, in folder order

const size_t MAX_FILES = 20000;
const size_t MAX_NAME_TABLE = 1u << 20;

// ---------------------------------------------------------------- names
std::string norm(const std::string& in) {
    std::string o;
    bool sp = true;
    for (char ch : in) {
        unsigned char c = (unsigned char)ch;
        if (c == '"' || c == '\'') continue;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '_') { sp = true; continue; }
        if (sp && !o.empty()) o += ' ';
        sp = false;
        o += (c < 128) ? (char)std::tolower(c) : (char)c;
    }
    return o;
}

std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// A substitute list for fonts a book commonly asks for and a computer may lack. All names are the open,
// metric-compatible (or closest) stand-ins; the first one that can be found is used.
struct BuiltinAlias { const char* name; const char* subs; };
const BuiltinAlias BUILTIN[] = {
    {"comic sans ms", "comic relief, comic neue"},
    {"comic sans", "comic sans ms"},
    {"arial", "liberation sans, arimo, helvetica, nimbus sans"},
    {"helvetica", "arial, liberation sans, arimo, nimbus sans"},
    {"helvetica neue", "helvetica, arial"},
    {"times new roman", "liberation serif, tinos, nimbus roman"},
    {"times", "times new roman"},
    {"georgia", "gelasio"},
    {"calibri", "carlito"},
    {"cambria", "caladea"},
    {"courier new", "liberation mono, cousine, nimbus mono"},
    {"courier", "courier new"},
    {"verdana", "dejavu sans, bitstream vera sans"},
    {"tahoma", "verdana"},
    {"trebuchet ms", "verdana"},
    {"segoe ui", "selawik, open sans, noto sans"},
    {"palatino linotype", "palatino, tex gyre pagella, p052"},
    {"palatino", "tex gyre pagella, p052"},
    {"book antiqua", "palatino linotype"},
    {"garamond", "eb garamond"},
    {"consolas", "inconsolata, dejavu sans mono"},
    {"lucida console", "dejavu sans mono"},
    {"lucida sans unicode", "dejavu sans"},
    {nullptr, nullptr},
};

std::vector<std::string> splitList(const std::string& s) {
    std::vector<std::string> v;
    size_t i = 0;
    while (i <= s.size()) {
        size_t j = s.find(',', i);
        if (j == std::string::npos) j = s.size();
        std::string n = norm(s.substr(i, j - i));
        if (!n.empty()) v.push_back(n);
        i = j + 1;
    }
    return v;
}

// The requested name first, then its substitutes (the user's aliases.txt before the built-in table), following
// chains a few steps deep (times -> times new roman -> liberation serif).
std::vector<std::string> candidates(const std::string& name) {
    std::vector<std::string> out{name};
    std::set<std::string> seen{name};
    for (size_t i = 0; i < out.size() && out.size() < 24; ++i) {
        std::string cur = out[i];
        auto push = [&](const std::vector<std::string>& v) {
            for (auto& s : v) if (seen.insert(s).second) out.push_back(s);
        };
        for (auto& ua : g_userAliases) if (ua.first == cur) push(ua.second);
        for (int k = 0; BUILTIN[k].name; ++k) if (cur == BUILTIN[k].name) push(splitList(BUILTIN[k].subs));
    }
    return out;
}

void loadAliasFiles() {
    g_userAliases.clear();
    for (auto& d : g_packDirs) {
        std::error_code ec;
        fs::path p = pu::toPath(d) / "aliases.txt";
        if (!fs::is_regular_file(p, ec)) continue;
        std::ifstream in(p);
        std::string line;
        while (std::getline(in, line)) {
            size_t h = line.find('#');
            if (h != std::string::npos) line.resize(h);
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string key = norm(line.substr(0, eq));
            auto subs = splitList(line.substr(eq + 1));
            if (!key.empty() && !subs.empty()) g_userAliases.emplace_back(key, subs);
        }
    }
}

// ---------------------------------------------------------------- sfnt name table
uint32_t be32(const unsigned char* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
uint16_t be16(const unsigned char* p) { return (uint16_t)((p[0] << 8) | p[1]); }

bool readAt(FILE* f, long long off, void* buf, size_t n) {
    if (off < 0 || fseek(f, (long)off, SEEK_SET) != 0) return false;
    return fread(buf, 1, n, f) == n;
}

void appendUtf8(std::string& o, uint32_t cp) {
    if (cp < 0x80) o += (char)cp;
    else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
    else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
}

// Reads one font (the sfnt header at base) into e. False if it is not a usable TrueType/OpenType font.
bool readFont(FILE* f, long long base, Entry& e) {
    unsigned char h[12];
    if (!readAt(f, base, h, 12)) return false;
    uint32_t ver = be32(h);
    if (ver != 0x00010000 && ver != 0x4F54544F && ver != 0x74727565) return false;   // 1.0, 'OTTO', 'true'
    unsigned n = be16(h + 4);
    if (n == 0 || n > 256) return false;
    std::vector<unsigned char> dir(16u * n);
    if (!readAt(f, base + 12, dir.data(), dir.size())) return false;
    long long nameOff = 0, headOff = 0, os2Off = 0;
    uint32_t nameLen = 0, headLen = 0, os2Len = 0;
    for (unsigned i = 0; i < n; ++i) {
        const unsigned char* r = dir.data() + 16 * i;
        uint32_t tag = be32(r), off = be32(r + 8), len = be32(r + 12);
        if (tag == 0x6E616D65) { nameOff = off; nameLen = len; }        // 'name'
        else if (tag == 0x68656164) { headOff = off; headLen = len; }   // 'head'
        else if (tag == 0x4F532F32) { os2Off = off; os2Len = len; }     // 'OS/2'
    }
    if (!nameOff || nameLen < 6 || nameLen > MAX_NAME_TABLE) return false;

    int weight = 0;
    unsigned macStyle = 0, fsSel = 0;
    unsigned char b[64];
    if (headOff && headLen >= 46 && readAt(f, headOff + 44, b, 2)) macStyle = be16(b);
    if (os2Off && os2Len >= 6 && readAt(f, os2Off + 4, b, 2)) weight = be16(b);
    if (os2Off && os2Len >= 64 && readAt(f, os2Off + 62, b, 2)) fsSel = be16(b);
    if (weight < 1 || weight > 1000) weight = (macStyle & 1) ? 700 : 400;
    e.weight = weight;
    e.italic = (macStyle & 2) || (fsSel & 1) || (fsSel & 0x200);

    std::vector<unsigned char> nm(nameLen);
    if (!readAt(f, nameOff, nm.data(), nm.size())) return false;
    unsigned count = be16(nm.data() + 2), strOff = be16(nm.data() + 4);
    for (unsigned i = 0; i < count; ++i) {
        size_t ro = 6 + 12u * i;
        if (ro + 12 > nm.size()) break;
        const unsigned char* r = nm.data() + ro;
        unsigned plat = be16(r), enc = be16(r + 2), id = be16(r + 6), len = be16(r + 8), off = be16(r + 10);
        if (id != 1 && id != 16) continue;
        if ((size_t)strOff + off + len > nm.size()) continue;
        const unsigned char* s = nm.data() + strOff + off;
        std::string name;
        if (plat == 3 || plat == 0) {   // UTF-16BE
            for (unsigned k = 0; k + 1 < len; k += 2) {
                uint32_t cp = be16(s + k);
                if (cp >= 0xD800 && cp < 0xDC00 && k + 3 < len) {
                    uint32_t lo = be16(s + k + 2);
                    if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); k += 2; }
                }
                appendUtf8(name, cp);
            }
        } else if (plat == 1 && enc == 0) {   // Mac Roman: only plain ASCII names are kept
            bool ascii = true;
            for (unsigned k = 0; k < len; ++k) if (s[k] >= 128) ascii = false;
            if (ascii) name.assign((const char*)s, len);
        }
        name = norm(name);
        if (!name.empty() && std::find(e.names.begin(), e.names.end(), name) == e.names.end()) e.names.push_back(name);
    }
    return !e.names.empty();
}

bool isFontExt(const fs::path& p) {
    std::string x = lower(pu::toUtf8(p.extension()));
    return x == ".ttf" || x == ".otf" || x == ".ttc" || x == ".otc";
}

void scanDir(const std::string& dir, int rank, Index& ix) {
    std::error_code ec;
    fs::path root = pu::toPath(dir);
    if (!fs::is_directory(root, ec)) return;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    size_t files = 0;
    for (; !ec && it != end; it.increment(ec)) {
        try {
            if (!it->is_regular_file(ec) || !isFontExt(it->path())) continue;
            if (++files > MAX_FILES) break;
            std::string path = pu::toUtf8(it->path());
            FILE* f = pu::fopenRead(path);
            if (!f) continue;
            unsigned char h[12];
            if (readAt(f, 0, h, 12)) {
                std::vector<long long> bases;
                if (be32(h) == 0x74746366) {   // 'ttcf'
                    unsigned nf = std::min<uint32_t>(be32(h + 8), 64);
                    for (unsigned i = 0; i < nf; ++i) {
                        unsigned char o[4];
                        if (readAt(f, 12 + 4 * i, o, 4)) bases.push_back(be32(o));
                    }
                } else bases.push_back(0);
                for (size_t i = 0; i < bases.size(); ++i) {
                    Entry e;
                    e.path = path;
                    e.ttc = (int)i;
                    e.rank = rank;
                    if (readFont(f, bases[i], e)) ix.e.push_back(std::move(e));
                }
            }
            fclose(f);
        } catch (...) {}
    }
}

void finish(Index& ix) {
    ix.byName.clear();
    for (size_t i = 0; i < ix.e.size(); ++i) for (auto& n : ix.e[i].names) ix.byName[n].push_back((int)i);
    ix.built = true;
}

std::vector<std::string> systemDirs() {
    std::vector<std::string> d;
#ifdef _WIN32
    std::string w = pu::getenvUtf8("WINDIR");
    d.push_back((w.empty() ? std::string("C:/Windows") : w) + "/Fonts");
    std::string l = pu::getenvUtf8("LOCALAPPDATA");
    if (!l.empty()) d.push_back(l + "/Microsoft/Windows/Fonts");
#else
    std::string h = pu::getenvUtf8("HOME"), x = pu::getenvUtf8("XDG_DATA_HOME");
    d.push_back("/usr/share/fonts");
    d.push_back("/usr/local/share/fonts");
    d.push_back("/System/Library/Fonts");
    d.push_back("/Library/Fonts");
    if (!h.empty()) {
        d.push_back(h + "/.fonts");
        d.push_back(h + "/Library/Fonts");
        d.push_back(x.empty() ? h + "/.local/share/fonts" : x + "/fonts");
    }
#endif
    return d;
}

// Folder listing + sizes + times: cheap to compute, changes when a font or aliases.txt is added, removed or replaced.
std::string packSignature() {
    std::string sig;
    try {
    for (auto& d : g_packDirs) {
        std::error_code ec;
        fs::path root = pu::toPath(d);
        if (!fs::is_directory(root, ec)) continue;
        sig += "[" + d + "]";
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
        size_t n = 0;
        for (; !ec && it != end && n < MAX_FILES; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            std::string name = lower(pu::toUtf8(it->path().filename()));
            if (!isFontExt(it->path()) && name != "aliases.txt") continue;
            ++n;
            sig += name + ":" + std::to_string((unsigned long long)it->file_size(ec)) + ":" +
                   std::to_string((long long)it->last_write_time(ec).time_since_epoch().count()) + ";";
        }
    }
    } catch (const std::exception& ex) {
        elog::warnOnce("fontsig", std::string("Could not list the font folders for changes: ") + ex.what());
    }
    return sig;
}

void buildPacked() {
    g_pack = Index();
    for (size_t i = 0; i < g_packDirs.size(); ++i) scanDir(g_packDirs[i], (int)i, g_pack);
    finish(g_pack);
    loadAliasFiles();
    g_packSig = packSignature();
}

void buildSystem() {
    g_sys = Index();
    for (auto& d : systemDirs()) scanDir(d, 0, g_sys);
    finish(g_sys);
}

// The faces of family c: only from the first (most personal) folder that has it, and at most one per style slot.
std::vector<Face> pickFaces(const Index& ix, const std::string& c) {
    auto it = ix.byName.find(c);
    if (it == ix.byName.end()) return {};
    int rank = 1 << 30;
    for (int i : it->second) rank = std::min(rank, ix.e[i].rank);
    std::vector<const Entry*> v;
    for (int i : it->second) if (ix.e[i].rank == rank) v.push_back(&ix.e[i]);
    std::vector<Face> out;
    auto add = [&](const Entry* e) {
        for (auto& f : out) if (f.path == e->path && f.ttcIndex == e->ttc) return;
        Face f;
        f.path = e->path; f.ttcIndex = e->ttc; f.weight = e->weight; f.italic = e->italic;
        out.push_back(f);
    };
    for (int slot = 0; slot < 4; ++slot) {
        bool bold = slot & 1, italic = (slot & 2) != 0;
        const Entry* best = nullptr;
        int bd = 1 << 30;
        for (const Entry* e : v) {
            if (e->italic != italic) continue;
            if (bold ? e->weight < 600 : e->weight > 500) continue;
            int d = std::abs(e->weight - (bold ? 700 : 400));
            if (d < bd) { bd = d; best = e; }
        }
        if (best) add(best);
    }
    if (out.empty() && !v.empty()) add(v[0]);   // only unusual weights: better than nothing
    return out;
}

}  // namespace

void setPackedFolders(const std::vector<std::string>& dirs) {
    g_packDirs = dirs;
    g_pack = Index();
    g_packSig.clear();
}

bool refreshPackedIfChanged() {
    std::string sig = packSignature();
    if (g_pack.built && sig == g_packSig) return false;
    bool had = g_pack.built;
    buildPacked();
    return had;
}

size_t packedFontCount() {
    if (!g_pack.built) buildPacked();
    return g_pack.e.size();
}

void rescanSystem() { g_sys = Index(); }

std::vector<Face> find(const std::string& lowerName, bool useSystem, bool usePacked, std::string* matched, bool* fromSystem) {
    std::string name = norm(lowerName);
    if (name.empty() || (!useSystem && !usePacked)) return {};
    if (usePacked && !g_pack.built) buildPacked();
    if (useSystem && !g_sys.built) buildSystem();
    for (const std::string& c : candidates(name)) {
        if (useSystem) {
            auto f = pickFaces(g_sys, c);
            if (!f.empty()) { if (matched) *matched = c; if (fromSystem) *fromSystem = true; return f; }
        }
        if (usePacked) {
            auto f = pickFaces(g_pack, c);
            if (!f.empty()) { if (matched) *matched = c; if (fromSystem) *fromSystem = false; return f; }
        }
    }
    return {};
}

}  // namespace fontlib
