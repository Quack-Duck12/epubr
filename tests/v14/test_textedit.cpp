// Unit tests for include/textedit.h (the editing rules of every text box).
// Build and run:  g++ -std=c++17 -Iinclude src/textedit.cpp tests/v14/test_textedit.cpp -o /tmp/test_textedit && /tmp/test_textedit
#include "textedit.h"
#include <cassert>
#include <cstdio>
using namespace textedit;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
    int fails = 0;
    { // typing, selection replace, limits
        State st; std::string s;
        CHECK(insert(st, s, "hello", 20)); CHECK(s == "hello" && st.caret == 5);
        selectAll(st, s); CHECK(st.lo() == 0 && st.hi() == 5);
        CHECK(insert(st, s, "x", 20)); CHECK(s == "x" && st.caret == 1);
        CHECK(!insert(st, s, "", 20));
        s = "abc"; st = State(); st.caret = st.anchor = 3;
        CHECK(insert(st, s, "defgh", 5)); CHECK(s == "abcde");
        CHECK(!insert(st, s, "z", 5));
        // never split a character at the limit
        s = ""; st = State(); CHECK(insert(st, s, "\xC3\xA9\xC3\xA9", 3)); CHECK(s == "\xC3\xA9");
    }
    { // UTF-8 stepping
        std::string s = "a\xC3\xA9" "b\xE2\x82\xAC";  // a é b €
        CHECK(nextChar(s, 0) == 1); CHECK(nextChar(s, 1) == 3); CHECK(prevChar(s, 3) == 1);
        CHECK(prevChar(s, (int)s.size()) == 4); CHECK(prevChar(s, 0) == 0); CHECK(nextChar(s, (int)s.size()) == (int)s.size());
        State st; st.caret = st.anchor = 2; clamp(st, s); CHECK(st.caret == 1);   // 2 is inside é
    }
    { // words
        std::string s = "foo  bar.baz, qux";
        CHECK(wordRight(s, 0) == 5); CHECK(wordRight(s, 5) == 8); CHECK(wordRight(s, 8) == 9); CHECK(wordRight(s, 9) == 12); CHECK(wordRight(s, 12) == 14);
        CHECK(wordRight(s, 14) == 17); CHECK(wordRight(s, 17) == 17);
        CHECK(wordLeft(s, 17) == 14); CHECK(wordLeft(s, 14) == 12); CHECK(wordLeft(s, 12) == 9); CHECK(wordLeft(s, 9) == 8);
        CHECK(wordLeft(s, 8) == 5); CHECK(wordLeft(s, 5) == 0); CHECK(wordLeft(s, 0) == 0);
        int a, b;
        wordBounds(s, 6, a, b); CHECK(a == 5 && b == 8);            // inside bar
        wordBounds(s, 8, a, b); CHECK(a == 8 && b == 9);            // the dot
        wordBounds(s, 3, a, b); CHECK(a == 3 && b == 5);            // the spaces
        wordBounds(s, 17, a, b); CHECK(a == 14 && b == 17);         // end: last word
        wordBounds(s, 3, a, b);
        wordBounds("foo bar", 3, a, b); CHECK(a == 3 && b == 4);   // the space itself
        wordBounds("", 0, a, b); CHECK(a == 0 && b == 0);
    }
    { // movement and selection
        std::string s = "one two"; State st; st.caret = st.anchor = 7;
        move(st, s, Move::WordLeft, true); CHECK(st.caret == 4 && st.anchor == 7);
        move(st, s, Move::Left, false); CHECK(st.caret == 4 && st.anchor == 4);   // collapse to the near edge
        st.caret = 4; st.anchor = 0; move(st, s, Move::Right, false); CHECK(st.caret == 4 && st.anchor == 4);
        st.caret = 4; st.anchor = 0; move(st, s, Move::Left, false); CHECK(st.caret == 0 && st.anchor == 0);
        move(st, s, Move::End, true); CHECK(st.caret == 7 && st.anchor == 0);
        CHECK(selected(st, s) == "one two");
        move(st, s, Move::Home, false); CHECK(st.caret == 0 && !st.hasSel());
    }
    { // deleting
        std::string s = "one two three"; State st; st.caret = st.anchor = 7;
        CHECK(backspace(st, s, true)); CHECK(s == "one  three");
        s = "one two three"; st = State(); st.caret = st.anchor = 4;
        CHECK(del(st, s, true)); CHECK(s == "one three");
        s = "abc"; st = State(); st.caret = st.anchor = 0; CHECK(!backspace(st, s, false)); CHECK(del(st, s, false)); CHECK(s == "bc");
        st.caret = st.anchor = 2; CHECK(!del(st, s, false));
        s = "abcdef"; st = State(); st.anchor = 1; st.caret = 4;
        std::string out; CHECK(cut(st, s, out)); CHECK(out == "bcd" && s == "aef" && st.caret == 1 && !st.hasSel());
        CHECK(!cut(st, s, out));
    }
    { // undo and redo, runs of typing are one step
        std::string s; State st;
        insert(st, s, "a", 50); insert(st, s, "b", 50); insert(st, s, "c", 50);
        CHECK(s == "abc");
        CHECK(undo(st, s)); CHECK(s == "");
        CHECK(redo(st, s)); CHECK(s == "abc");
        insert(st, s, "d", 50); move(st, s, Move::Home, false); insert(st, s, "x", 50);
        CHECK(s == "xabcd");
        CHECK(undo(st, s)); CHECK(s == "abcd");
        CHECK(undo(st, s)); CHECK(s == "abc");
        selectAll(st, s); insert(st, s, "paste", 50); CHECK(s == "paste");
        CHECK(undo(st, s)); CHECK(s == "abc");
        CHECK(!redo(st, s) || s == "paste");
        s = "abc"; st = State(); st.caret = st.anchor = 3;
        backspace(st, s, false); backspace(st, s, false); CHECK(s == "a");
        CHECK(undo(st, s)); CHECK(s == "abc" && st.caret == 3);
        CHECK(!undo(st, s));
    }
    { // sanitize
        CHECK(sanitize("a\r\nb\tc\nd\x01" "e", false) == "a b c de");
        CHECK(sanitize("1,2.5x", true) == "12.5");
        CHECK(sanitize("\xC3\xA9", false) == "\xC3\xA9");
    }
    { // mouse mapping
        std::string s = "ab\xC3\xA9"; std::vector<int> b; std::vector<float> xs;
        layout(s, [](uint32_t cp) { return cp == 0xE9 ? 12.0f : 10.0f; }, b, xs);
        CHECK(b.size() == 4 && xs[3] == 32.0f);
        CHECK(nearest(b, xs, -5) == 0); CHECK(nearest(b, xs, 4) == 0); CHECK(nearest(b, xs, 6) == 1);
        CHECK(nearest(b, xs, 14) == 1); CHECK(nearest(b, xs, 16) == 2); CHECK(nearest(b, xs, 30) == 4); CHECK(nearest(b, xs, 99) == 4);
        CHECK(charAt(b, xs, 5) == 0); CHECK(charAt(b, xs, 15) == 1); CHECK(charAt(b, xs, 25) == 2); CHECK(charAt(b, xs, 99) == 2); CHECK(charAt(b, xs, -3) == 0);
        CHECK(xOf(b, xs, 2) == 20.0f); CHECK(xOf(b, xs, 4) == 32.0f);
        layout("", [](uint32_t) { return 1.0f; }, b, xs); CHECK(nearest(b, xs, 5) == 0);
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
