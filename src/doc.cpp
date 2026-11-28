#include "doc.h"
#include <cstring>
#include "epub.h"
#include "xml.h"

namespace {

bool isOneOf(const std::string& n, std::initializer_list<const char*> l) {
    for (auto s : l) if (n == s) return true;
    return false;
}

struct Parser {
    Chapter& ch;
    std::string dir;
    Block cur;
    bool pend = false, has = false;
    int bold = 0, ital = 0, quote = 0, pre = 0, tight = 0, link = -1;
    std::string bullet;
    struct L { bool ordered; int n; };
    std::vector<L> lists;
    struct S { std::string name; bool center; };
    std::vector<S> stack;

    Parser(Chapter& c, const std::string& d) : ch(c), dir(d) {}

    bool centered() const { for (auto& s : stack) if (s.center) return true; return false; }

    void flush() {
        if (has) ch.blocks.push_back(std::move(cur));
        cur = Block();
        has = pend = false;
    }
    void pushBlock(Block&& b) { flush(); ch.blocks.push_back(std::move(b)); }

    std::string& buf(uint8_t st) {
        if (cur.runs.empty() || cur.runs.back().st != st || cur.runs.back().link != link) { cur.runs.emplace_back(); cur.runs.back().st = st; cur.runs.back().link = link; }
        return cur.runs.back().text;
    }
    uint8_t style() const { return (bold > 0 ? ST_BOLD : 0) | (ital > 0 ? ST_ITALIC : 0); }

    void begin() {
        cur.indent = (uint8_t)std::min<size_t>(quote + lists.size(), 6);
        cur.center = centered();
        cur.tight = tight > 0;
        has = true;
        if (!bullet.empty()) { buf(0) += bullet; bullet.clear(); }
    }

