#pragma once
// A multi-line code editor drawn with the canvas itself, for the playground:
// caret and selection by keyboard, mouse and finger; clipboard; undo; auto
// indent; and colouring for the canvas script or SVG markup.
//
// Text is UTF-8 and the caret moves by code point. The face is monospace and
// every code point is taken as one cell, which is what code is written in.
#include "../canvas.h"
#include "../window.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace playground {

enum class Syntax : std::uint8_t { Script, Markup };

class Editor {
public:
    static constexpr float kLineH = 19, kPad = 8;

    void setText(std::string text) {
        text_ = clean(std::move(text));
        caret_ = anchor_ = 0;
        scrollX_ = scrollY_ = 0;
        undo_.clear(); redo_.clear();
        changed();
    }
    /// Like setText, but as an edit: undo brings the old text back.
    void replaceText(std::string text) {
        snapshot(0);
        text_ = clean(std::move(text));
        caret_ = anchor_ = 0;
        scrollX_ = scrollY_ = 0;
        changed();
    }
    const std::string& text() const { return text_; }
    void setSyntax(Syntax s) { if (s != syntax_) { syntax_ = s; changed(); } }
    /// The line (1-based) to mark as wrong, or 0.
    void setErrorLine(int line) { errorLine_ = line; }
    bool focused() const { return focused_; }
    void setFocused(bool on) { focused_ = on; blinkStart_ = -1; }

    // Takes this frame's input. `box` is where the editor is drawn, in the
    // window's design units. True when the text changed.
    bool update(Window& w, const WindowRect& box, double now) {
        now_ = now;
        box_ = box;
        const std::string before = text_;
        const bool over = inside(w.mouseX(), w.mouseY());
        if (over && w.wheelDelta() != 0) scrollY_ -= w.wheelDelta() * kLineH * 3;
        const TouchPan& pan = w.touchPan();
        if (pan.active && pan.originX >= box.x && pan.originX < box.x + box.w && pan.originY >= box.y && pan.originY < box.y + box.h) {
            scrollY_ -= pan.dy;
            scrollX_ -= pan.dx;
        }

        if (w.mousePressed(MouseButton::Left)) {
            if (over) {
                if (!focused_) blinkStart_ = -1;
                focused_ = true;
                const std::size_t at = offsetAt(w.mouseX(), w.mouseY());
                // Two presses close together in time and place: a word.
                const bool repeat = now - lastClick_ < 0.4 && std::fabs(w.mouseX() - lastClickX_) < 4 && std::fabs(w.mouseY() - lastClickY_) < 4;
                clicks_ = repeat ? clicks_ + 1 : 1;
                lastClick_ = now; lastClickX_ = w.mouseX(); lastClickY_ = w.mouseY();
                if (clicks_ == 2) selectWord(at);
                else if (clicks_ >= 3) selectLine(at);
                else { caret_ = at; if (!w.shiftHeld()) anchor_ = at; }
                dragging_ = clicks_ == 1;
                preferredCol_ = -1;
                touch();
            } else {
                focused_ = false;
            }
        }
        if (dragging_) {
            if (!w.mouseDown(MouseButton::Left)) dragging_ = false;
            else {
                caret_ = offsetAt(w.mouseX(), w.mouseY());
                // Past an edge, the view follows.
                if (w.mouseY() < box.y) scrollY_ -= kLineH * 0.5f;
                if (w.mouseY() > box.y + box.h) scrollY_ += kLineH * 0.5f;
                keepCaretVisible();
            }
        }
        if (focused_) keyboard(w);
        clampScroll();
        if (text_ != before) { changed(); return true; }
        return false;
    }

