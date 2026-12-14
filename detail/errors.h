#pragma once
// Rendering errors, shown in the application's own frame rather than only
// logged.
//
// canvasReportError() keeps each distinct message once, with a count of its
// repeats, and logs it the first time (stderr natively, console.error on the
// web). canvasDrawErrors() paints the list over a canvas: Window::present()
// does that for every frame it shows, natively and in the browser alike, so
// the error appears even where the page's DOM is not the app's to touch.
//
// Errors the page itself catches (a drawing call that threw, a lost WebGL
// context) wait in Module.cppCanvasErrorPending until C++ next reads the list.
// Only when a canvas cannot show anything at all (it has no context) does the
// page fall back to a <div> banner over it (Module.cppCanvasErrorDom).
//
// canvasShowErrors(false) keeps them to the log; so does
// Module.cppCanvasErrors = false for the page's fallback banner.
//
// Included once, by the backend's translation unit (canvas.cpp or
// canvas_skia.cpp).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

#include "../canvas.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

EM_JS_DEPS(cpp_canvas_errors, "$stringToNewUTF8");
// The page's half.
//   Module.cppCanvasError(m)     logs m the first time and holds it (with its
//                                repeat count) for C++ to draw.
//   Module.cppCanvasErrorDom(m)  the same, and a <div> banner as well: for a
//                                canvas that can show nothing itself.
EM_JS(void, c2d_error_install, (), {
  if (Module.cppCanvasError) return;
  const logged = new Set();
  const pending = Module.cppCanvasErrorPending = new Map();
  Module.cppCanvasError = (message) => {
    const m = String(message);
    if (!logged.has(m)) { logged.add(m); console.error(m); }
    if (pending.has(m) || pending.size < 64) pending.set(m, (pending.get(m) || 0) + 1);
  };
  let box = null;
  Module.cppCanvasErrorDom = (message) => {
    Module.cppCanvasError(message);
    if (Module.cppCanvasErrors === false || typeof document === 'undefined' || !document.body) return;
    if (!box) {
      box = document.createElement('div');
      box.setAttribute('role', 'alert');
      box.dataset.cppCanvasErrors = '1';
      box.style.cssText = 'position:fixed;left:8px;top:8px;z-index:2147483647;box-sizing:border-box;max-width:min(760px,calc(100vw - 16px));max-height:45vh;overflow:auto;' +
        'padding:8px 10px;background:rgba(150,0,0,.94);color:#fff;font:12px/1.45 ui-monospace,Menlo,Consolas,monospace;border-radius:4px;' +
        'white-space:pre-wrap;overflow-wrap:anywhere;text-align:left';
    }
    if (!box.isConnected) { Module.cppDomOwn && Module.cppDomOwn(box); document.body.appendChild(box); }
    const m = String(message);
    if (!box.textContent.split(String.fromCharCode(10)).includes(m)) box.textContent += (box.textContent ? String.fromCharCode(10) : '') + m;
  };
});
// What the page has caught since the last call, as "count<US>message<RS>..."
// (null when nothing), and forgotten.
EM_JS(char*, c2d_error_drain, (), {
  const P = Module.cppCanvasErrorPending;
  if (!P || P.size === 0) return 0;
  let s = '';
  for (const [m, n] of P) s += n + String.fromCharCode(31) + m + String.fromCharCode(30);
  P.clear();
  return stringToNewUTF8(s);
});
EM_JS(void, c2d_error_log, (const char* text), { console.error(UTF8ToString(text)); });
namespace canvas_detail {
inline const bool kErrorsInstalled = (c2d_error_install(), true);
}
#endif

namespace canvas_detail {
struct ErrorLog {
    std::mutex lock;
    std::vector<CanvasError> errors;
    int dropped = 0;
    bool shown = true;
    static ErrorLog& get() { static auto* log = new ErrorLog(); return *log; }
    // True when `message` is new.
    bool add(const std::string& message, int count) {
        std::lock_guard<std::mutex> hold(lock);
        for (CanvasError& e : errors)
            if (e.message == message) { e.count += count; return false; }
        if (errors.size() < 8) errors.push_back({message, count});
        else ++dropped;
        return true;
    }
    // The page's errors, into the list (the page logged them already).
    void takePage() {
#ifdef __EMSCRIPTEN__
        char* raw = c2d_error_drain();
        if (!raw) return;
        const std::string s = raw;
        std::free(raw);
        std::size_t i = 0;
        while (i < s.size()) {
            const std::size_t us = s.find('\x1f', i), rs = s.find('\x1e', i);
            if (us == std::string::npos || rs == std::string::npos || us > rs) break;
            add(s.substr(us + 1, rs - us - 1), std::max(1, std::atoi(s.substr(i, us - i).c_str())));
            i = rs + 1;
        }
#endif
    }
};
}  // namespace canvas_detail