    void text(const std::string& raw) {
        std::string t = decodeEntities(raw);
        uint8_t st = style();
        for (char c : t) {
            if (!pre) {
                if (c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f') { if (has) pend = true; continue; }
                if (!has) begin();
                if (pend) { buf(st) += ' '; pend = false; }
                buf(st) += c;
            } else {
                if (c == '\r') continue;
                if (!has) begin();
                if (c == '\n') buf(st) += '\n';
                else if (c == ' ') buf(st) += "\xC2\xA0";
                else if (c == '\t') buf(st) += "\xC2\xA0\xC2\xA0\xC2\xA0\xC2\xA0";
                else buf(st) += c;
            }
        }
    }

    void lineBreak() {
        if (!has) begin();
        buf(style()) += '\n';
        pend = false;
    }

    void image(const std::string& src) {
        if (src.empty() || src.compare(0, 5, "data:") == 0) return;
        Block b; b.kind = Block::Image; b.img = resolvePath(dir, src);
        pushBlock(std::move(b));
    }
};

bool isCentered(const Tok& t) {
    if (t.name == "center") return true;
    if (auto* a = t.get("align")) if (*a == "center") return true;
    if (auto* c = t.get("class")) if (c->find("center") != std::string::npos || c->find("centre") != std::string::npos) return true;
    if (auto* s = t.get("style")) {
        std::string z;
        for (char c : *s) if (c != ' ') z += (char)tolower((unsigned char)c);
        if (z.find("text-align:center") != std::string::npos) return true;
    }
    return false;
}

}  // namespace

void parseChapter(const std::string& html, const std::string& dir, Chapter& out) {
    out.blocks.clear();
    out.anchors.clear();
    out.links.clear();
    Parser P(out, dir);
    Lexer lx(html);
    Tok t;
    std::string skipName;
    int skipDepth = 0;

    while (lx.next(t)) {
        const std::string& n = t.name;
        if (skipDepth > 0) {
            if (n == skipName) {
                if (t.type == Tok::OPEN && !t.selfClose) ++skipDepth;
                else if (t.type == Tok::CLOSE) --skipDepth;
            }
            continue;
        }
        if (t.type == Tok::TEXT) { P.text(t.text); continue; }

        if (t.type == Tok::OPEN) {
            if (auto* id = t.get("id")) out.anchors.emplace(*id, (int)out.blocks.size());
            if (auto* nm = t.get("name")) if (n == "a") out.anchors.emplace(*nm, (int)out.blocks.size());

            if (isOneOf(n, {"head", "script", "style", "title"})) {
                if (!t.selfClose) { skipName = n; skipDepth = 1; }
                continue;
            }
            if (n == "br") { P.lineBreak(); continue; }
            if (n == "hr") { Block b; b.kind = Block::Rule; P.pushBlock(std::move(b)); continue; }
            if (n == "img" || n == "image") {
                auto* s = t.get("src"); if (!s) s = t.get("href");
                if (s) P.image(*s);
                continue;
            }
            if (n == "a" && !t.selfClose) {
                auto* h = t.get("href");
                if (h && !h->empty()) { out.links.push_back(*h); P.link = (int)out.links.size() - 1; }
            }
            if (isOneOf(n, {"b", "strong"})) ++P.bold;
            else if (isOneOf(n, {"i", "em", "cite", "dfn", "var"})) ++P.ital;
            else if (n == "blockquote") { P.flush(); ++P.quote; }
            else if (n == "ul" || n == "ol") { P.flush(); P.lists.push_back({n == "ol", 0}); }
            else if (n == "li") {
                P.flush();
                ++P.tight;
                if (P.lists.empty()) P.bullet = "\xE2\x80\xA2 ";
                else {
                    auto& l = P.lists.back();
                    P.bullet = l.ordered ? std::to_string(++l.n) + ". " : "\xE2\x80\xA2 ";
                }
            }
            else if (n == "pre") { P.flush(); P.cur.kind = Block::Pre; ++P.pre; }
            else if (n.size() == 2 && n[0] == 'h' && n[1] >= '1' && n[1] <= '6') {
                P.flush(); P.cur.kind = Block::Heading; P.cur.level = (uint8_t)(n[1] - '0');
            }
            else if (n == "td" || n == "th") P.pend = P.has;
            else if (isOneOf(n, {"p", "div", "section", "article", "header", "footer", "aside", "nav", "main",
                                 "dl", "dt", "dd", "table", "tr", "figure", "figcaption", "body", "address",
                                 "form", "fieldset", "details", "summary", "center", "caption"}))
                P.flush();

            if (!t.selfClose && !isOneOf(n, {"meta", "link", "input", "col", "area", "base", "wbr", "param"}))
                P.stack.push_back({n, isCentered(t)});
        } else if (t.type == Tok::CLOSE) {
            for (size_t i = P.stack.size(); i-- > 0;)
                if (P.stack[i].name == n) { P.stack.resize(i); break; }
            if (n == "a") P.link = -1;
            if (isOneOf(n, {"b", "strong"})) { if (P.bold > 0) --P.bold; }
            else if (isOneOf(n, {"i", "em", "cite", "dfn", "var"})) { if (P.ital > 0) --P.ital; }
            else if (n == "blockquote") { P.flush(); if (P.quote > 0) --P.quote; }
            else if (n == "ul" || n == "ol") { P.flush(); if (!P.lists.empty()) P.lists.pop_back(); }
            else if (n == "li") { P.flush(); if (P.tight > 0) --P.tight; P.bullet.clear(); }
            else if (n == "pre") { P.flush(); if (P.pre > 0) --P.pre; }
            else if (n == "td" || n == "th") P.pend = P.has;
            else if ((n.size() == 2 && n[0] == 'h' && n[1] >= '1' && n[1] <= '6') ||
                     isOneOf(n, {"p", "div", "section", "article", "header", "footer", "aside", "nav", "main",
                                 "dl", "dt", "dd", "table", "tr", "figure", "figcaption", "body", "address",
                                 "form", "fieldset", "details", "summary", "center", "caption"}))
                P.flush();
        }
    }
    P.flush();
}