    void draw(Canvas& c, double now) {
        now_ = now;
        const WindowRect& b = box_;
        c.save();
        c.setFont("13px monospace");
        cw_ = std::max(1.f, c.measureText("MMMMMMMMMM") / 10);
        const int digits = std::max(2, static_cast<int>(std::to_string(lineCount()).size()));
        gutter_ = digits * cw_ + 18;

        c.setFillStyle(Color{11, 17, 32});
        c.beginPath(); c.roundRect(b.x, b.y, b.w, b.h, 6); c.fill();
        // One clip for the whole editor, and a plain box: a clip costs a
        // mask the size of the canvas, so one per line made this the most
        // expensive thing in the frame. Text scrolled left under the gutter
        // is covered by the gutter, drawn after it.
        c.beginPath(); c.rect(b.x, b.y + 1, b.w, b.h - 2); c.clip();

        const int first = std::max(0, static_cast<int>(scrollY_ / kLineH));
        const int last = std::min(lineCount() - 1, static_cast<int>((scrollY_ + b.h) / kLineH) + 1);
        const std::size_t selA = std::min(caret_, anchor_), selB = std::max(caret_, anchor_);
        const int caretLine = lineOf(caret_);
        const float textX = b.x + gutter_ + kPad - scrollX_;
        c.setTextBaseline("middle");

        for (int ln = first; ln <= last; ++ln) {
            const float y = b.y + kPad + ln * kLineH - scrollY_;
            const std::size_t start = starts_[static_cast<std::size_t>(ln)], end = lineEnd(ln);
            if (ln + 1 == errorLine_) {
                c.setFillStyle(Color{127, 29, 29, 110});
                c.fillRect(b.x + gutter_, y, b.w - gutter_, kLineH);
            } else if (focused_ && ln == caretLine && selA == selB) {
                c.setFillStyle(Color{30, 41, 59, 160});
                c.fillRect(b.x + gutter_, y, b.w - gutter_, kLineH);
            }
            // Selection: this line's part of it, and the newline as a cell.
            if (selA < selB && selA <= end && selB >= start) {
                const std::size_t a = std::max(selA, start), z = std::min(selB, end);
                float x0 = textX + columnOf(start, a) * cw_, x1 = textX + columnOf(start, z) * cw_;
                if (selB > end) x1 += cw_ * 0.6f;
                if (x1 > x0) { c.setFillStyle(Color{37, 99, 235, 120}); c.fillRect(x0, y, x1 - x0, kLineH); }
            }
            // The text, in runs of one colour.
            std::size_t runStart = start;
            int col = 0, runCol = 0;
            for (std::size_t i = start; i <= end; ) {
                const bool done = i == end;
                if (done || classes_[i] != classes_[runStart]) {
                    if (i > runStart) {
                        c.setFillStyle(colourOf(classes_[runStart]));
                        c.fillText(text_.substr(runStart, i - runStart), textX + runCol * cw_, y + kLineH * 0.5f);
                    }
                    if (done) break;
                    runStart = i; runCol = col;
                }
                i = nextCp(i); ++col;
            }
        }
        // The gutter and its line numbers, over any text scrolled under it.
        c.setFillStyle(Color{15, 23, 42});
        c.beginPath(); c.roundRect(b.x, b.y, gutter_, b.h, {Path2D::CornerRadius(6), Path2D::CornerRadius(0), Path2D::CornerRadius(0), Path2D::CornerRadius(6)}); c.fill();
        c.setTextAlign("right");
        for (int ln = first; ln <= last; ++ln) {
            const float y = b.y + kPad + ln * kLineH - scrollY_;
            c.setFillStyle(ln + 1 == errorLine_ ? Color{248, 113, 113} : ln == caretLine && focused_ ? Color{203, 213, 225} : Color{71, 85, 105});
            c.fillText(std::to_string(ln + 1), b.x + gutter_ - 8, y + kLineH * 0.5f);
        }
        c.setTextAlign("start");
        if (errorLine_ > 0 && errorLine_ <= lineCount()) {
            const float y = b.y + kPad + (errorLine_ - 1) * kLineH - scrollY_;
            c.setFillStyle(Color{239, 68, 68});
            c.fillRect(b.x, y + 2, 3, kLineH - 4);
        }

        // The caret, blinking but solid just after it moves.
        if (focused_) {
            if (blinkStart_ < 0) blinkStart_ = now;
            if (std::fmod(now - blinkStart_, 1.06) < 0.6) {
                const int ln = caretLine;
                const float x = textX + columnOf(starts_[static_cast<std::size_t>(ln)], caret_) * cw_;
                const float y = b.y + kPad + ln * kLineH - scrollY_;
                if (x >= b.x + gutter_) { c.setFillStyle(Color{147, 197, 253}); c.fillRect(x - 1, y + 1, 2, kLineH - 2); }
            }
        }
        // Scrollbar.
        const float content = contentHeight();
        if (content > b.h) {
            const float th = std::max(24.f, b.h * b.h / content);
            const float ty = b.y + (b.h - th) * (scrollY_ / (content - b.h));
            c.setFillStyle(Color{100, 116, 139, 120});
            c.beginPath(); c.roundRect(b.x + b.w - 7, ty + 2, 4, th - 4, 2); c.fill();
        }
        c.restore();
        // The border, outside the clip.
        c.setStrokeStyle(focused_ ? Color{59, 130, 246} : Color{51, 65, 85});
        c.setLineWidth(focused_ ? 2.f : 1.f);
        c.beginPath(); c.roundRect(b.x, b.y, b.w, b.h, 6); c.stroke();
        c.setTextBaseline("alphabetic");
    }

private:
    enum Class : std::uint8_t { Plain, Keyword, Number, String, Comment, Known, Call, Punct, Tag, Attr };
    struct Snapshot { std::string text; std::size_t caret, anchor; };