void canvasReportError(const std::string& message) {
    if (!canvas_detail::ErrorLog::get().add(message, 1)) return;
#ifdef __EMSCRIPTEN__
    c2d_error_log(message.c_str());
#else
    std::fprintf(stderr, "%s\n", message.c_str());
#endif
}
std::vector<CanvasError> canvasErrors() {
    auto& log = canvas_detail::ErrorLog::get();
    log.takePage();
    std::lock_guard<std::mutex> hold(log.lock);
    std::vector<CanvasError> out = log.errors;
    if (log.dropped) out.push_back({"+" + std::to_string(log.dropped) + " more (see the log)", 1});
    return out;
}
void canvasClearErrors() {
    auto& log = canvas_detail::ErrorLog::get();
    log.takePage();
    std::lock_guard<std::mutex> hold(log.lock);
    log.errors.clear();
    log.dropped = 0;
}
void canvasShowErrors(bool on) {
    auto& log = canvas_detail::ErrorLog::get();
    std::lock_guard<std::mutex> hold(log.lock);
    log.shown = on;
}
bool canvasShowingErrors() {
    auto& log = canvas_detail::ErrorLog::get();
    std::lock_guard<std::mutex> hold(log.lock);
    return log.shown;
}

bool canvasDrawErrors(Canvas& c, float scale) {
    if (!canvasShowingErrors()) return false;
    const std::vector<CanvasError> errors = canvasErrors();
    if (errors.empty()) return false;
    const float s = scale > 0 ? scale : 1.f;
    const float pad = 8 * s, line = 16 * s, margin = 8 * s;
    const float maxW = std::min(static_cast<float>(c.pixelWidth()) - 2 * margin, 760 * s) - 2 * pad;
    if (maxW <= 0) return false;
    c.save();
    c.resetTransform();
    c.setGlobalAlpha(1);
    c.setGlobalCompositeOperation("source-over");
    c.setFilter("none");
    c.setShadow("transparent", 0);
    c.setFont(std::to_string(static_cast<int>(std::lround(12 * s))) + "px monospace");
    c.setTextAlign("left");
    c.setTextBaseline("top");
    // Word-wrapped to the box; a word wider than the box is cut by characters.
    std::vector<std::string> lines;
    for (const CanvasError& e : errors) {
        const std::string text = e.count > 1 ? e.message + "  (x" + std::to_string(e.count) + ")" : e.message;
        std::string current;
        std::size_t i = 0;
        while (i < text.size()) {
            std::size_t j = text.find_first_of(" \n", i);
            if (j == std::string::npos) j = text.size();
            const std::string word = text.substr(i, j - i);
            const bool hardBreak = j < text.size() && text[j] == '\n';
            i = j < text.size() ? j + 1 : j;
            const std::string attempt = current.empty() ? word : current + " " + word;
            if (current.empty() || c.measureText(attempt) <= maxW) current = attempt;
            else { lines.push_back(current); current = word; }
            while (current.size() > 1 && c.measureText(current) > maxW) {
                std::size_t k = current.size() - 1;
                while (k > 1 && c.measureText(current.substr(0, k)) > maxW) --k;
                lines.push_back(current.substr(0, k));
                current = current.substr(k);
            }
            if (hardBreak) { lines.push_back(current); current.clear(); }
        }
        if (!current.empty()) lines.push_back(current);
        if (lines.size() > 24) break;
    }
    if (lines.size() > 24) { lines.resize(24); lines.back() = "..."; }
    float wide = 0;
    for (const std::string& l : lines) wide = std::max(wide, c.measureText(l));
    c.setFillStyle(Color{255, 0, 0, 255});
    c.fillRect(margin, margin, wide + 2 * pad, line * static_cast<float>(lines.size()) + 2 * pad - (line - 13 * s));
    c.setFillStyle(Color{255, 255, 255, 255});
    for (std::size_t n = 0; n < lines.size(); ++n) c.fillText(lines[n], margin + pad, margin + pad + line * static_cast<float>(n));
    c.restore();
    return true;
}
