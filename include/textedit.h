// Text editing for single-line fields: caret and selection on UTF-8 text, word movement, undo and redo.
// Pure logic with no drawing, so every rule is easy to test. Offsets are byte offsets into the string and are
// always kept on character boundaries.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace textedit {

enum class Move { Left, Right, WordLeft, WordRight, Home, End };

struct State {
    int caret = 0;       // where typing goes
    int anchor = 0;      // the other end of the selection; equal to caret when nothing is selected
    float scrollX = 0;   // pixels scrolled to the left; kept by the field that draws this
    struct Snap { std::string text; int caret, anchor; };
    std::vector<Snap> undo, redo;
    int lastKind = 0;    // what the last edit was (typing, backspace, delete), so a run of them undoes as one step

    bool hasSel() const { return caret != anchor; }
    int lo() const { return caret < anchor ? caret : anchor; }
    int hi() const { return caret < anchor ? anchor : caret; }
};

// Character boundaries.
int prevChar(const std::string& s, int i);
int nextChar(const std::string& s, int i);
// Word boundaries: runs of letters and digits, runs of punctuation and runs of spaces are separate "words".
int wordLeft(const std::string& s, int i);
int wordRight(const std::string& s, int i);
void wordBounds(const std::string& s, int i, int& a, int& b);   // the word the character at byte i belongs to (for double-click)

void clamp(State& st, const std::string& s);                    // keep caret and anchor inside the text, on boundaries

// Pasted or dropped text made fit for a one-line field: line breaks and tabs become spaces, other control
// characters go, and a numeric field keeps only digits and dots.
std::string sanitize(const std::string& in, bool numeric);

// Changes. Each returns true when the text changed. A typed or pasted string replaces the selection, and
// maxBytes limits the length of the whole text.
bool insert(State& st, std::string& s, const std::string& add, size_t maxBytes);
bool backspace(State& st, std::string& s, bool word);
bool del(State& st, std::string& s, bool word);
bool cut(State& st, std::string& s, std::string& out);          // out gets the removed selection
bool undo(State& st, std::string& s);
bool redo(State& st, std::string& s);

// Moving and selecting. With extend the selection grows from the anchor; without it the selection is dropped.
void move(State& st, const std::string& s, Move m, bool extend);
void selectAll(State& st, const std::string& s);
void setCaret(State& st, const std::string& s, int offset, bool extend);
std::string selected(const State& st, const std::string& s);

// Mouse support: the x position of every character boundary, given the width of each character.
void layout(const std::string& s, const std::function<float(uint32_t)>& advance, std::vector<int>& bounds, std::vector<float>& xs);
int nearest(const std::vector<int>& bounds, const std::vector<float>& xs, float x);   // byte offset of the boundary closest to x
int charAt(const std::vector<int>& bounds, const std::vector<float>& xs, float x);      // byte offset of the character x lies on
float xOf(const std::vector<int>& bounds, const std::vector<float>& xs, int offset);

}  // namespace textedit
