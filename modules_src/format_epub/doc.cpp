// Chapter parser: lexbor (HTML5 parser, CSS parser, selector engine; Apache-2.0) + our own cascade and block builder.
//
// Pipeline: markup -> lexbor DOM; the book's stylesheets -> lexbor rules; every rule's selector is matched against
// the DOM with lexbor's selector engine; per element we then run the cascade (reader defaults < book CSS by
// specificity and order < inline style < !important) and turn the result into Blocks and Runs.
#include "doc.h"

#ifndef LEXBOR_STATIC
#define LEXBOR_STATIC  // lexbor is linked statically: its headers must not declare the functions as DLL imports
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include <lexbor/css/css.h>
#include <lexbor/html/html.h>
#include <lexbor/selectors/selectors.h>

#include "bookpath.h"
#include "log.h"
#include "xml.h"

namespace {

// ------------------------------------------------------------------ small helpers
std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n\f"), b = s.find_last_not_of(" \t\r\n\f");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
bool hasWord(const std::string& hay, const char* word) {  // whitespace separated token
    size_t n = strlen(word), i = 0;
    while (i < hay.size()) {
        while (i < hay.size() && isspace((unsigned char)hay[i])) ++i;
        size_t j = i;
        while (j < hay.size() && !isspace((unsigned char)hay[j])) ++j;
        if (j - i == n && hay.compare(i, n, word) == 0) return true;
        i = j;
    }
    return false;
}
std::vector<std::string> splitValue(const std::string& v) {  // split on spaces outside parentheses
    std::vector<std::string> out;
    std::string cur;
    int depth = 0;
    for (char c : v) {
        if (c == '(') ++depth;
        else if (c == ')') depth = std::max(0, depth - 1);
        if (depth == 0 && isspace((unsigned char)c)) { if (!cur.empty()) { out.push_back(cur); cur.clear(); } }
        else cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// ------------------------------------------------------------------ @font-face and font-family
std::string collapseSpaces(const std::string& in) {
    std::string o;
    bool sp = false;
    for (char c : in) {
        if (isspace((unsigned char)c)) { sp = !o.empty(); continue; }
        if (sp) { o += ' '; sp = false; }
        o += c;
    }
    return o;
}
// A family name as the registry and the lookups both see it: unescaped spaces, single spaces, ASCII lower case.
std::string normalizeFamily(const std::string& in) {
    std::string t;
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '\\' && i + 1 < in.size()) { t += in[++i]; continue; }
        t += in[i];
    }
    return lower(collapseSpaces(t));
}
bool isGenericFamily(const std::string& n) {
    static const char* G[] = {"serif", "sans-serif", "monospace", "cursive", "fantasy", "system-ui", "ui-serif", "ui-sans-serif",
                              "ui-monospace", "ui-rounded", "emoji", "math", "fangsong", nullptr};
    for (int i = 0; G[i]; ++i) if (n == G[i]) return true;
    return false;
}
// Walks a font-family list ("Name", Other, serif) and returns the first family the book embeds and the reader could
// load. A generic family ends the walk: the reader's own serif/sans is the answer then. 0 = the reader's own font.
uint16_t resolveFamilyList(DocEnv& env, const std::string& list) {
    if (!env.fontFamily) return 0;
    size_t i = 0;
    int tried = 0;   // named (non-generic) fonts that could not be used
    while (i < list.size()) {
        std::string name;
        bool quoted = false;
        char q = 0;
        size_t j = i;
        for (; j < list.size(); ++j) {
            char c = list[j];
            if (q) { if (c == q) q = 0; else name += c; continue; }
            if (c == '"' || c == '\'') { q = c; quoted = true; continue; }
            if (c == ',') break;
            name += c;
        }
        i = j + 1;
        name = normalizeFamily(name);
        if (name.empty()) continue;
        if (!quoted && isGenericFamily(name)) { if (tried && env.fontFallback) env.fontFallback(list); return 0; }
        int id = env.fontFamily(name);
        if (id > 0 && id < 65536) return (uint16_t)id;
        ++tried;
    }
    if (tried && env.fontFallback) env.fontFallback(list);
    return 0;
}

std::string stripCssComments(const std::string& css) {
    std::string o;
    o.reserve(css.size());
    char q = 0;
    for (size_t i = 0; i < css.size();) {
        char c = css[i];
        if (q) {
            o += c;
            if (c == '\\' && i + 1 < css.size()) o += css[++i];
            else if (c == q) q = 0;
            ++i;
            continue;
        }
        if (c == '"' || c == '\'') { q = c; o += c; ++i; continue; }
        if (c == '/' && i + 1 < css.size() && css[i + 1] == '*') {
            size_t e = css.find("*/", i + 2);
            i = e == std::string::npos ? css.size() : e + 2;
            o += ' ';
            continue;
        }
        o += c;
        ++i;
    }
    return o;
}
// split on a separator that is outside quotes and parentheses
std::vector<std::string> splitTop(const std::string& v, char sep) {
    std::vector<std::string> out;
    std::string cur;
    int depth = 0;
    char q = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        char c = v[i];
        if (q) { cur += c; if (c == '\\' && i + 1 < v.size()) cur += v[++i]; else if (c == q) q = 0; continue; }
        if (c == '"' || c == '\'') { q = c; cur += c; continue; }
        if (c == '(') ++depth;
        else if (c == ')') depth = std::max(0, depth - 1);
        if (c == sep && depth == 0) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    if (!cur.empty() || !out.empty()) out.push_back(cur);
    return out;
}
std::string unquote(const std::string& in) {
    std::string t = trim(in);
    if (t.size() >= 2 && (t[0] == '"' || t[0] == '\'') && t.back() == t[0]) return t.substr(1, t.size() - 2);
    return t;
}
std::string base64Decode(const std::string& in) {
    static signed char T[256];
    static bool init = false;
    if (!init) {
        for (int i = 0; i < 256; ++i) T[i] = -1;
        const char* A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i) T[(unsigned char)A[i]] = (signed char)i;
        T['-'] = 62; T['_'] = 63;  // url-safe variant
        init = true;
    }
    std::string o;
    o.reserve(in.size() / 4 * 3);
    uint32_t acc = 0;
    int bits = 0;
    for (unsigned char c : in) {
        if (c == '=') break;
        if (T[c] < 0) continue;  // whitespace, line breaks
        acc = (acc << 6) | (uint32_t)T[c];
        bits += 6;
        if (bits >= 8) { bits -= 8; o += (char)((acc >> bits) & 0xFF); }
    }
    return o;
}
std::string percentDecode(const std::string& in) {
    std::string o;
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size() + 0 && isxdigit((unsigned char)in[i + 1]) && isxdigit((unsigned char)in[i + 2])) {
            o += (char)strtol(in.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else o += in[i];
    }
    return o;
}

// one entry of a src descriptor: url("...") [format("...")]; local(...) and remote URLs give false
bool parseFontSrc(const std::string& ent, const std::string& dir, FontSrc& out) {
    std::string low = lower(ent);
    size_t u = low.find("url(");
    if (u == std::string::npos) return false;
    size_t p = u + 4;
    while (p < ent.size() && isspace((unsigned char)ent[p])) ++p;
    std::string url;
    size_t after;
    if (p < ent.size() && (ent[p] == '"' || ent[p] == '\'')) {
        char q = ent[p++];
        while (p < ent.size() && ent[p] != q) { if (ent[p] == '\\' && p + 1 < ent.size()) ++p; url += ent[p++]; }
        after = ent.find(')', p);
    } else {
        size_t e = ent.find(')', p);
        if (e == std::string::npos) return false;
        url = trim(ent.substr(p, e - p));
        after = e;
    }
    if (after == std::string::npos) after = ent.size();
    size_t f = low.find("format(", after);
    if (f != std::string::npos) {
        size_t e = ent.find(')', f);
        out.format = lower(unquote(splitTop(ent.substr(f + 7, e == std::string::npos ? std::string::npos : e - f - 7), ',')[0]));
    }
    url = trim(url);
    if (url.empty()) return false;
    std::string lu = lower(url);
    if (lu.compare(0, 5, "data:") == 0) {
        size_t comma = url.find(',');
        if (comma == std::string::npos || url.size() > 96u * 1024 * 1024) return false;
        std::string payload = url.substr(comma + 1);
        out.bytes = lu.substr(0, comma).find(";base64") != std::string::npos ? base64Decode(payload) : percentDecode(payload);
        out.isData = true;
        return !out.bytes.empty();
    }
    if (url.find("://") != std::string::npos || url.compare(0, 2, "//") == 0) return false;  // web fonts are not fetched
    out.path = resolvePath(dir, url);
    return !out.path.empty();
}

