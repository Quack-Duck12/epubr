// Tiny tolerant XML/XHTML tokenizer. No DOM, no allocations beyond tokens.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

struct Attr { std::string k, v; };

struct Tok {
    enum Type { END, OPEN, CLOSE, TEXT } type = END;
    std::string name;  // lowercase, namespace prefix stripped
    std::string text;  // raw text (entities not decoded)
    std::vector<Attr> attrs;
    bool selfClose = false;

    // Look up attribute by exact name or by local name ("href" matches "xlink:href").
    const std::string* get(const char* key) const {
        size_t n = strlen(key);
        for (auto& a : attrs) {
            if (a.k == key) return &a.v;
            if (a.k.size() > n && a.k[a.k.size() - n - 1] == ':' &&
                a.k.compare(a.k.size() - n, n, key) == 0)
                return &a.v;
        }
        return nullptr;
    }
};

inline void putUtf8(std::string& o, uint32_t c) {
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { o += (char)(0xE0 | (c >> 12)); o += (char)(0x80 | ((c >> 6) & 0x3F)); o += (char)(0x80 | (c & 0x3F)); }
    else { o += (char)(0xF0 | (c >> 18)); o += (char)(0x80 | ((c >> 12) & 0x3F)); o += (char)(0x80 | ((c >> 6) & 0x3F)); o += (char)(0x80 | (c & 0x3F)); }
}

inline uint32_t u8next(const char*& p, const char* e) {
    unsigned char c = (unsigned char)*p++;
    if (c < 0x80) return c;
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (!n) return 0xFFFD;
    uint32_t cp = c & (0x3F >> n);
    while (n-- && p < e && (((unsigned char)*p) & 0xC0) == 0x80) cp = (cp << 6) | ((unsigned char)*p++ & 0x3F);
    return cp;
}

inline uint32_t namedEntity(const std::string& n) {
    static const struct { const char* n; uint32_t c; } T[] = {
        {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''},
        {"nbsp", 0xA0}, {"ndash", 0x2013}, {"mdash", 0x2014}, {"hellip", 0x2026},
        {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D},
        {"sbquo", 0x201A}, {"bdquo", 0x201E}, {"laquo", 0xAB}, {"raquo", 0xBB},
        {"copy", 0xA9}, {"reg", 0xAE}, {"trade", 0x2122}, {"bull", 0x2022},
        {"middot", 0xB7}, {"deg", 0xB0}, {"times", 0xD7}, {"shy", 0xAD},
        {"thinsp", 0x2009}, {"ensp", 0x2002}, {"emsp", 0x2003}, {"para", 0xB6},
        {"sect", 0xA7}, {"dagger", 0x2020}, {"euro", 0x20AC}, {"pound", 0xA3},
        {"cent", 0xA2}, {"frac12", 0xBD}, {"frac14", 0xBC}, {"frac34", 0xBE},
    };
    for (auto& e : T) if (n == e.n) return e.c;
    return 0;
}

inline std::string decodeEntities(const std::string& s) {
    if (s.find('&') == std::string::npos) return s;
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') { o += s[i]; continue; }
        size_t j = s.find(';', i + 1);
        if (j == std::string::npos || j - i > 10 || j == i + 1) { o += '&'; continue; }
        std::string n = s.substr(i + 1, j - i - 1);
        uint32_t cp = 0;
        if (n[0] == '#')
            cp = (n.size() > 1 && (n[1] == 'x' || n[1] == 'X')) ? strtoul(n.c_str() + 2, nullptr, 16)
                                                                 : strtoul(n.c_str() + 1, nullptr, 10);
        else cp = namedEntity(n);
        if (!cp) { o += '&'; continue; }
        putUtf8(o, cp);
        i = j;
    }
    return o;
}

struct Lexer {
    const char *p, *e;
    explicit Lexer(const std::string& s) : p(s.data()), e(s.data() + s.size()) {}

