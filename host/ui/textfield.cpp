#include "../app/app.h"

namespace app {


// ---------------------------------------------------------------- text editing
// Every text box (Home search, the Organize fields, the Settings folder and the Find box) edits through textedit.h:
// caret and selection with keys and mouse, word moves, copy / cut / paste, undo, double and triple click, and a
// right-click menu. id 1..6 are the fields focusFields() knows, 7 is the Find box.
std::string* fieldStr(int id) {
    switch (id) { case 1: return &A.hsQuery; case 2: return &A.edCat; case 3: return &A.edTags; case 4: return &A.edSeries; case 5: return &A.edNo; case 6: return &A.setPath; case 7: return &A.findQ; }
    return nullptr;
}
App::Editor& edOf(int id) { return id == 7 ? A.findEd : A.fieldEd; }
size_t fieldMax(int id) { return id == 7 ? 200 : 160; }
bool shiftDown() { return IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT); }

// Brings an editor in line with its text: another field, or text changed by something else (a chip, Esc, a reset),
// puts the caret at the end.
void edSync(int id, const std::string& s) {
    App::Editor& e = edOf(id);
    if (e.id != id) { e = App::Editor(); e.id = id; e.st.caret = e.st.anchor = (int)s.size(); e.snap = s; return; }
    if (s != e.snap) { e.st.caret = e.st.anchor = (int)s.size(); e.snap = s; }
    textedit::clamp(e.st, s);
}

void edDone(int id, std::string& s, bool changed) {
    App::Editor& e = edOf(id);
    e.snap = s;
    e.act = GetTime();
    A.dirty = true;
    if (changed && id == 7) runFind(true);
}

void editAction(int id, int act) {
    std::string* s = fieldStr(id);
    if (!s) return;
    edSync(id, *s);
    textedit::State& st = edOf(id).st;
    bool changed = false;
    switch (act) {
        case ED_UNDO: changed = textedit::undo(st, *s); break;
        case ED_REDO: changed = textedit::redo(st, *s); break;
        case ED_COPY: if (st.hasSel()) SetClipboardText(textedit::selected(st, *s).c_str()); break;
        case ED_CUT: { std::string out; if (textedit::cut(st, *s, out)) { SetClipboardText(out.c_str()); changed = true; } break; }
        case ED_PASTE: {
            const char* cb = GetClipboardText();
            if (cb && *cb) changed = textedit::insert(st, *s, textedit::sanitize(cb, id == 5), fieldMax(id));
            break;
        }
        case ED_ALL: textedit::selectAll(st, *s); break;
    }
    edDone(id, *s, changed);
}

// One key press while a text box has the focus. True if it was an editing key.
bool editorKey(int id, int c, bool ctrl, bool shift) {
    std::string* s = fieldStr(id);
    if (!s) return false;
    edSync(id, *s);
    textedit::State& st = edOf(id).st;
    using textedit::Move;
    bool changed = false, handled = true;
    switch (c) {
        case KEY_LEFT: textedit::move(st, *s, ctrl ? Move::WordLeft : Move::Left, shift); break;
        case KEY_RIGHT: textedit::move(st, *s, ctrl ? Move::WordRight : Move::Right, shift); break;
        case KEY_HOME: textedit::move(st, *s, Move::Home, shift); break;
        case KEY_END: textedit::move(st, *s, Move::End, shift); break;
        case KEY_BACKSPACE: changed = textedit::backspace(st, *s, ctrl); break;
        case KEY_DELETE:
            if (shift && !ctrl) { editAction(id, ED_CUT); return true; }   // Shift+Delete cuts, as in other programs
            changed = textedit::del(st, *s, ctrl);
            break;
        case KEY_INSERT:
            if (ctrl) { editAction(id, ED_COPY); return true; }
            if (shift) { editAction(id, ED_PASTE); return true; }
            handled = false;
            break;
        case KEY_A: if (ctrl) textedit::selectAll(st, *s); else handled = false; break;
        case KEY_C: if (ctrl) { editAction(id, ED_COPY); return true; } handled = false; break;
        case KEY_X: if (ctrl) { editAction(id, ED_CUT); return true; } handled = false; break;
        case KEY_V: if (ctrl) { editAction(id, ED_PASTE); return true; } handled = false; break;
        case KEY_Z: if (ctrl) { editAction(id, shift ? ED_REDO : ED_UNDO); return true; } handled = false; break;
        case KEY_Y: if (ctrl) { editAction(id, ED_REDO); return true; } handled = false; break;
        default: handled = false; break;
    }
    if (handled) edDone(id, *s, changed);
    return handled;
}

// A typed character. True if the text changed.
bool edInsertChar(int id, int ch) {
    std::string* s = fieldStr(id);
    if (!s || ch < 32 || ch == 127 || (ch >= 0x80 && ch < 0xA0)) return false;
    if (id == 5 && !((ch >= '0' && ch <= '9') || ch == '.')) return false;
    edSync(id, *s);
    std::string add;
    putUtf8(add, (uint32_t)ch);
    bool changed = textedit::insert(edOf(id).st, *s, add, fieldMax(id));
    edDone(id, *s, false);   // the Find box is searched once per frame, after all typed characters
    return changed;
}