// Finds the @font-face rules of one stylesheet file (dir: where the file lives, for its relative url()s).
// lexbor skips at-rules it does not model, so the rules are read from the text here.
void scanFontFaces(const std::string& cssRaw, const std::string& dir, std::vector<FontFaceDecl>& out) {
    std::string css = stripCssComments(cssRaw);
    std::string low = lower(css);
    size_t i = 0;
    while ((i = low.find("@font-face", i)) != std::string::npos) {
        size_t ob = css.find('{', i);
        if (ob == std::string::npos) break;
        size_t cb = ob + 1;
        int depth = 0;
        char q = 0;
        for (; cb < css.size(); ++cb) {
            char c = css[cb];
            if (q) { if (c == '\\') ++cb; else if (c == q) q = 0; continue; }
            if (c == '"' || c == '\'') q = c;
            else if (c == '(') ++depth;
            else if (c == ')') depth = std::max(0, depth - 1);
            else if (c == '}' && depth == 0) break;
        }
        std::string body = css.substr(ob + 1, std::min(cb, css.size()) - ob - 1);
        i = std::min(cb, css.size()) + 1;

        FontFaceDecl d;
        bool haveWeight = false;
        for (const std::string& decl : splitTop(body, ';')) {
            size_t colon = decl.find(':');
            if (colon == std::string::npos) continue;
            std::string name = lower(trim(decl.substr(0, colon))), val = trim(decl.substr(colon + 1));
            if (name == "font-family") {
                auto items = splitTop(val, ',');
                if (!items.empty()) d.family = normalizeFamily(unquote(items[0]));
            } else if (name == "src") {
                for (const std::string& ent : splitTop(val, ',')) {
                    FontSrc fs;
                    if (parseFontSrc(ent, dir, fs)) d.src.push_back(std::move(fs));
                }
            } else if (name == "font-weight") {
                int w[2], n = 0;
                for (const std::string& tk : splitValue(lower(val))) {
                    if (n >= 2) break;
                    if (tk == "normal") w[n++] = 400;
                    else if (tk == "bold" || tk == "bolder") w[n++] = 700;
                    else if (tk == "lighter") w[n++] = 300;
                    else if (isdigit((unsigned char)tk[0])) w[n++] = std::clamp(atoi(tk.c_str()), 1, 1000);
                }
                if (n) { d.wlo = std::min(w[0], w[n - 1]); d.whi = std::max(w[0], w[n - 1]); haveWeight = true; }
            } else if (name == "font-style") {
                std::string v = lower(val);
                d.italic = v.find("italic") != std::string::npos || v.find("oblique") != std::string::npos;
            }
        }
        (void)haveWeight;
        if (!d.family.empty() && !d.src.empty()) out.push_back(std::move(d));
    }
}

// ------------------------------------------------------------------ CSS values
// Em: relative to the element's font size; Abs: already in body ems (px / 16, pt / 12 ...); Pct: percent.
struct Len {
    enum K : uint8_t { None, Em, Abs, Pct, Auto } k = None;
    double v = 0;
};

Len parseLen(const std::string& in) {
    std::string t = lower(trim(in));
    Len r;
    if (t.empty()) return r;
    if (t == "auto") { r.k = Len::Auto; return r; }
    char* end = nullptr;
    double v = strtod(t.c_str(), &end);
    if (end == t.c_str()) return r;
    std::string u = trim(std::string(end));
    r.v = v;
    if (u.empty()) { if (v == 0) r.k = Len::Abs; else r.v = 0; return r; }
    if (u == "em") r.k = Len::Em;
    else if (u == "ex" || u == "ch") { r.k = Len::Em; r.v = v * 0.5; }
    else if (u == "rem") r.k = Len::Abs;
    else if (u == "%") r.k = Len::Pct;
    else if (u == "px") { r.k = Len::Abs; r.v = v / 16.0; }
    else if (u == "pt") { r.k = Len::Abs; r.v = v / 12.0; }
    else if (u == "pc") r.k = Len::Abs;
    else if (u == "in") { r.k = Len::Abs; r.v = v * 6.0; }
    else if (u == "cm") { r.k = Len::Abs; r.v = v * 2.362; }
    else if (u == "mm") { r.k = Len::Abs; r.v = v * 0.2362; }
    else r.v = 0;
    return r;
}

// ------------------------------------------------------------------ properties we understand
enum Prop {
    P_NONE, P_DISPLAY, P_FONT_SIZE, P_FONT_FAMILY, P_FONT_WEIGHT, P_FONT_STYLE, P_FONT_VARIANT, P_FONT, P_TEXT_ALIGN, P_TEXT_INDENT,
    P_TEXT_TRANSFORM, P_TEXT_DECO, P_VALIGN, P_WHITE_SPACE, P_MARGIN, P_MARGIN_T, P_MARGIN_R, P_MARGIN_B, P_MARGIN_L,
    P_PADDING, P_PADDING_T, P_PADDING_R, P_PADDING_B, P_PADDING_L, P_WIDTH, P_PB_BEFORE, P_LIST_STYLE, P_LIST_TYPE, P_VISIBILITY, P_LINE_HEIGHT
};

int propId(const std::string& n) {
    static const std::unordered_map<std::string, int> M = {
        {"display", P_DISPLAY}, {"font-size", P_FONT_SIZE}, {"font-family", P_FONT_FAMILY}, {"font-weight", P_FONT_WEIGHT}, {"font-style", P_FONT_STYLE},
        {"font-variant", P_FONT_VARIANT}, {"font-variant-caps", P_FONT_VARIANT}, {"font", P_FONT}, {"text-align", P_TEXT_ALIGN},
        {"text-indent", P_TEXT_INDENT}, {"text-transform", P_TEXT_TRANSFORM}, {"text-decoration", P_TEXT_DECO},
        {"text-decoration-line", P_TEXT_DECO}, {"vertical-align", P_VALIGN}, {"white-space", P_WHITE_SPACE},
        {"margin", P_MARGIN}, {"margin-top", P_MARGIN_T}, {"margin-right", P_MARGIN_R}, {"margin-bottom", P_MARGIN_B},
        {"margin-left", P_MARGIN_L}, {"margin-block-start", P_MARGIN_T}, {"margin-block-end", P_MARGIN_B},
        {"margin-inline-start", P_MARGIN_L}, {"margin-inline-end", P_MARGIN_R}, {"padding", P_PADDING},
        {"padding-top", P_PADDING_T}, {"padding-right", P_PADDING_R}, {"padding-bottom", P_PADDING_B}, {"padding-left", P_PADDING_L},
        {"padding-block-start", P_PADDING_T}, {"padding-block-end", P_PADDING_B}, {"padding-inline-start", P_PADDING_L},
        {"padding-inline-end", P_PADDING_R}, {"width", P_WIDTH}, {"page-break-before", P_PB_BEFORE}, {"break-before", P_PB_BEFORE},
        {"list-style", P_LIST_STYLE}, {"list-style-type", P_LIST_TYPE}, {"visibility", P_VISIBILITY}, {"line-height", P_LINE_HEIGHT},
    };
    auto it = M.find(n);
    return it == M.end() ? P_NONE : it->second;
}

struct Decl {
    int prop;
    std::string val;
    bool imp;
};

