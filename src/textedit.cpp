#include "textedit.h"

#include <algorithm>
#include <cctype>

namespace textedit {
namespace {

bool isCont(unsigned char c) { return (c & 0xC0) == 0x80; }

enum Cls { SPACE, PUNCT, WORD };

// What kind of character starts at byte i. ASCII punctuation is punctuation, everything outside ASCII
// (letters of any script, digits) counts as a word character.
Cls cls(const std::string& s, int i) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) {
        if (std::isspace(c)) return SPACE;
        if (std::ispunct(c)) return PUNCT;
        return WORD;
    }
    if (c == 0xC2 && i + 1 < (int)s.size() && (unsigned char)s[i + 1] == 0xA0) return SPACE;   // no-break space
    return WORD;
}

enum Kind { K_OTHER = 0, K_TYPE = 1, K_BACK = 2, K_DEL = 3 };

void pushUndo(State& st, const std::string& s, int kind) {
    if (kind != K_OTHER && st.lastKind == kind && !st.undo.empty()) { st.redo.clear(); return; }   // joins the run before it
    st.undo.push_back({s, st.caret, st.anchor});
    if (st.undo.size() > 100) st.undo.erase(st.undo.begin());
    st.redo.clear();
}

void eraseRange(State& st, std::string& s, int a, int b) {
    s.erase(a, b - a);
    st.caret = st.anchor = a;
}

}  // namespace

int prevChar(const std::string& s, int i) {
    i = std::min(i, (int)s.size());
    if (i <= 0) return 0;
    --i;
    while (i > 0 && isCont((unsigned char)s[i])) --i;
    return i;
}

int nextChar(const std::string& s, int i) {
    int n = (int)s.size();
    if (i >= n) return n;
    ++i;
    while (i < n && isCont((unsigned char)s[i])) ++i;
    return i;
}

int wordLeft(const std::string& s, int i) {
    i = std::clamp(i, 0, (int)s.size());
    while (i > 0 && cls(s, prevChar(s, i)) == SPACE) i = prevChar(s, i);
    if (i == 0) return 0;
    Cls c = cls(s, prevChar(s, i));
    while (i > 0 && cls(s, prevChar(s, i)) == c) i = prevChar(s, i);
    return i;
}

int wordRight(const std::string& s, int i) {
    int n = (int)s.size();
    i = std::clamp(i, 0, n);
    if (i >= n) return n;
    Cls c = cls(s, i);
    if (c != SPACE) while (i < n && cls(s, i) == c) i = nextChar(s, i);
    while (i < n && cls(s, i) == SPACE) i = nextChar(s, i);
    return i;
}

void wordBounds(const std::string& s, int i, int& a, int& b) {
    int n = (int)s.size();
    i = std::clamp(i, 0, n);
    if (n == 0) { a = b = 0; return; }
    int at = i >= n ? prevChar(s, n) : i;                 // at the very end: the last character
    Cls c = cls(s, at);
    a = at;
    while (a > 0 && cls(s, prevChar(s, a)) == c) a = prevChar(s, a);
    b = nextChar(s, at);
    while (b < n && cls(s, b) == c) b = nextChar(s, b);
}

void clamp(State& st, const std::string& s) {
    int n = (int)s.size();
    auto fix = [&](int& v) {
        v = std::clamp(v, 0, n);
        while (v > 0 && v < n && isCont((unsigned char)s[v])) --v;
    };
    fix(st.caret);
    fix(st.anchor);
}

std::string sanitize(const std::string& in, bool numeric) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        unsigned char c = (unsigned char)in[i];
        if (c == '\r' && i + 1 < in.size() && in[i + 1] == '\n') continue;   // a CRLF is one break
        if (c == '\r' || c == '\n' || c == '\t') { out += ' '; continue; }
        if (c < 0x20 || c == 0x7F) continue;
        if (numeric && !((c >= '0' && c <= '9') || c == '.')) continue;
        out += (char)c;
    }
    return out;
}

bool insert(State& st, std::string& s, const std::string& addIn, size_t maxBytes) {
    clamp(st, s);
    std::string add = addIn;
    size_t keep = s.size() - (size_t)(st.hi() - st.lo());   // what stays of the old text
    size_t room = maxBytes > keep ? maxBytes - keep : 0;
    if (add.size() > room) {
        size_t cut = room;
        while (cut > 0 && isCont((unsigned char)add[cut])) --cut;   // never split a character
        add.resize(cut);
    }
    if (add.empty() && !st.hasSel()) return false;
    if (add.empty() && st.hasSel() && !addIn.empty()) return false;  // no room: leave the selection alone
    pushUndo(st, s, add.size() <= 4 && !st.hasSel() ? K_TYPE : K_OTHER);
    int lo = st.lo(), hi = st.hi();
    s.replace(lo, hi - lo, add);
    st.caret = st.anchor = lo + (int)add.size();
    st.lastKind = add.size() <= 4 ? K_TYPE : K_OTHER;
    return true;
}

bool backspace(State& st, std::string& s, bool word) {
    clamp(st, s);
    if (st.hasSel()) {
        pushUndo(st, s, K_OTHER);
        eraseRange(st, s, st.lo(), st.hi());
        st.lastKind = K_OTHER;
        return true;
    }
    if (st.caret == 0) return false;
    int from = word ? wordLeft(s, st.caret) : prevChar(s, st.caret);
    pushUndo(st, s, word ? K_OTHER : K_BACK);
    eraseRange(st, s, from, st.caret);
    st.lastKind = word ? K_OTHER : K_BACK;
    return true;
}