    std::string text_;
    std::vector<std::size_t> starts_{0};
    std::vector<std::uint8_t> classes_;
    std::size_t caret_ = 0, anchor_ = 0;
    int preferredCol_ = -1;
    float scrollX_ = 0, scrollY_ = 0, cw_ = 7.8f, gutter_ = 40;
    WindowRect box_;
    Syntax syntax_ = Syntax::Script;
    int errorLine_ = 0;
    bool focused_ = false, dragging_ = false;
    double now_ = 0, blinkStart_ = -1, lastClick_ = -10, lastEdit_ = -10;
    float lastClickX_ = 0, lastClickY_ = 0;
    int clicks_ = 0;
    char lastKind_ = 0;
    std::vector<Snapshot> undo_, redo_;

    // ----- text geometry -----
    static std::string clean(std::string s) {
        std::string out;
        out.reserve(s.size());
        for (char ch : s) {
            if (ch == '\r') continue;
            if (ch == '\t') { out += "  "; continue; }
            out += ch;
        }
        return out;
    }
    int lineCount() const { return static_cast<int>(starts_.size()); }
    std::size_t lineEnd(int ln) const {
        return ln + 1 < lineCount() ? starts_[static_cast<std::size_t>(ln) + 1] - 1 : text_.size();
    }
    int lineOf(std::size_t at) const {
        return static_cast<int>(std::upper_bound(starts_.begin(), starts_.end(), at) - starts_.begin()) - 1;
    }
    bool continuation(std::size_t i) const { return i < text_.size() && (static_cast<unsigned char>(text_[i]) & 0xC0) == 0x80; }
    std::size_t nextCp(std::size_t i) const { if (i >= text_.size()) return text_.size(); ++i; while (continuation(i)) ++i; return i; }
    std::size_t prevCp(std::size_t i) const { if (i == 0) return 0; --i; while (i > 0 && continuation(i)) --i; return i; }
    int columnOf(std::size_t lineStart, std::size_t at) const {
        int col = 0;
        for (std::size_t i = lineStart; i < at; i = nextCp(i)) ++col;
        return col;
    }
    std::size_t offsetAtColumn(int ln, int col) const {
        std::size_t i = starts_[static_cast<std::size_t>(ln)];
        const std::size_t end = lineEnd(ln);
        while (col > 0 && i < end) { i = nextCp(i); --col; }
        return i;
    }
    std::size_t offsetAt(float x, float y) const {
        const int ln = std::clamp(static_cast<int>(std::floor((y - box_.y - kPad + scrollY_) / kLineH)), 0, lineCount() - 1);
        const float rel = x - (box_.x + gutter_ + kPad - scrollX_);
        return offsetAtColumn(ln, std::max(0, static_cast<int>(std::floor(rel / cw_ + 0.5f))));
    }
    bool inside(float x, float y) const { return x >= box_.x && x < box_.x + box_.w && y >= box_.y && y < box_.y + box_.h; }
    float contentHeight() const { return lineCount() * kLineH + 2 * kPad; }
    void clampScroll() {
        scrollY_ = std::clamp(scrollY_, 0.f, std::max(0.f, contentHeight() - box_.h));
        scrollX_ = std::max(0.f, scrollX_);
    }
    void keepCaretVisible() {
        const int ln = lineOf(caret_);
        const float top = ln * kLineH, viewH = box_.h - 2 * kPad;
        if (top < scrollY_) scrollY_ = top;
        if (top + kLineH > scrollY_ + viewH) scrollY_ = top + kLineH - viewH;
        const float x = columnOf(starts_[static_cast<std::size_t>(ln)], caret_) * cw_;
        const float viewW = box_.w - gutter_ - 2 * kPad;
        if (x < scrollX_) scrollX_ = std::max(0.f, x - 4 * cw_);
        if (x > scrollX_ + viewW) scrollX_ = x - viewW + 4 * cw_;
    }
    void touch() { blinkStart_ = -1; }