void addDecl(const std::string& name, std::string val, std::vector<Decl>& out) {
    int id = propId(lower(trim(name)));
    if (id == P_NONE) return;
    val = trim(val);
    bool imp = false;
    size_t bang = val.rfind('!');
    if (bang != std::string::npos && lower(trim(val.substr(bang + 1))) == "important") { imp = true; val = trim(val.substr(0, bang)); }
    if (!val.empty()) out.push_back({id, lower(val), imp});
}

void parseInline(const std::string& style, std::vector<Decl>& out) {  // style="a: b; c: d"
    size_t i = 0;
    while (i < style.size()) {
        size_t semi = style.find(';', i);
        if (semi == std::string::npos) semi = style.size();
        std::string d = style.substr(i, semi - i);
        size_t colon = d.find(':');
        if (colon != std::string::npos) addDecl(d.substr(0, colon), d.substr(colon + 1), out);
        i = semi + 1;
    }
}

// ------------------------------------------------------------------ stylesheets (lexbor)
// One comma-separated alternative of a rule's selector, with the key used to find its candidate elements quickly:
// the class, id or tag name of the last compound selector (the element the rule applies to).
struct Alt {
    lxb_css_selector_list_t* entry;
    int kind;          // 0 no usable key (test every element), 1 class, 2 id, 3 tag
    std::string key;
};
struct Rule {
    lxb_css_selector_list_t* sel;
    std::vector<Alt> alts;
    std::vector<Decl> decls;
};
struct Sheet {
    lxb_css_stylesheet_t* sst = nullptr;
    std::vector<Rule> rules;
    std::vector<FontFaceDecl> fonts;  // @font-face rules of this sheet and of what it @imports
    ~Sheet() { if (sst) lxb_css_stylesheet_destroy(sst, true); }
};

lxb_status_t strCb(const lxb_char_t* d, size_t n, void* c) {
    static_cast<std::string*>(c)->append((const char*)d, n);
    return LXB_STATUS_OK;
}

}  // namespace

struct CssCache {
    lxb_css_parser_t* parser = nullptr;
    std::unordered_map<std::string, std::shared_ptr<Sheet>> sheets;  // by path inside the book
    CssCache() {
        parser = lxb_css_parser_create();
        if (parser && lxb_css_parser_init(parser, nullptr) != LXB_STATUS_OK) { lxb_css_parser_destroy(parser, true); parser = nullptr; }
    }
    ~CssCache() {
        sheets.clear();
        if (parser) lxb_css_parser_destroy(parser, true);
    }
};
void CssCacheDeleter::operator()(CssCache* c) const { delete c; }
CssCachePtr makeCssCache() { return CssCachePtr(new CssCache()); }