    static bool ws(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
    const char* find(const char* from, const char* pat) const {
        const char* r = std::search(from, e, pat, pat + strlen(pat));
        return r == e ? nullptr : r;
    }
    void skipTo(char c) { while (p < e && *p != c) ++p; if (p < e) ++p; }

    bool next(Tok& t) {
        t.attrs.clear(); t.name.clear(); t.text.clear(); t.selfClose = false;
        while (p < e) {
            if (*p != '<') {
                const char* s = p;
                while (p < e && *p != '<') ++p;
                t.type = Tok::TEXT; t.text.assign(s, p);
                return true;
            }
            if (e - p >= 4 && !memcmp(p, "<!--", 4)) { const char* q = find(p + 4, "-->"); p = q ? q + 3 : e; continue; }
            if (e - p >= 9 && !memcmp(p, "<![CDATA[", 9)) {
                const char* s = p + 9; const char* q = find(s, "]]>");
                std::string raw(s, q ? q : e);
                p = q ? q + 3 : e;
                for (char c : raw) { if (c == '&') t.text += "&amp;"; else t.text += c; }
                t.type = Tok::TEXT;
                return true;
            }
            if (p + 1 < e && (p[1] == '?' || p[1] == '!')) { skipTo('>'); continue; }
            bool close = p + 1 < e && p[1] == '/';
            const char* q = p + 1 + (close ? 1 : 0);
            if (q >= e || !(isalpha((unsigned char)*q) || *q == '_')) { // stray '<'
                ++p; t.type = Tok::TEXT; t.text = "<"; return true;
            }
            const char* s = q;
            while (q < e && !ws(*q) && *q != '/' && *q != '>') ++q;
            std::string nm(s, q);
            for (auto& c : nm) c = (char)tolower((unsigned char)c);
            size_t colon = nm.find(':');
            if (colon != std::string::npos) nm.erase(0, colon + 1);
            t.name = nm;
            t.type = close ? Tok::CLOSE : Tok::OPEN;
            // attributes
            while (q < e) {
                while (q < e && ws(*q)) ++q;
                if (q >= e) break;
                if (*q == '>') { ++q; break; }
                if (*q == '/') { if (q + 1 < e && q[1] == '>') { t.selfClose = true; q += 2; break; } ++q; continue; }
                const char* ks = q;
                while (q < e && !ws(*q) && *q != '=' && *q != '>' && *q != '/') ++q;
                Attr a; a.k.assign(ks, q);
                for (auto& c : a.k) c = (char)tolower((unsigned char)c);
                while (q < e && ws(*q)) ++q;
                if (q < e && *q == '=') {
                    ++q;
                    while (q < e && ws(*q)) ++q;
                    if (q < e && (*q == '"' || *q == '\'')) {
                        char qc = *q++; const char* vs = q;
                        while (q < e && *q != qc) ++q;
                        a.v = decodeEntities(std::string(vs, q));
                        if (q < e) ++q;
                    } else {
                        const char* vs = q;
                        while (q < e && !ws(*q) && *q != '>') ++q;
                        a.v = decodeEntities(std::string(vs, q));
                    }
                }
                if (!a.k.empty()) t.attrs.push_back(std::move(a));
            }
            p = q;
            return true;
        }
        t.type = Tok::END;
        return false;
    }
};

// ---- simple Unicode case mapping (ASCII, Latin-1, Latin Extended-A, Greek, Cyrillic): text-transform and small caps
inline uint32_t upperCp(uint32_t c) {
    if (c < 0x80) return (c >= 'a' && c <= 'z') ? c - 32 : c;
    if (c == 0xB5) return 0x39C;
    if (c == 0xFF) return 0x178;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;
    if (c == 0x131) return 'I';
    if (c == 0x17F) return 'S';
    if (c >= 0x100 && c <= 0x17F) {
        bool evenUpper = (c <= 0x137 || (c >= 0x14A && c <= 0x177)) && c != 0x130 && c != 0x131;
        bool oddUpper = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
        if (evenUpper) return (c & 1) ? c - 1 : c;
        if (oddUpper) return (c & 1) ? c : c - 1;
        return c;
    }
    if (c >= 0x3B1 && c <= 0x3C9) return c == 0x3C2 ? 0x3A3 : c - 32;
    if (c >= 0x430 && c <= 0x44F) return c - 32;
    if (c >= 0x450 && c <= 0x45F) return c - 80;
    return c;
}
inline uint32_t lowerCp(uint32_t c) {
    if (c < 0x80) return (c >= 'A' && c <= 'Z') ? c + 32 : c;
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 32;
    if (c >= 0x100 && c <= 0x17F) {
        bool evenUpper = (c <= 0x137 || (c >= 0x14A && c <= 0x177)) && c != 0x130 && c != 0x131;
        bool oddUpper = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
        if (evenUpper) return (c & 1) ? c : c + 1;
        if (oddUpper) return (c & 1) ? c + 1 : c;
        return c;
    }
    if (c >= 0x391 && c <= 0x3A9 && c != 0x3A2) return c + 32;
    if (c >= 0x410 && c <= 0x42F) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    return c;
}
inline bool isLowerCp(uint32_t c) { return upperCp(c) != c; }
// mode: 1 upper, 2 lower, 3 capitalize (first letter of each space separated word)
inline std::string mapCase(const char* s, size_t n, int mode) {
    std::string o;
    o.reserve(n);
    const char* p = s;
    const char* e = s + n;
    bool start = true;
    while (p < e) {
        uint32_t c = u8next(p, e);
        bool ws = c == ' ' || c == '\n' || c == '\t' || c == 0xA0;
        uint32_t r = c;
        if (mode == 1) r = upperCp(c);
        else if (mode == 2) r = lowerCp(c);
        else if (mode == 3 && start && !ws) r = upperCp(c);
        start = ws;
        putUtf8(o, r);
    }
    return o;
}