    // ----- editing -----
    void snapshot(char kind) {
        // Typing runs and erasing runs undo as one step; anything else alone.
        if (kind != 0 && kind == lastKind_ && now_ - lastEdit_ < 1.0) { lastEdit_ = now_; return; }
        undo_.push_back({text_, caret_, anchor_});
        if (undo_.size() > 200) undo_.erase(undo_.begin());
        redo_.clear();
        lastKind_ = kind;
        lastEdit_ = now_;
    }
    bool hasSelection() const { return caret_ != anchor_; }
    void eraseSelection() {
        const std::size_t a = std::min(caret_, anchor_), b = std::max(caret_, anchor_);
        text_.erase(a, b - a);
        caret_ = anchor_ = a;
        reindex();
    }
    void insert(const std::string& s, char kind) {
        snapshot(kind);
        if (hasSelection()) eraseSelection();
        text_.insert(caret_, s);
        caret_ += s.size();
        anchor_ = caret_;
        reindex();
        preferredCol_ = -1;
        keepCaretVisible();
        touch();
    }
    void eraseRange(std::size_t a, std::size_t b, char kind) {
        if (a >= b) return;
        snapshot(kind);
        text_.erase(a, b - a);
        caret_ = anchor_ = a;
        reindex();
        preferredCol_ = -1;
        keepCaretVisible();
        touch();
    }
    void moveTo(std::size_t at, bool extend) {
        caret_ = std::min(at, text_.size());
        if (!extend) anchor_ = caret_;
        keepCaretVisible();
        touch();
        lastKind_ = 0;
    }
    static bool wordChar(char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '$' || (static_cast<unsigned char>(ch) & 0x80); }
    std::size_t wordLeft(std::size_t i) const {
        while (i > 0 && !wordChar(text_[i - 1])) i = prevCp(i);
        while (i > 0 && wordChar(text_[i - 1])) i = prevCp(i);
        return i;
    }
    std::size_t wordRight(std::size_t i) const {
        while (i < text_.size() && !wordChar(text_[i])) i = nextCp(i);
        while (i < text_.size() && wordChar(text_[i])) i = nextCp(i);
        return i;
    }
    void selectWord(std::size_t at) {
        std::size_t a = at, b = at;
        while (a > 0 && wordChar(text_[a - 1])) a = prevCp(a);
        while (b < text_.size() && wordChar(text_[b])) b = nextCp(b);
        anchor_ = a; caret_ = b;
    }
    void selectLine(std::size_t at) {
        const int ln = lineOf(at);
        anchor_ = starts_[static_cast<std::size_t>(ln)];
        caret_ = ln + 1 < lineCount() ? starts_[static_cast<std::size_t>(ln) + 1] : text_.size();
    }
    std::string indentOf(int ln) const {
        std::size_t i = starts_[static_cast<std::size_t>(ln)];
        const std::size_t s = i, end = lineEnd(ln);
        while (i < end && text_[i] == ' ') ++i;
        return text_.substr(s, i - s);
    }
    // Indents or outdents every line the selection touches by two spaces.
    void shiftLines(bool out) {
        snapshot(0);
        const int a = lineOf(std::min(caret_, anchor_));
        int b = lineOf(std::max(caret_, anchor_));
        // A selection ending at the very start of a line does not take it.
        if (b > a && starts_[static_cast<std::size_t>(b)] == std::max(caret_, anchor_)) --b;
        // Bottom up, so the line starts above each edit stay where they are.
        for (int ln = b; ln >= a; --ln) {
            const std::size_t at = starts_[static_cast<std::size_t>(ln)];
            if (!out) {
                text_.insert(at, "  ");
                for (std::size_t* pos : {&caret_, &anchor_}) if (*pos >= at) *pos += 2;
            } else {
                std::size_t n = 0;
                while (n < 2 && at + n < text_.size() && text_[at + n] == ' ') ++n;
                text_.erase(at, n);
                for (std::size_t* pos : {&caret_, &anchor_}) *pos = *pos >= at + n ? *pos - n : std::min(*pos, at);
            }
        }
        reindex();
        touch();
    }
    void keyboard(Window& w) {
        const bool shift = w.shiftHeld(), cmd = w.ctrlHeld(), alt = w.altHeld();
        if (w.keyPressed(Key::Escape)) { focused_ = false; return; }

        if (cmd && w.keyPressed(Key::A)) { anchor_ = 0; caret_ = text_.size(); touch(); return; }
        if (cmd && (w.keyPressed(Key::C) || w.keyPressed(Key::X)) && hasSelection()) {
            const std::size_t a = std::min(caret_, anchor_), b = std::max(caret_, anchor_);
            w.setClipboardText(text_.substr(a, b - a));
            if (w.keyPressed(Key::X)) eraseRange(a, b, 0);
            return;
        }
        if (cmd && (w.keyTyped(Key::Y) || (w.keyTyped(Key::Z) && shift))) {
            if (!redo_.empty()) {
                undo_.push_back({text_, caret_, anchor_});
                restore(redo_.back()); redo_.pop_back();
            }
            return;
        }
        if (cmd && w.keyTyped(Key::Z)) {
            if (!undo_.empty()) {
                redo_.push_back({text_, caret_, anchor_});
                restore(undo_.back()); undo_.pop_back();
            }
            return;
        }
        const std::string pasted = w.pastedText();
        if (!pasted.empty()) { insert(clean(pasted), 0); return; }

        // A phone keyboard's edits: take back N code points, then insert.
        for (int k = w.typedErase(); k > 0; --k) {
            if (hasSelection()) { eraseRange(std::min(caret_, anchor_), std::max(caret_, anchor_), 'e'); continue; }
            eraseRange(prevCp(caret_), caret_, 'e');
        }
        std::string typed;
        for (char ch : w.typedText()) if (static_cast<unsigned char>(ch) >= 0x20 && ch != 0x7F) typed += ch;
        if (!typed.empty()) {
            // A closing brace on a line of nothing but indent steps it back.
            if (typed == "}" && !hasSelection()) {
                const int ln = lineOf(caret_);
                const std::size_t s = starts_[static_cast<std::size_t>(ln)];
                if (caret_ > s && caret_ - s >= 2 && text_.compare(caret_ - 2, 2, "  ") == 0 && indentOf(ln).size() == caret_ - s) {
                    snapshot('t');
                    text_.erase(caret_ - 2, 2); caret_ -= 2; anchor_ = caret_; reindex();
                }
            }
            insert(typed, 't');
        }

        if (w.keyTyped(Key::Enter)) {
            const int ln = lineOf(caret_);
            std::string indent = indentOf(ln);
            indent.resize(std::min(indent.size(), caret_ - starts_[static_cast<std::size_t>(ln)]));
            const char before = caret_ > 0 ? text_[caret_ - 1] : 0;
            const char after = caret_ < text_.size() ? text_[caret_] : 0;
            const bool opens = syntax_ == Syntax::Script ? (before == '{' || before == '(' || before == '[') : before == '>' && caret_ >= 2 && text_[caret_ - 2] != '/' && openTagBefore();
            if (opens) {
                const bool closes = (before == '{' && after == '}') || (before == '(' && after == ')') || (before == '[' && after == ']') ||
                                    (syntax_ == Syntax::Markup && after == '<' && caret_ + 1 < text_.size() && text_[caret_ + 1] == '/');
                insert("\n" + indent + "  " + (closes ? "\n" + indent : std::string()), 0);
                if (closes) { caret_ -= indent.size() + 1; anchor_ = caret_; keepCaretVisible(); }
            } else {
                insert("\n" + indent, 0);
            }
        }
        if (w.keyPressed(Key::Tab)) {
            const bool multi = hasSelection() && lineOf(caret_) != lineOf(anchor_);
            if (multi || shift) shiftLines(shift);
            else {
                const int col = columnOf(starts_[static_cast<std::size_t>(lineOf(caret_))], caret_);
                insert(col % 2 ? " " : "  ", 0);
            }
        }
        if (w.keyTyped(Key::Backspace)) {
            if (hasSelection()) eraseRange(std::min(caret_, anchor_), std::max(caret_, anchor_), 0);
            else if (cmd || alt) eraseRange(alt ? wordLeft(caret_) : starts_[static_cast<std::size_t>(lineOf(caret_))], caret_, 0);
            else {
                // In leading indent, back to the previous two-space stop.
                const int ln = lineOf(caret_);
                const std::size_t s = starts_[static_cast<std::size_t>(ln)];
                const std::size_t col = caret_ - s;
                if (col > 0 && indentOf(ln).size() >= col) eraseRange(caret_ - ((col % 2) ? 1 : 2), caret_, 'e');
                else eraseRange(prevCp(caret_), caret_, 'e');
            }
        }
        if (w.keyTyped(Key::Delete)) {
            if (hasSelection()) eraseRange(std::min(caret_, anchor_), std::max(caret_, anchor_), 0);
            else eraseRange(caret_, alt ? wordRight(caret_) : nextCp(caret_), 'd');
        }

        const int ln = lineOf(caret_);
        const std::size_t lineStart = starts_[static_cast<std::size_t>(ln)];
        if (w.keyTyped(Key::Left)) {
            if (hasSelection() && !shift) moveTo(std::min(caret_, anchor_), false);
            else moveTo(cmd ? lineStart : alt ? wordLeft(caret_) : prevCp(caret_), shift);
            preferredCol_ = -1;
        }
        if (w.keyTyped(Key::Right)) {
            if (hasSelection() && !shift) moveTo(std::max(caret_, anchor_), false);
            else moveTo(cmd ? lineEnd(ln) : alt ? wordRight(caret_) : nextCp(caret_), shift);
            preferredCol_ = -1;
        }
        const int dir = w.keyTyped(Key::Up) ? -1 : w.keyTyped(Key::Down) ? 1 : 0;
        if (dir) {
            if (cmd) moveTo(dir < 0 ? 0 : text_.size(), shift);
            else {
                if (preferredCol_ < 0) preferredCol_ = columnOf(lineStart, caret_);
                const int target = ln + dir;
                if (target < 0) moveTo(0, shift);
                else if (target >= lineCount()) moveTo(text_.size(), shift);
                else { const int keep = preferredCol_; moveTo(offsetAtColumn(target, preferredCol_), shift); preferredCol_ = keep; }
            }
        }
        if (w.keyTyped(Key::Home)) {
            // First to the first non-blank, then to the very start.
            const std::size_t soft = lineStart + indentOf(ln).size();
            moveTo(cmd ? 0 : caret_ == soft ? lineStart : soft, shift);
        }
        if (w.keyTyped(Key::End)) moveTo(cmd ? text_.size() : lineEnd(ln), shift);
    }
    bool openTagBefore() const {
        // The '>' just typed after closes an opening tag, not </x> or <!-- -->.
        std::size_t i = caret_ - 1;
        while (i > 0 && text_[i] != '<') --i;
        return text_[i] == '<' && i + 1 < text_.size() && text_[i + 1] != '/' && text_[i + 1] != '!' && text_[i + 1] != '?';
    }
    void restore(const Snapshot& s) {
        text_ = s.text;
        caret_ = std::min(s.caret, text_.size());
        anchor_ = std::min(s.anchor, text_.size());
        reindex();
        keepCaretVisible();
        lastKind_ = 0;
        touch();
    }
    void reindex() {
        starts_.assign(1, 0);
        for (std::size_t i = 0; i < text_.size(); ++i) if (text_[i] == '\n') starts_.push_back(i + 1);
    }
    void changed() { reindex(); highlight(); }