namespace {

void altKey(const std::string& sel, int& kind, std::string& key) {
    kind = 0;
    key.clear();
    std::string s;  // drop [attribute] parts, (arguments) and strings: only the structure is needed
    int depth = 0;
    bool inBr = false;
    char q = 0;
    for (char c : sel) {
        if (q) { if (c == q) q = 0; continue; }
        if (c == '"' || c == '\'') { q = c; continue; }
        if (c == '[') { inBr = true; continue; }
        if (c == ']') { inBr = false; continue; }
        if (inBr) continue;
        if (c == '(') { ++depth; continue; }
        if (c == ')') { if (depth) --depth; continue; }
        if (depth) continue;
        s += c;
    }
    size_t k = s.find_last_of(" >+~");
    std::string comp = trim(k == std::string::npos ? s : s.substr(k + 1));
    size_t i = 0;
    std::string tag;
    while (i < comp.size() && comp[i] != '.' && comp[i] != '#' && comp[i] != ':') tag += comp[i++];
    std::string cls, id;
    while (i < comp.size() && comp[i] != ':') {
        char t = comp[i++];
        std::string nm;
        while (i < comp.size() && comp[i] != '.' && comp[i] != '#' && comp[i] != ':') nm += comp[i++];
        if (t == '.' && cls.empty()) cls = nm;
        else if (t == '#' && id.empty()) id = nm;
    }
    if (!cls.empty() && cls.find('\\') == std::string::npos) { kind = 1; key = cls; }
    else if (!id.empty() && id.find('\\') == std::string::npos) { kind = 2; key = id; }
    else if (!tag.empty() && tag != "*" && tag.find('|') == std::string::npos && tag.find('\\') == std::string::npos) { kind = 3; key = lower(tag); }
}

std::shared_ptr<Sheet> parseSheet(CssCache& cache, const std::string& text) {
    auto sh = std::make_shared<Sheet>();
    if (!cache.parser) return sh;
    sh->sst = lxb_css_stylesheet_create(nullptr);
    if (!sh->sst) return sh;
    if (lxb_css_stylesheet_parse(sh->sst, cache.parser, (const lxb_char_t*)text.data(), text.size()) != LXB_STATUS_OK)
        elog::warnOnce("css-parse", "A stylesheet in this book could not be parsed completely");
    if (!sh->sst->root) return sh;
    auto* root = (lxb_css_rule_list_t*)sh->sst->root;
    for (lxb_css_rule_t* r = root->first; r; r = r->next) {
        if (r->type != LXB_CSS_RULE_STYLE) continue;  // @media, @font-face, @page ... and rules lexbor rejected (::first-letter etc.)
        auto* sr = (lxb_css_rule_style_t*)r;
        if (!sr->selector || !sr->declarations) continue;
        Rule rule;
        rule.sel = sr->selector;
        for (lxb_css_selector_list_t* l = sr->selector; l; l = l->next) {
            Alt a{l, 0, std::string()};
            std::string ss;
            lxb_css_selector_serialize_list(l, strCb, &ss);
            altKey(ss, a.kind, a.key);
            rule.alts.push_back(std::move(a));
        }
        for (lxb_css_rule_t* d = (lxb_css_rule_t*)sr->declarations->first; d; d = d->next) {
            if (d->type != LXB_CSS_RULE_DECLARATION) continue;
            std::string t;
            lxb_css_rule_declaration_serialize((lxb_css_rule_declaration_t*)d, strCb, &t);  // "name: value [!important]"
            size_t colon = t.find(':');
            if (colon != std::string::npos) addDecl(t.substr(0, colon), t.substr(colon + 1), rule.decls);
        }
        if (!rule.decls.empty()) sh->rules.push_back(std::move(rule));
    }
    return sh;
}

// Inline @import rules so that imported sheets keep their place in the cascade.
std::string expandImports(const std::string& css, const std::string& dir, DocEnv& env, int depth, std::vector<FontFaceDecl>& ff) {
    scanFontFaces(css, dir, ff);  // each file's rules resolve their url()s against that file's own folder
    std::string out;
    size_t i = 0;
    while (i < css.size()) {
        size_t at = css.find("@import", i);
        if (at == std::string::npos) { out.append(css, i, std::string::npos); break; }
        out.append(css, i, at - i);
        size_t semi = css.find(';', at);
        if (semi == std::string::npos) break;
        std::string stmt = css.substr(at + 7, semi - at - 7);
        std::string href;
        size_t u = stmt.find("url(");
        if (u != std::string::npos) {
            size_t e = stmt.find(')', u);
            if (e != std::string::npos) href = trim(stmt.substr(u + 4, e - u - 4));
        } else href = trim(stmt);
        if (!href.empty() && (href[0] == '"' || href[0] == '\'')) { size_t q = href.find(href[0], 1); href = q == std::string::npos ? href.substr(1) : href.substr(1, q - 1); }
        else if (href.find(' ') != std::string::npos) href = href.substr(0, href.find(' '));
        if (!href.empty() && depth < 3 && href.find("://") == std::string::npos) {
            std::string path = resolvePath(dir, href), data;
            if (env.read && env.read(path, data)) {
                size_t sl = path.rfind('/');
                out += expandImports(data, sl == std::string::npos ? "" : path.substr(0, sl), env, depth + 1, ff);
                out += '\n';
            } else elog::warnOnce("css-import:" + path, "@import \"" + href + "\" (" + path + ") is not in the book: its rules are skipped");
        } else if (!href.empty() && depth >= 3) elog::warnOnce("css-importdepth:" + href, "@import \"" + href + "\" is nested more than 3 levels deep: skipped");
        i = semi + 1;
    }
    return out;
}

std::shared_ptr<Sheet> loadSheetFile(CssCache& cache, const std::string& path, DocEnv& env) {
    auto it = cache.sheets.find(path);
    if (it != cache.sheets.end()) return it->second;
    std::string data;
    std::shared_ptr<Sheet> sh;
    if (env.read && env.read(path, data)) {
        if (data.size() >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF) data.erase(0, 3);
        size_t sl = path.rfind('/');
        std::vector<FontFaceDecl> ff;
        std::string css = expandImports(data, sl == std::string::npos ? "" : path.substr(0, sl), env, 0, ff);
        sh = parseSheet(cache, css);
        sh->fonts = std::move(ff);
    } else {
        elog::warnOnce("css-missing:" + path, "Stylesheet not found in the book: " + path);
        sh = std::make_shared<Sheet>();
    }
    cache.sheets[path] = sh;
    return sh;
}

// ------------------------------------------------------------------ HTML preparation
// lexbor is an HTML5 parser: "<p/>" or "<a id='x'/>" would open an element that never closes. EPUB markup is XHTML,
// so turn self-closing non-void tags into open + close pairs first.
std::string prepareHtml(const std::string& in) {
    static const char* VOID[] = {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr", "basefont", "frame", nullptr};
    auto isVoid = [&](const std::string& n) { for (int i = 0; VOID[i]; ++i) if (n == VOID[i]) return true; return false; };
    std::string out;
    out.reserve(in.size() + in.size() / 40);
    size_t i = 0, n = in.size();
    while (i < n) {
        if (in[i] != '<') { size_t j = in.find('<', i); if (j == std::string::npos) j = n; out.append(in, i, j - i); i = j; continue; }
        if (in.compare(i, 4, "<!--") == 0) { size_t j = in.find("-->", i + 4); j = j == std::string::npos ? n : j + 3; out.append(in, i, j - i); i = j; continue; }
        if (in.compare(i, 9, "<![CDATA[") == 0) { size_t j = in.find("]]>", i + 9); j = j == std::string::npos ? n : j + 3; out.append(in, i, j - i); i = j; continue; }
        if (i + 1 < n && (in[i + 1] == '!' || in[i + 1] == '?' || in[i + 1] == '/')) { size_t j = in.find('>', i); j = j == std::string::npos ? n : j + 1; out.append(in, i, j - i); i = j; continue; }
        if (i + 1 < n && isalpha((unsigned char)in[i + 1])) {
            size_t j = i + 1;
            while (j < n && !isspace((unsigned char)in[j]) && in[j] != '>' && in[j] != '/') ++j;
            std::string name = in.substr(i + 1, j - i - 1);
            size_t k = j;
            char q = 0;
            while (k < n) {
                char d = in[k];
                if (q) { if (d == q) q = 0; }
                else if (d == '"' || d == '\'') q = d;
                else if (d == '>') break;
                ++k;
            }
            if (k >= n) { out.append(in, i, n - i); break; }
            bool selfClose = k > i && in[k - 1] == '/';
            std::string lname = lower(name);
            if (selfClose && !isVoid(lname)) { out.append(in, i, k - 1 - i); out += '>'; out += "</"; out += name; out += '>'; }
            else out.append(in, i, k + 1 - i);
            i = k + 1;
            if (!selfClose && (lname == "script" || lname == "style")) {  // raw text: copy up to the closing tag
                std::string close = "</" + lname;
                size_t e = i;
                while (e < n) {
                    e = in.find("</", e);
                    if (e == std::string::npos) { e = n; break; }
                    if (lower(in.substr(e, close.size())) == close) break;
                    e += 2;
                }
                out.append(in, i, e - i);
                i = e;
            }
            continue;
        }
        out += '<';
        ++i;
    }
    return out;
}

// ------------------------------------------------------------------ computed style
enum Disp : uint8_t { D_INLINE, D_BLOCK, D_LIST, D_ROW, D_CELL, D_NONE };
bool isBlockDisp(uint8_t d) { return d == D_BLOCK || d == D_LIST || d == D_ROW; }

struct Style {
    // inherited
    float scale = 1.0f;
    uint8_t st = 0;       // ST_BOLD | ST_ITALIC | ST_SC | ST_UNDER | ST_STRIKE | ST_SUP | ST_SUB
    uint8_t align = 0;    // 0 reader default, 1 left, 2 center, 3 right, 4 justify
    uint8_t tt = 0;       // text-transform: 1 upper, 2 lower, 3 capitalize
    float lineMul = 0;    // line-height as a multiple of the font size, 0 = not specified ("normal")
    uint16_t fam = 0;     // embedded font family (font-family), 0 = the reader's own
    bool pre = false, listNone = false;
    float indEm = 0, indFrac = 0;                    // text-indent, computed
    float insL = 0, insR = 0, insLF = 0, insRF = 0;  // insets accumulated from the ancestors
    // per element
    Disp disp = D_INLINE;
    uint8_t hlevel = 0;
    Len mt, mb, ml, mr, pt, pb, pl, pr, width, indRaw;
    bool indSet = false, pageBreak = false;
    // finalized (body ems / fractions), valid for block elements
    float mtB = 0, mbB = 0, ownL = 0, ownR = 0, ownLF = 0, ownRF = 0;
};

float fontKeyword(const std::string& t, float parent, bool& ok) {
    ok = true;
    if (t == "xx-small") return 0.6f;
    if (t == "x-small") return 0.75f;
    if (t == "small") return 0.89f;
    if (t == "medium") return 1.0f;
    if (t == "large") return 1.2f;
    if (t == "x-large") return 1.5f;
    if (t == "xx-large") return 2.0f;
    if (t == "xxx-large") return 3.0f;
    if (t == "smaller") return parent / 1.2f;
    if (t == "larger") return parent * 1.2f;
    ok = false;
    return parent;
}
bool applyFontSize(Style& s, float parent, const std::string& v) {
    bool kw = false;
    float r = fontKeyword(v, parent, kw);
    if (!kw) {
        Len l = parseLen(v);
        if (l.k == Len::Em) r = parent * (float)l.v;
        else if (l.k == Len::Pct) r = parent * (float)l.v / 100.0f;
        else if (l.k == Len::Abs && l.v > 0) r = (float)l.v;
        else return false;
    }
    s.scale = std::clamp(r, 0.35f, 6.0f);
    return true;
}
void setFlag(uint8_t& st, uint8_t f, bool on) { if (on) st |= f; else st &= (uint8_t)~f; }

void applyBox(Len* four, const std::string& v) {  // margin / padding shorthand into t, r, b, l
    auto tok = splitValue(v);
    if (tok.empty() || tok.size() > 4) return;
    Len a = parseLen(tok[0]), b = tok.size() > 1 ? parseLen(tok[1]) : a, c = tok.size() > 2 ? parseLen(tok[2]) : a, d = tok.size() > 3 ? parseLen(tok[3]) : b;
    four[0] = a; four[1] = b; four[2] = c; four[3] = d;
}

// line-height: a plain number, a percentage, or a length. Result is a multiple of the element's own font size, 0 for
// "normal" or anything not understood (then the reader's own line spacing applies). Kept within a sane range.
bool parseLineHeight(const std::string& in, float scale, float& out) {
    std::string t = lower(trim(in));
    if (t.empty()) return false;
    if (t == "normal") { out = 0; return true; }
    char* end = nullptr;
    double v = strtod(t.c_str(), &end);
    if (end == t.c_str() || !(v > 0)) return false;
    std::string u = trim(std::string(end));
    double m;
    if (u.empty()) m = v;
    else {
        Len l = parseLen(t);
        if (l.k == Len::Em) m = l.v;
        else if (l.k == Len::Pct) m = l.v / 100.0;
        else if (l.k == Len::Abs && l.v > 0) m = l.v / std::max(0.35f, scale);
        else return false;
    }
    out = (float)std::clamp(m, 1.0, 3.0);
    return true;
}

void applyDecl(Style& s, float parentScale, const Decl& d, DocEnv& env) {
    const std::string& v = d.val;
    if (v == "initial" && d.prop == P_FONT_FAMILY) { s.fam = 0; return; }   // back to the reader's own font, an embedded one included
    if (v == "inherit" || v == "initial" || v == "unset" || v == "revert") return;   // everything else: the inherited value stays
    switch (d.prop) {
        case P_DISPLAY: {
            auto parts = splitValue(v);
            std::string t = parts.empty() ? v : parts[0];
            if (t == "none") s.disp = D_NONE;
            else if (t == "list-item") s.disp = D_LIST;
            else if (t == "table-row") s.disp = D_ROW;
            else if (t == "table-cell") s.disp = D_CELL;
            else if (t == "table-column" || t == "table-column-group") s.disp = D_NONE;
            else if (t == "inline" || t == "inline-block" || t == "inline-flex" || t == "inline-grid" || t == "inline-table" || t == "contents" || t == "ruby") s.disp = D_INLINE;
            else s.disp = D_BLOCK;  // block, flex, grid, table, flow-root, ...
            break;
        }
        case P_FONT_SIZE: applyFontSize(s, parentScale, v); break;
        case P_LINE_HEIGHT: { float lm; if (parseLineHeight(v, s.scale, lm)) s.lineMul = lm; break; }
        case P_FONT_FAMILY: s.fam = resolveFamilyList(env, v); break;
        case P_FONT_WEIGHT: {
            if (v == "bold" || v == "bolder") s.st |= ST_BOLD;
            else if (v == "normal" || v == "lighter") s.st &= (uint8_t)~ST_BOLD;
            else { int w = atoi(v.c_str()); if (w > 0) setFlag(s.st, ST_BOLD, w >= 600); }
            break;
        }
        case P_FONT_STYLE:
            if (v == "italic" || v.compare(0, 7, "oblique") == 0) s.st |= ST_ITALIC;
            else if (v == "normal") s.st &= (uint8_t)~ST_ITALIC;
            break;
        case P_FONT_VARIANT:
            if (v.find("small-caps") != std::string::npos) s.st |= ST_SC;
            else if (v == "normal" || v == "none") s.st &= (uint8_t)~ST_SC;
            break;
        case P_FONT: {  // [style] [variant] [weight] size[/line-height] family
            Style t = s;
            t.st &= (uint8_t)~(ST_BOLD | ST_ITALIC | ST_SC);
            bool gotSize = false;
            std::vector<std::string> toks = splitValue(v);
            size_t famFrom = 0;
            for (size_t ti = 0; ti < toks.size(); ++ti) {
                std::string tk = toks[ti];
                size_t sl = tk.find('/');
                std::string lhTok;
                if (sl != std::string::npos && sl > 0) { lhTok = tk.substr(sl + 1); tk = tk.substr(0, sl); }
                if (tk.empty()) continue;
                if (tk == "italic" || tk == "oblique") t.st |= ST_ITALIC;
                else if (tk == "bold" || tk == "bolder") t.st |= ST_BOLD;
                else if (tk == "small-caps") t.st |= ST_SC;
                else if (tk == "normal") continue;
                else if (isdigit((unsigned char)tk[0]) && tk.find_first_not_of("0123456789") == std::string::npos) { if (atoi(tk.c_str()) >= 600) t.st |= ST_BOLD; }
                else if (applyFontSize(t, parentScale, tk)) {
                    gotSize = true; famFrom = ti + 1;
                    float lm;
                    if (!lhTok.empty() && parseLineHeight(lhTok, t.scale, lm)) t.lineMul = lm;
                    break;
                }
            }
            if (gotSize) {
                std::string fl;  // what follows the size is the family list
                for (size_t k = famFrom; k < toks.size(); ++k) { if (k > famFrom) fl += ' '; fl += toks[k]; }
                if (!fl.empty()) t.fam = resolveFamilyList(env, fl);
                s = t;
            }
            break;
        }
        case P_TEXT_ALIGN:
            if (v == "left" || v == "start") s.align = 1;
            else if (v == "center") s.align = 2;
            else if (v == "right" || v == "end") s.align = 3;
            else if (v == "justify" || v == "justify-all") s.align = 4;
            break;
        case P_TEXT_INDENT: {
            auto tk = splitValue(v);
            if (!tk.empty()) { s.indRaw = parseLen(tk[0]); s.indSet = s.indRaw.k != Len::None; }
            break;
        }
        case P_TEXT_TRANSFORM:
            s.tt = v == "uppercase" ? 1 : v == "lowercase" ? 2 : v == "capitalize" ? 3 : 0;
            break;
        case P_TEXT_DECO:
            if (v.find("none") != std::string::npos) s.st &= (uint8_t)~(ST_UNDER | ST_STRIKE);
            if (v.find("underline") != std::string::npos) s.st |= ST_UNDER;
            if (v.find("line-through") != std::string::npos) s.st |= ST_STRIKE;
            break;
        case P_VALIGN:
            if (v == "super") { s.st |= ST_SUP; s.st &= (uint8_t)~ST_SUB; }
            else if (v == "sub") { s.st |= ST_SUB; s.st &= (uint8_t)~ST_SUP; }
            else if (v == "baseline") s.st &= (uint8_t)~(ST_SUP | ST_SUB);
            break;
        case P_WHITE_SPACE:
            if (v == "pre" || v == "pre-wrap" || v == "break-spaces" || v == "pre-line") s.pre = true;
            else if (v == "normal" || v == "nowrap") s.pre = false;
            break;
        case P_MARGIN: { Len f[4] = {s.mt, s.mr, s.mb, s.ml}; applyBox(f, v); s.mt = f[0]; s.mr = f[1]; s.mb = f[2]; s.ml = f[3]; break; }
        case P_PADDING: { Len f[4] = {s.pt, s.pr, s.pb, s.pl}; applyBox(f, v); s.pt = f[0]; s.pr = f[1]; s.pb = f[2]; s.pl = f[3]; break; }
        case P_MARGIN_T: s.mt = parseLen(v); break;
        case P_MARGIN_R: s.mr = parseLen(v); break;
        case P_MARGIN_B: s.mb = parseLen(v); break;
        case P_MARGIN_L: s.ml = parseLen(v); break;
        case P_PADDING_T: s.pt = parseLen(v); break;
        case P_PADDING_R: s.pr = parseLen(v); break;
        case P_PADDING_B: s.pb = parseLen(v); break;
        case P_PADDING_L: s.pl = parseLen(v); break;
        case P_WIDTH: s.width = parseLen(v); break;
        case P_PB_BEFORE:
            s.pageBreak = (v == "always" || v == "page" || v == "left" || v == "right" || v == "recto" || v == "verso");
            break;
        case P_LIST_STYLE: s.listNone = v.find("none") != std::string::npos; break;
        case P_LIST_TYPE: s.listNone = v == "none"; break;
        case P_VISIBILITY: if (v == "hidden" || v == "collapse") s.disp = D_NONE; break;
        default: break;
    }
}

void setLen(Len& l, Len::K k, double v) { l.k = k; l.v = v; }

// the reader's default rules for HTML elements (what a browser's built-in stylesheet does)
void applyUa(Style& s, const std::string& tag, const std::string& alignAttr, float parentScale, bool hidden) {
    static const std::unordered_map<std::string, int> T = {
        {"head", 0}, {"script", 0}, {"style", 0}, {"title", 0}, {"meta", 0}, {"link", 0}, {"base", 0}, {"template", 0}, {"noscript", 0},
        {"rp", 0}, {"rt", 0}, {"datalist", 0}, {"area", 0}, {"param", 0}, {"source", 0}, {"track", 0},
        {"html", 1}, {"body", 1}, {"div", 1}, {"section", 1}, {"article", 1}, {"header", 1}, {"footer", 1}, {"aside", 1}, {"nav", 1},
        {"main", 1}, {"address", 1}, {"figure", 1}, {"figcaption", 1}, {"form", 1}, {"fieldset", 1}, {"legend", 1}, {"details", 1},
        {"summary", 1}, {"dl", 1}, {"dt", 1}, {"hgroup", 1}, {"table", 1}, {"thead", 1}, {"tbody", 1}, {"tfoot", 1}, {"hr", 1},
        {"p", 2}, {"blockquote", 3}, {"pre", 4}, {"ul", 5}, {"ol", 5}, {"menu", 5}, {"dir", 5}, {"li", 6}, {"dd", 7}, {"center", 8},
        {"tr", 9}, {"td", 10}, {"th", 11}, {"caption", 12},
        {"b", 20}, {"strong", 20}, {"i", 21}, {"em", 21}, {"cite", 21}, {"dfn", 21}, {"var", 21}, {"u", 22}, {"ins", 22},
        {"s", 23}, {"strike", 23}, {"del", 23}, {"sup", 24}, {"sub", 25}, {"small", 26}, {"big", 27},
    };
    static const float HS[6] = {1.7f, 1.45f, 1.25f, 1.12f, 1.0f, 1.0f};
    if (tag.size() == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6') {
        int n = tag[1] - '0';
        s.disp = D_BLOCK; s.hlevel = (uint8_t)n; s.st |= ST_BOLD;
        s.scale = parentScale * HS[n - 1];
        setLen(s.mt, Len::Em, 0.9); setLen(s.mb, Len::Em, 0.7);
    } else {
        auto it = T.find(tag);
        if (it != T.end()) switch (it->second) {
            case 0: s.disp = D_NONE; break;
            case 1: s.disp = D_BLOCK; break;
            case 2: s.disp = D_BLOCK; setLen(s.mt, Len::Em, 0.8); setLen(s.mb, Len::Em, 0.8); break;
            case 3: s.disp = D_BLOCK; setLen(s.ml, Len::Em, 1.6); setLen(s.mt, Len::Em, 0.7); setLen(s.mb, Len::Em, 0.7); break;
            case 4: s.disp = D_BLOCK; s.pre = true; setLen(s.mt, Len::Em, 0.7); setLen(s.mb, Len::Em, 0.7); break;
            case 5: s.disp = D_BLOCK; setLen(s.pl, Len::Em, 1.6); setLen(s.mt, Len::Em, 0.7); setLen(s.mb, Len::Em, 0.7); break;
            case 6: s.disp = D_LIST; setLen(s.mt, Len::Em, 0.2); setLen(s.mb, Len::Em, 0.2); break;
            case 7: s.disp = D_BLOCK; setLen(s.ml, Len::Em, 1.6); break;
            case 8: s.disp = D_BLOCK; s.align = 2; break;
            case 9: s.disp = D_ROW; break;
            case 10: s.disp = D_CELL; break;
            case 11: s.disp = D_CELL; s.st |= ST_BOLD; break;
            case 12: s.disp = D_BLOCK; s.align = 2; break;
            case 20: s.st |= ST_BOLD; break;
            case 21: s.st |= ST_ITALIC; break;
            case 22: s.st |= ST_UNDER; break;
            case 23: s.st |= ST_STRIKE; break;
            case 24: s.st |= ST_SUP; s.scale = parentScale * 0.75f; break;
            case 25: s.st |= ST_SUB; s.scale = parentScale * 0.75f; break;
            case 26: s.scale = parentScale * 0.83f; break;
            case 27: s.scale = parentScale * 1.2f; break;
        }
    }
    if (hidden) s.disp = D_NONE;
    if (!alignAttr.empty() && (isBlockDisp(s.disp) || s.disp == D_CELL)) {
        std::string a = lower(alignAttr);
        if (a == "left") s.align = 1; else if (a == "center") s.align = 2; else if (a == "right") s.align = 3; else if (a == "justify") s.align = 4;
    }
}

void finalizeStyle(Style& s) {
    auto be = [&](const Len& l) -> float { return l.k == Len::Em ? (float)l.v * s.scale : l.k == Len::Abs ? (float)l.v : 0.0f; };
    auto fr = [&](const Len& l) -> float { return l.k == Len::Pct ? (float)l.v / 100.0f : 0.0f; };
    if (s.indSet) {
        s.indEm = s.indRaw.k == Len::Pct ? 0.0f : be(s.indRaw);
        s.indFrac = fr(s.indRaw);
    }
    if (!isBlockDisp(s.disp)) { s.ownL = s.ownR = s.ownLF = s.ownRF = s.mtB = s.mbB = 0; return; }
    s.mtB = std::max(0.0f, be(s.mt) + be(s.pt));
    s.mbB = std::max(0.0f, be(s.mb) + be(s.pb));
    s.ownL = be(s.ml) + be(s.pl);
    s.ownR = be(s.mr) + be(s.pr);
    s.ownLF = fr(s.ml) + fr(s.pl);
    s.ownRF = fr(s.mr) + fr(s.pr);
    if (s.width.k == Len::Pct && s.width.v > 0 && s.width.v < 100) {  // a narrower box: centred with auto margins, otherwise left aligned
        float gap = 1.0f - (float)s.width.v / 100.0f;
        bool al = s.ml.k == Len::Auto, ar = s.mr.k == Len::Auto;
        if (al && ar) { s.ownLF += gap / 2; s.ownRF += gap / 2; }
        else if (al) s.ownLF += gap;
        else s.ownRF += gap;
    }
}

// ------------------------------------------------------------------ lexbor DOM helpers
bool hasAttr(lxb_dom_element_t* el, const char* name, std::string* out = nullptr) {
    size_t len = 0;
    const lxb_char_t* v = lxb_dom_element_get_attribute(el, (const lxb_char_t*)name, strlen(name), &len);
    if (!v) return false;
    if (out) out->assign((const char*)v, len);
    return true;
}
std::string getAttr(lxb_dom_element_t* el, const char* name) {
    std::string s;
    hasAttr(el, name, &s);
    return s;
}
std::string elementName(lxb_dom_element_t* el) {
    size_t len = 0;
    const lxb_char_t* n = lxb_dom_element_local_name(el, &len);
    return n ? lower(std::string((const char*)n, len)) : std::string();
}
lxb_dom_node_t* nextPre(lxb_dom_node_t* n, lxb_dom_node_t* root) {  // pre-order successor within root
    if (n->first_child) return n->first_child;
    while (n && n != root) {
        if (n->next) return n->next;
        n = n->parent;
    }
    return nullptr;
}
std::string nodeText(lxb_dom_node_t* el) {
    std::string t;
    for (lxb_dom_node_t* c = el->first_child; c; c = c->next)
        if (c->type == LXB_DOM_NODE_TYPE_TEXT) {
            auto* tx = lxb_dom_interface_text(c);
            t.append((const char*)tx->char_data.data.data, tx->char_data.data.length);
        }
    return t;
}
std::string svgHref(lxb_dom_element_t* el) {
    for (lxb_dom_attr_t* a = lxb_dom_element_first_attribute(el); a; a = lxb_dom_element_next_attribute(a)) {
        size_t nl = 0, vl = 0;
        const lxb_char_t* nm = lxb_dom_attr_qualified_name(a, &nl);
        const lxb_char_t* vv = lxb_dom_attr_value(a, &vl);
        if (!nm || !vv) continue;
        std::string n = lower(std::string((const char*)nm, nl));
        if (n == "xlink:href" || n == "href") return std::string((const char*)vv, vl);
    }
    return std::string();
}

struct Hit {
    uint32_t spec, ord;
    const Rule* rule;
};
struct MatchCtx {
    std::vector<std::vector<Hit>>* hits;
    const Rule* rule;
    uint32_t ord;
};
lxb_status_t onMatch(lxb_dom_node_t* node, lxb_css_selector_specificity_t spec, void* ctx) {
    auto* m = (MatchCtx*)ctx;
    size_t idx = (size_t)(uintptr_t)node->user;
    if (idx > 0 && idx <= m->hits->size()) (*m->hits)[idx - 1].push_back({(uint32_t)spec, m->ord, m->rule});
    return LXB_STATUS_OK;
}

// ------------------------------------------------------------------ the walker
struct Frame {
    Style st;
    bool block = false;
    size_t blocksAt = 0;
    int savedLink = -1;
    bool isList = false, isSvg = false;
};
struct ListCtx { bool ordered; int n; };

struct Walker {
    Chapter& ch;
    DocEnv& env;
    const std::string& dir;

    std::vector<Frame> stack;
    Style root;
    std::vector<ListCtx> lists;
    Block cur;
    bool has = false, pend = false, pendPB = false;
    float pendBefore = 0;
    int link = -1;
    int svgDepth = 0;
    std::string bullet;

    Walker(Chapter& c, DocEnv& e, const std::string& d) : ch(c), env(e), dir(d) { root.disp = D_BLOCK; }

    const Style& top() const { return stack.empty() ? root : stack.back().st; }
    const Style& blockStyle() const {
        for (size_t i = stack.size(); i-- > 0;) if (stack[i].block) return stack[i].st;
        return root;
    }

    static void applyBlockStyle(Block& b, const Style& bs) {
        b.align = bs.align;
        b.lineMul = bs.lineMul;
        b.leftEm = std::max(0.0f, bs.insL + bs.ownL);
        b.rightEm = std::max(0.0f, bs.insR + bs.ownR);
        b.leftFrac = std::max(0.0f, bs.insLF + bs.ownLF);
        b.rightFrac = std::max(0.0f, bs.insRF + bs.ownRF);
        b.firstEm = bs.indEm;
        b.firstFrac = bs.indFrac;
        b.scale = bs.scale;
    }

    void begin() {
        const Style& s = blockStyle();
        cur = Block();
        cur.kind = s.pre ? Block::Pre : (s.hlevel ? Block::Heading : Block::Para);
        cur.level = s.hlevel;
        applyBlockStyle(cur, s);
        cur.before = pendBefore;
        pendBefore = 0;
        cur.pageBreak = pendPB;
        pendPB = false;
        has = true;
        pend = false;
        if (!bullet.empty()) { std::string b = bullet; bullet.clear(); addText(b, s); }
    }

    void addText(const std::string& t, const Style& s) {
        uint8_t st = s.st;
        if (cur.runs.empty() || cur.runs.back().st != st || cur.runs.back().link != link || cur.runs.back().scale != s.scale || cur.runs.back().fam != s.fam) {
            Run r;
            r.st = st; r.link = link; r.scale = s.scale; r.fam = s.fam;
            cur.runs.push_back(std::move(r));
        }
        cur.runs.back().text += t;
    }

    void flush() {
        if (!has) return;
        while (!cur.runs.empty() && cur.runs.back().text.empty()) cur.runs.pop_back();
        if (!cur.runs.empty()) {
            std::string& t = cur.runs.back().text;
            while (!t.empty() && t.back() == ' ') t.pop_back();
            if (t.empty()) cur.runs.pop_back();
        }
        if (!cur.runs.empty()) ch.blocks.push_back(std::move(cur));
        cur = Block();
        has = false;
        pend = false;
    }

    void text(const char* d, size_t n) {
        if (svgDepth > 0) return;
        const Style& s = top();
        std::string t = s.tt ? mapCase(d, n, s.tt) : std::string(d, n);
        for (size_t i = 0; i < t.size(); ++i) {
            char c = t[i];
            if (s.pre) {
                if (!has) begin();
                if (c == '\r') continue;
                if (c == '\n') addText("\n", s);
                else if (c == ' ') addText("\xC2\xA0", s);
                else if (c == '\t') addText("\xC2\xA0\xC2\xA0\xC2\xA0\xC2\xA0", s);
                else addText(std::string(1, c), s);
                continue;
            }
            if (c == ' ' || c == '\n' || c == '\t' || c == '\r') { if (has) pend = true; continue; }
            if (!has) begin();
            if (pend) { addText(" ", s); pend = false; }
            size_t j = i;  // copy a whole stretch of ordinary characters at once
            while (j < t.size() && t[j] != ' ' && t[j] != '\n' && t[j] != '\t' && t[j] != '\r') ++j;
            addText(t.substr(i, j - i), s);
            i = j - 1;
        }
    }

    void lineBreak() {
        if (!has) begin();
        addText("\n", top());
        pend = false;
    }

    void pushImage(const std::string& src, const Style& s, const std::string& widthAttr) {
        if (src.empty() || src.compare(0, 5, "data:") == 0) return;
        flush();
        Block b;
        b.kind = Block::Image;
        b.img = resolvePath(dir, src);
        applyBlockStyle(b, blockStyle());
        b.before = pendBefore;
        pendBefore = 0;
        Len w = s.width;
        if (w.k == Len::None && !widthAttr.empty()) w = parseLen(widthAttr.find('%') != std::string::npos ? widthAttr : widthAttr + "px");
        if (w.k == Len::Pct) b.imgFrac = (float)w.v / 100.0f;
        else if (w.k == Len::Em) b.imgEm = (float)w.v * s.scale;
        else if (w.k == Len::Abs && w.v > 0) b.imgEm = (float)w.v;
        ch.blocks.push_back(std::move(b));
    }

    // returns true when the children should be visited (a frame was pushed)
    bool enter(lxb_dom_node_t* node, const std::vector<Hit>& hits, bool useCss) {
        auto* el = lxb_dom_interface_element(node);
        std::string name = elementName(el);
        bool svg = node->ns == LXB_NS_SVG;
        const Style parent = top();

        // ---- style: inherit, reader defaults, book CSS, inline
        Style s;
        s.scale = parent.scale; s.st = parent.st; s.align = parent.align; s.tt = parent.tt; s.pre = parent.pre; s.fam = parent.fam; s.lineMul = parent.lineMul;
        s.listNone = parent.listNone; s.indEm = parent.indEm; s.indFrac = parent.indFrac;
        s.insL = parent.insL + parent.ownL; s.insR = parent.insR + parent.ownR;
        s.insLF = parent.insLF + parent.ownLF; s.insRF = parent.insRF + parent.ownRF;
        std::string alignAttr;
        hasAttr(el, "align", &alignAttr);
        if (!svg) applyUa(s, name, alignAttr, parent.scale, hasAttr(el, "hidden"));
        if (!svg && (name == "ul" || name == "ol") && !lists.empty()) { setLen(s.mt, Len::Em, 0); setLen(s.mb, Len::Em, 0); }  // nested lists sit tight
        if (!svg && name == "a" && hasAttr(el, "href")) s.st |= ST_UNDER;  // links are underlined unless the book says otherwise
        if (useCss && !svg) {
            struct Ap { int level; uint32_t spec, ord; const Decl* d; };
            std::vector<Ap> ap;
            for (const Hit& h : hits) for (const Decl& d : h.rule->decls) ap.push_back({d.imp ? 2 : 0, h.spec, h.ord, &d});
            std::string style;
            std::vector<Decl> inl;
            if (hasAttr(el, "style", &style)) parseInline(style, inl);
            for (const Decl& d : inl) ap.push_back({d.imp ? 3 : 1, 0, 0, &d});
            if (ap.size() > 1)
                std::stable_sort(ap.begin(), ap.end(), [](const Ap& a, const Ap& b) {
                    if (a.level != b.level) return a.level < b.level;
                    if (a.spec != b.spec) return a.spec < b.spec;
                    return a.ord < b.ord;
                });
            for (const Ap& a : ap) applyDecl(s, parent.scale, *a.d, env);
        }
        finalizeStyle(s);
        if (s.disp == D_NONE && !svg) return false;

        // ---- anchors
        std::string id;
        if (hasAttr(el, "id", &id) && !id.empty()) ch.anchors.emplace(id, (int)ch.blocks.size());
        if (name == "a" && hasAttr(el, "name", &id) && !id.empty()) ch.anchors.emplace(id, (int)ch.blocks.size());

        // ---- elements with special meaning
        if (svg) {
            Frame f;
            f.st = parent;
            f.savedLink = link;
            if (name == "image") { pushImage(svgHref(el), parent, ""); return false; }
            if (name == "svg") { ++svgDepth; f.isSvg = true; }
            stack.push_back(f);
            return true;
        }
        if (name == "br") { lineBreak(); return false; }
        if (name == "hr") {
            flush();
            Block b;
            b.kind = Block::Rule;
            b.before = std::max(pendBefore, 0.6f);
            b.after = 0.6f;
            pendBefore = 0;
            ch.blocks.push_back(std::move(b));
            return false;
        }
        if (name == "img") { pushImage(getAttr(el, "src"), s, getAttr(el, "width")); return false; }

        Frame f;
        f.st = s;
        f.savedLink = link;
        f.block = isBlockDisp(s.disp);
        f.blocksAt = ch.blocks.size();
        if (name == "a") {
            std::string href;
            if (hasAttr(el, "href", &href) && !href.empty()) { ch.links.push_back(href); link = (int)ch.links.size() - 1; }
        }
        if (f.block) {
            flush();
            pendBefore = std::max(pendBefore, s.mtB);
            if (s.pageBreak) pendPB = true;
            if (name == "ul" || name == "ol" || name == "menu" || name == "dir") {
                f.isList = true;
                ListCtx lc{name == "ol", 1};
                std::string start;
                if (lc.ordered && hasAttr(el, "start", &start)) lc.n = atoi(start.c_str());
                lists.push_back(lc);
            }
            if (s.disp == D_LIST && !s.listNone) {
                if (!lists.empty() && lists.back().ordered) bullet = std::to_string(lists.back().n++) + ". ";
                else bullet = "\xE2\x80\xA2 ";
            }
        } else if (s.disp == D_CELL) {
            if (has) pend = true;
        }
        stack.push_back(std::move(f));
        return true;
    }

    void leave() {
        if (stack.empty()) return;
        Frame f = std::move(stack.back());
        stack.pop_back();
        if (f.isSvg && svgDepth > 0) --svgDepth;
        if (f.block) {
            flush();
            if (ch.blocks.size() > f.blocksAt && f.st.mbB > 0) ch.blocks.back().after = std::max(ch.blocks.back().after, f.st.mbB);
            if (f.isList && !lists.empty()) lists.pop_back();
            bullet.clear();
        }
        link = f.savedLink;
    }
};

}  // namespace

// ------------------------------------------------------------------ entry point
void parseChapter(const std::string& html, const std::string& dir, Chapter& out, DocEnv& env) {
    out.blocks.clear();
    out.anchors.clear();
    out.links.clear();

    std::string prepared = prepareHtml(html);
    lxb_html_document_t* doc = lxb_html_document_create();
    if (!doc) return;
    if (lxb_html_document_parse(doc, (const lxb_char_t*)prepared.data(), prepared.size()) != LXB_STATUS_OK)
        elog::warnOnce("html-parse", "A chapter could not be parsed as HTML completely");
    lxb_dom_node_t* root = lxb_dom_interface_node(doc);

    // number the elements so match results can be filed per element; index them by class, id and tag name
    size_t count = 0;
    using NodeList = std::vector<lxb_dom_node_t*>;
    std::unordered_map<std::string, NodeList> byClass, byId, byTag;
    for (lxb_dom_node_t* n = root->first_child; n; n = nextPre(n, root)) {
        if (n->type != LXB_DOM_NODE_TYPE_ELEMENT) continue;
        n->user = (void*)(uintptr_t)(++count);
        if (!env.useBookCss) continue;
        auto* el = lxb_dom_interface_element(n);
        byTag[elementName(el)].push_back(n);
        std::string v;
        if (hasAttr(el, "class", &v)) {
            size_t i = 0;
            while (i < v.size()) {
                while (i < v.size() && isspace((unsigned char)v[i])) ++i;
                size_t j = i;
                while (j < v.size() && !isspace((unsigned char)v[j])) ++j;
                if (j > i) byClass[v.substr(i, j - i)].push_back(n);
                i = j;
            }
        }
        if (hasAttr(el, "id", &v) && !v.empty()) byId[v].push_back(n);
    }

    // gather the stylesheets in document order: <link rel=stylesheet> and <style>
    std::vector<std::shared_ptr<Sheet>> sheets;
    if (env.useBookCss && env.css && env.css->parser) {
        for (lxb_dom_node_t* n = root->first_child; n; n = nextPre(n, root)) {
            if (n->type != LXB_DOM_NODE_TYPE_ELEMENT || n->ns != LXB_NS_HTML) continue;
            auto* el = lxb_dom_interface_element(n);
            std::string name = elementName(el), media;
            if (name != "link" && name != "style") continue;
            if (hasAttr(el, "media", &media)) {
                media = lower(media);
                if (!media.empty() && media.find("all") == std::string::npos && media.find("screen") == std::string::npos) continue;
            }
            if (name == "link") {
                std::string rel, href;
                if (!hasAttr(el, "rel", &rel) || !hasWord(lower(rel), "stylesheet") || !hasAttr(el, "href", &href) || href.empty()) continue;
                if (href.find("://") != std::string::npos) continue;
                sheets.push_back(loadSheetFile(*env.css, resolvePath(dir, href), env));
            } else {
                std::vector<FontFaceDecl> ff;
                std::string css = expandImports(nodeText(n), dir, env, 0, ff);
                sheets.push_back(parseSheet(*env.css, css));
                sheets.back()->fonts = std::move(ff);
            }
        }
    }

    // embedded fonts: hand every @font-face rule of the chapter's stylesheets to the reader before styles are resolved
    if (env.fontFace) for (auto& sh : sheets) for (const FontFaceDecl& f : sh->fonts) env.fontFace(f);

    // match every rule against the document (lexbor's selector engine)
    std::vector<std::vector<Hit>> hits(count);
    if (!sheets.empty() && count) {
        lxb_selectors_t* sel = lxb_selectors_create();
        if (sel && lxb_selectors_init(sel) == LXB_STATUS_OK) {
            uint32_t ord = 0;
            for (auto& sh : sheets)
                for (const Rule& r : sh->rules) {
                    MatchCtx mc{&hits, &r, ord++};
                    for (const Alt& a : r.alts) {
                        lxb_css_selector_list_t* next = a.entry->next;  // test this alternative alone
                        a.entry->next = nullptr;
                        if (a.kind == 0) lxb_selectors_find(sel, root, a.entry, onMatch, &mc);
                        else {
                            auto& idx = a.kind == 1 ? byClass : a.kind == 2 ? byId : byTag;
                            auto it = idx.find(a.key);
                            if (it != idx.end()) for (lxb_dom_node_t* nd : it->second) lxb_selectors_match_node(sel, nd, a.entry, onMatch, &mc);
                        }
                        a.entry->next = next;
                    }
                }
        }
        if (sel) lxb_selectors_destroy(sel, true);
    }

    // walk the DOM and build blocks
    Walker w(out, env, dir);
    static const std::vector<Hit> NO_HITS;
    lxb_dom_node_t* n = root->first_child;
    while (n) {
        bool descend = false;
        if (n->type == LXB_DOM_NODE_TYPE_ELEMENT) {
            size_t idx = (size_t)(uintptr_t)n->user;
            descend = w.enter(n, idx && idx <= hits.size() ? hits[idx - 1] : NO_HITS, env.useBookCss);
        } else if (n->type == LXB_DOM_NODE_TYPE_TEXT || n->type == LXB_DOM_NODE_TYPE_CDATA_SECTION) {
            auto* tx = lxb_dom_interface_text(n);
            w.text((const char*)tx->char_data.data.data, tx->char_data.data.length);
        }
        if (descend && n->first_child) { n = n->first_child; continue; }
        if (descend) w.leave();
        while (n) {
            if (n->next) { n = n->next; break; }
            n = n->parent;
            if (!n || n == root) { n = nullptr; break; }
            w.leave();
        }
    }
    w.flush();
    lxb_html_document_destroy(doc);
}