void openFieldMenu(int id) {
    const char* cb = GetClipboardText();   // asked once, when the menu opens
    A.ctxPaste = cb && *cb;
    A.ctxOn = true; A.ctxKind = 1; A.ctxField = id; A.ctxPos = A.mouse; A.dirty = true;
}

// A mouse press (kind 1), or right-press (kind 2), on a text box. tx is where its text starts. mapClick: the box shows its whole
// text, so the click position means something (a long text of a box that is not focused shows only its end).
void edPointer(int id, std::string& s, const std::vector<int>& b, const std::vector<float>& xs, float tx, int kind, bool mapClick) {
    App::Editor& e = edOf(id);
    textedit::State& st = e.st;
    float rel = A.mouse.x - tx + st.scrollX;
    double now = GetTime();
    A.focusSet = true;
    A.dirty = true;
    e.act = now;
    if (kind == 2) {   // right-click: keep a selection that was clicked on, otherwise put the caret there
        int idx = mapClick ? textedit::nearest(b, xs, rel) : (int)s.size();
        if (!(st.hasSel() && idx >= st.lo() && idx <= st.hi())) textedit::setCaret(st, s, idx, false);
        if (id <= 6) A.focus = id;
        openFieldMenu(id);
        return;
    }
    bool again = A.fClickId == id && now - A.fClickT < 0.45 && std::fabs(A.mouse.x - A.fClickX) < 5;
    A.fClickN = again ? A.fClickN % 3 + 1 : 1;
    A.fClickId = id; A.fClickT = now; A.fClickX = A.mouse.x;
    if (A.fClickN == 1) textedit::setCaret(st, s, mapClick ? textedit::nearest(b, xs, rel) : (int)s.size(), shiftDown());
    else if (A.fClickN == 2) {
        int a, c;
        textedit::wordBounds(s, textedit::charAt(b, xs, rel), a, c);
        st.anchor = a; st.caret = c;
    } else textedit::selectAll(st, s);
    A.fDrag = id;
}

// Draws the selection, text and caret of the box with the focus and handles the mouse in it. hit is the whole box,
// the text lives in [tx, tx + tw]; cpad is how much of the box height stays free above and below the caret.
void editField(int id, std::string& s, Rectangle hit, float tx, float tw, float cpad) {
    const Theme& t = TH();
    edSync(id, s);
    App::Editor& e = edOf(id);
    textedit::State& st = e.st;
    std::vector<int> b;
    std::vector<float> xs;
    textedit::layout(s, [](uint32_t cp) { return A.fonts.adv(0, A.uiPx, cp); }, b, xs);
    bool hv = inR(hit);
    if (hv) A.hand = true;
    if (hv && A.rclick) { A.rclick = false; edPointer(id, s, b, xs, tx, 2, true); }
    else if (hv && A.click) { A.click = false; edPointer(id, s, b, xs, tx, 1, true); }
    else if (A.fDrag == id) {
        if (!A.mouseDown) A.fDrag = 0;
        else {   // dragging: the caret follows the mouse; past an end of the box the text scrolls along
            float mx = std::clamp(A.mouse.x, tx - 4, tx + tw + 4);
            int idx = textedit::nearest(b, xs, mx - tx + st.scrollX);
            if (idx != st.caret) { st.caret = idx; e.act = GetTime(); }
            A.dirty = true;
        }
    }
    textedit::clamp(st, s);
    float total = xs.back(), cx = textedit::xOf(b, xs, st.caret);   // keep the caret in view
    if (cx - st.scrollX > tw - 1) st.scrollX = cx - (tw - 1);
    if (cx < st.scrollX) st.scrollX = cx;
    st.scrollX = std::clamp(st.scrollX, 0.0f, std::max(0.0f, total - tw + 2));
    float h = hit.height;
    if (st.hasSel()) {
        float a = std::max(0.0f, textedit::xOf(b, xs, st.lo()) - st.scrollX), c = std::min(tw, textedit::xOf(b, xs, st.hi()) - st.scrollX);
        if (c > a) fill(tx + a, hit.y + h * 0.2f, c - a, h * 0.6f, al(t.accent, 90));
    }
    size_t k0 = std::lower_bound(xs.begin(), xs.end(), st.scrollX - 0.01f) - xs.begin();
    size_t k1 = std::upper_bound(xs.begin(), xs.end(), st.scrollX + tw + 0.01f) - xs.begin();
    if (k1 > 0) --k1;
    if (k1 > k0) label(s.substr(b[k0], b[k1] - b[k0]), tx + xs[k0] - st.scrollX, hit.y, h, 0, A.uiPx, t.fg);
    double now = GetTime();
    if (!st.hasSel() && (now - e.act < 0.5 || ((int)(now * 2)) % 2 == 0))
        fill(tx + cx - st.scrollX, hit.y + h * cpad, std::max(1.0f, A.dpi), h * (1 - 2 * cpad), t.fg);
}
}  // namespace app