    // ----- colouring -----
    static Color colourOf(std::uint8_t k) {
        switch (k) {
            case Keyword: return Color{196, 145, 255};
            case Number: return Color{251, 191, 36};
            case String: return Color{134, 239, 172};
            case Comment: return Color{100, 116, 139};
            case Known: return Color{125, 211, 252};
            case Call: return Color{147, 197, 253};
            case Punct: return Color{148, 163, 184};
            case Tag: return Color{251, 113, 133};
            case Attr: return Color{253, 186, 116};
            default: return Color{226, 232, 240};
        }
    }
    void highlight() {
        classes_.assign(text_.size() + 1, Plain);
        if (syntax_ == Syntax::Script) highlightScript(); else highlightMarkup();
    }
    void paint(std::size_t a, std::size_t b, Class k) { for (std::size_t i = a; i < b && i < classes_.size(); ++i) classes_[i] = k; }
    void highlightScript() {
        static const char* const keywords[] = {"let", "const", "var", "function", "return", "if", "else", "for", "of", "while",
                                               "break", "continue", "new", "true", "false", "null", "undefined"};
        static const char* const known[] = {"ctx", "canvas", "Math", "console", "t", "time", "width", "height", "mouseX", "mouseY", "frame", "PI", "Path2D"};
        const std::string& s = text_;
        const std::size_t n = s.size();
        std::size_t i = 0;
        while (i < n) {
            const char ch = s[i];
            if (ch == '/' && i + 1 < n && s[i + 1] == '/') { const std::size_t e = s.find('\n', i); paint(i, e == std::string::npos ? n : e, Comment); i = e == std::string::npos ? n : e; continue; }
            if (ch == '/' && i + 1 < n && s[i + 1] == '*') { std::size_t e = s.find("*/", i + 2); e = e == std::string::npos ? n : e + 2; paint(i, e, Comment); i = e; continue; }
            if (ch == '"' || ch == '\'' || ch == '`') {
                std::size_t e = i + 1;
                while (e < n && s[e] != ch && (ch == '`' || s[e] != '\n')) { if (s[e] == '\\') ++e; ++e; }
                e = std::min(n, e + 1);
                paint(i, e, String);
                i = e;
                continue;
            }
            if (std::isdigit(static_cast<unsigned char>(ch)) || (ch == '.' && i + 1 < n && std::isdigit(static_cast<unsigned char>(s[i + 1])))) {
                std::size_t e = i;
                while (e < n && (std::isalnum(static_cast<unsigned char>(s[e])) || s[e] == '.')) ++e;
                paint(i, e, Number);
                i = e;
                continue;
            }
            if (std::isalpha(static_cast<unsigned char>(ch)) || ch == '_' || ch == '$') {
                std::size_t e = i;
                while (e < n && (std::isalnum(static_cast<unsigned char>(s[e])) || s[e] == '_' || s[e] == '$')) ++e;
                const std::string word = s.substr(i, e - i);
                Class k = Plain;
                for (const char* kw : keywords) if (word == kw) k = Keyword;
                if (k == Plain) for (const char* kn : known) if (word == kn) k = Known;
                if (k == Plain) {
                    std::size_t f = e;
                    while (f < n && s[f] == ' ') ++f;
                    if (f < n && s[f] == '(') k = Call;
                }
                paint(i, e, k);
                i = e;
                continue;
            }
            if (std::strchr("+-*/%=<>!?:&|.,;()[]{}", ch)) paint(i, i + 1, Punct);
            ++i;
        }
    }
    void highlightMarkup() {
        const std::string& s = text_;
        const std::size_t n = s.size();
        std::size_t i = 0;
        while (i < n) {
            if (s.compare(i, 4, "<!--") == 0) { std::size_t e = s.find("-->", i + 4); e = e == std::string::npos ? n : e + 3; paint(i, e, Comment); i = e; continue; }
            if (s[i] != '<') { ++i; continue; }
            // A tag: its name, then attributes and their values.
            std::size_t e = i + 1;
            if (e < n && (s[e] == '/' || s[e] == '?' || s[e] == '!')) ++e;
            while (e < n && !std::isspace(static_cast<unsigned char>(s[e])) && s[e] != '>' && s[e] != '/') ++e;
            paint(i, e, Tag);
            i = e;
            while (i < n && s[i] != '>') {
                if (s[i] == '"' || s[i] == '\'') {
                    const char q = s[i];
                    std::size_t z = s.find(q, i + 1);
                    z = z == std::string::npos ? n : z + 1;
                    paint(i, z, String);
                    i = z;
                    continue;
                }
                if (s[i] == '/' || s[i] == '=') { paint(i, i + 1, Punct); ++i; continue; }
                if (!std::isspace(static_cast<unsigned char>(s[i]))) {
                    std::size_t z = i;
                    while (z < n && !std::isspace(static_cast<unsigned char>(s[z])) && s[z] != '=' && s[z] != '>' && s[z] != '/') ++z;
                    paint(i, z, Attr);
                    i = z;
                    continue;
                }
                ++i;
            }
            if (i < n) { paint(i, i + 1, Tag); ++i; }
        }
    }
};

}  // namespace playground