bool del(State& st, std::string& s, bool word) {
    clamp(st, s);
    if (st.hasSel()) {
        pushUndo(st, s, K_OTHER);
        eraseRange(st, s, st.lo(), st.hi());
        st.lastKind = K_OTHER;
        return true;
    }
    if (st.caret >= (int)s.size()) return false;
    int to = word ? wordRight(s, st.caret) : nextChar(s, st.caret);
    pushUndo(st, s, word ? K_OTHER : K_DEL);
    int at = st.caret;
    s.erase(at, to - at);
    st.caret = st.anchor = at;
    st.lastKind = word ? K_OTHER : K_DEL;
    return true;
}

bool cut(State& st, std::string& s, std::string& out) {
    clamp(st, s);
    if (!st.hasSel()) return false;
    out = selected(st, s);
    pushUndo(st, s, K_OTHER);
    eraseRange(st, s, st.lo(), st.hi());
    st.lastKind = K_OTHER;
    return true;
}

bool undo(State& st, std::string& s) {
    if (st.undo.empty()) return false;
    st.redo.push_back({s, st.caret, st.anchor});
    State::Snap sn = std::move(st.undo.back());
    st.undo.pop_back();
    s = sn.text; st.caret = sn.caret; st.anchor = sn.anchor;
    st.lastKind = K_OTHER;
    clamp(st, s);
    return true;
}

bool redo(State& st, std::string& s) {
    if (st.redo.empty()) return false;
    st.undo.push_back({s, st.caret, st.anchor});
    State::Snap sn = std::move(st.redo.back());
    st.redo.pop_back();
    s = sn.text; st.caret = sn.caret; st.anchor = sn.anchor;
    st.lastKind = K_OTHER;
    clamp(st, s);
    return true;
}

void move(State& st, const std::string& s, Move m, bool extend) {
    clamp(st, s);
    st.lastKind = K_OTHER;
    int to = st.caret;
    switch (m) {
        case Move::Left:
            if (!extend && st.hasSel()) { to = st.lo(); break; }   // a selection collapses to its near edge
            to = prevChar(s, st.caret);
            break;
        case Move::Right:
            if (!extend && st.hasSel()) { to = st.hi(); break; }
            to = nextChar(s, st.caret);
            break;
        case Move::WordLeft: to = wordLeft(s, st.caret); break;
        case Move::WordRight: to = wordRight(s, st.caret); break;
        case Move::Home: to = 0; break;
        case Move::End: to = (int)s.size(); break;
    }
    st.caret = to;
    if (!extend) st.anchor = to;
}

void selectAll(State& st, const std::string& s) {
    st.anchor = 0;
    st.caret = (int)s.size();
    st.lastKind = K_OTHER;
}

void setCaret(State& st, const std::string& s, int offset, bool extend) {
    st.caret = offset;
    if (!extend) st.anchor = offset;
    clamp(st, s);
    st.lastKind = K_OTHER;
}

std::string selected(const State& st, const std::string& s) {
    int lo = std::clamp(st.lo(), 0, (int)s.size()), hi = std::clamp(st.hi(), 0, (int)s.size());
    return s.substr(lo, hi - lo);
}

void layout(const std::string& s, const std::function<float(uint32_t)>& advance, std::vector<int>& bounds, std::vector<float>& xs) {
    bounds.clear(); xs.clear();
    bounds.push_back(0); xs.push_back(0);
    int n = (int)s.size();
    float x = 0;
    for (int i = 0; i < n;) {
        unsigned char c = (unsigned char)s[i];
        int len = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        if (i + len > n) len = n - i;
        uint32_t cp = len == 1 ? c : len == 2 ? (c & 0x1Fu) : len == 3 ? (c & 0x0Fu) : (c & 0x07u);
        for (int k = 1; k < len; ++k) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3Fu);
        x += advance(cp);
        i += len;
        bounds.push_back(i);
        xs.push_back(x);
    }
}

int nearest(const std::vector<int>& bounds, const std::vector<float>& xs, float x) {
    if (bounds.empty()) return 0;
    if (x <= 0) return bounds.front();
    size_t k = std::upper_bound(xs.begin(), xs.end(), x) - xs.begin();   // first boundary right of x
    if (k >= xs.size()) return bounds.back();
    return (x - xs[k - 1] < xs[k] - x) ? bounds[k - 1] : bounds[k];
}

int charAt(const std::vector<int>& bounds, const std::vector<float>& xs, float x) {
    if (bounds.size() < 2) return 0;
    if (x <= 0) return bounds.front();
    size_t k = std::upper_bound(xs.begin(), xs.end(), x) - xs.begin();   // first boundary right of x
    if (k >= bounds.size()) return bounds[bounds.size() - 2];            // past the end: the last character
    return bounds[k - 1];
}

float xOf(const std::vector<int>& bounds, const std::vector<float>& xs, int offset) {
    auto it = std::lower_bound(bounds.begin(), bounds.end(), offset);
    if (it == bounds.end()) return xs.empty() ? 0 : xs.back();
    return xs[it - bounds.begin()];
}

}  // namespace textedit
