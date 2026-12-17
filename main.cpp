// cpp_canvas demo and stress test: the same C++ draws natively (SDL window,
// OpenGL or the software rasterizer) and in a browser (WebGL2 or the page's
// Canvas2D).
//
// Four scenes:
//   showcase   gradients, patterns, shadows, filters, layers, text, SVG
//   commands   N items of one kind of drawing call (rects, circles, lines,
//              paths, text, images, gradients, or a mix), all moving
//   svg        N animated SVG documents (SMIL compiled to canvas calls)
//   playground an editor: type canvas commands (JavaScript, by the browser's
//              names) or an SVG document and see it drawn as you type
//              (demo/playground.h)
//
// The panel at the top switches scene, item kind, count, GPU or not, and
// culling, and shows fps, frame time and the ops the frame recorded. Keys:
// Tab scene, G GPU, C culling, Left/Right kind, Up/Down count, digits then
// Enter to type a count, Space pause, H hide the panel, X clear the error
// banner.
//
// While the playground's editor has the keyboard those keys type instead;
// Escape gives them back.
//
// Settings come from the URL in a browser (?scene=commands&kind=circles&
// count=5000&canvas-gpu=0&cull=1, or ?scene=playground&mode=svg) and are kept there as they change; natively
// from flags (--scene commands --kind circles --count 5000 --gpu 0 --cull 1).
//
//   ./canvas_demo              writes canvas-demo.ppm (the showcase)
//   ./canvas_demo --window     opens the interactive window
//   ./canvas_demo --bench 300  draws 300 frames in a hidden window and prints
//                              frame times (with the scene flags above; --ui 1
//                              keeps the panel, --shot out.ppm saves the last)
#include "canvas.h"
#include "demo/playground.h"
#include "svg.h"
#include "window.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

namespace {
constexpr int kDesignW = 1280, kDesignH = 800;
constexpr int kShowW = 800, kShowH = 500;  // the showcase's own space

// ===========================================================================
// Settings: URL query or command-line flags.
// ===========================================================================
#ifdef __EMSCRIPTEN__
EM_JS_DEPS(canvas_demo, "$stringToNewUTF8");
EM_JS(char*, demo_query, (), {
  const s = typeof location !== 'undefined' ? location.search.replace(/^[?]/, '') : '';
  return stringToNewUTF8(s);
});
// Keeps the settings in the address bar, so a reload or a shared link comes
// back to the same test.
EM_JS(void, demo_set_query, (const char* q), {
  if (typeof history === 'undefined' || !history.replaceState) return;
  const s = UTF8ToString(q);
  history.replaceState(null, '', location.pathname + (s ? '?' + s : '') + location.hash);
});
#endif

std::map<std::string, std::string> parseQuery(const std::string& q) {
    std::map<std::string, std::string> out;
    std::size_t i = 0;
    while (i < q.size()) {
        std::size_t amp = q.find('&', i);
        if (amp == std::string::npos) amp = q.size();
        const std::string part = q.substr(i, amp - i);
        const std::size_t eq = part.find('=');
        if (!part.empty()) out[part.substr(0, eq)] = eq == std::string::npos ? "1" : part.substr(eq + 1);
        i = amp + 1;
    }
    return out;
}

// ===========================================================================
// What can be drawn.
// ===========================================================================
enum class Scene { Showcase, Commands, Svg, Playground, Count };
const char* const kSceneNames[] = {"showcase", "commands", "svg", "playground"};
const char* const kSceneLabels[] = {"Showcase", "Canvas commands", "Animated SVG", "Playground"};
const char* const kModeNames[] = {"canvas", "svg"};
const char* const kModeLabels[] = {"Canvas script", "SVG"};

enum class Kind { Rects, Circles, Lines, Paths, Text, Images, Gradients, Mixed, Count };
const char* const kKindNames[] = {"rects", "circles", "lines", "paths", "text", "images", "gradients", "mixed"};

enum class SvgKind { Star, Pulse, Dots, Bars, Morph, Mixed, Count };
const char* const kSvgNames[] = {"star", "pulse", "dots", "bars", "morph", "mixed"};

template <typename E>
E fromName(const std::string& name, const char* const* names, E fallback) {
    for (int i = 0; i < static_cast<int>(E::Count); ++i)
        if (name == names[i]) return static_cast<E>(i);
    return fallback;
}

// A deterministic hash for per-item layout, so a frame is the same picture
// for the same time on every backend.
float hash01(std::uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return static_cast<float>(x & 0xffffff) / static_cast<float>(0x1000000);
}

const Color kPalette[] = {
    {244, 63, 94}, {249, 115, 22}, {234, 179, 8}, {132, 204, 22}, {34, 197, 94}, {20, 184, 166},
    {6, 182, 212}, {59, 130, 246}, {99, 102, 241}, {139, 92, 246}, {217, 70, 239}, {236, 72, 153},
};
constexpr int kPaletteSize = sizeof kPalette / sizeof kPalette[0];

// ----- the showcase ---------------------------------------------------------
const SvgDocument& svgDoc(SvgKind k) {
    static const SvgDocument docs[] = {
        SvgDocument::fromString(R"(
          <svg width="80" height="80" viewBox="-40 -40 80 80">
            <polygon points="0,-32 9,-10 32,-10 14,4 21,28 0,14 -21,28 -14,4 -32,-10 -9,-10"
                     fill="#f43f5e" stroke="#881337" stroke-width="3">
              <animateTransform attributeName="transform" type="rotate" from="0" to="360" dur="3s" repeatCount="indefinite"/>
            </polygon>
          </svg>)"),
        SvgDocument::fromString(R"(
          <svg width="80" height="80" viewBox="0 0 80 80">
            <circle cx="40" cy="40" r="6" fill="none" stroke="#38bdf8" stroke-width="4">
              <animate attributeName="r" values="6;34" dur="1.6s" repeatCount="indefinite"/>
              <animate attributeName="opacity" values="1;0" dur="1.6s" repeatCount="indefinite"/>
            </circle>
            <circle cx="40" cy="40" r="6" fill="none" stroke="#818cf8" stroke-width="4">
              <animate attributeName="r" values="6;34" dur="1.6s" begin="0.8s" repeatCount="indefinite"/>
              <animate attributeName="opacity" values="1;0" dur="1.6s" begin="0.8s" repeatCount="indefinite"/>
            </circle>
            <circle cx="40" cy="40" r="8" fill="#e0f2fe"/>
          </svg>)"),
        SvgDocument::fromString(R"(
          <svg width="80" height="80" viewBox="-40 -40 80 80">
            <g fill="#a3e635">
              <circle cx="0" cy="-28" r="6"><animate attributeName="opacity" values="1;0.15;1" dur="1s" begin="0s" repeatCount="indefinite"/></circle>
              <circle cx="20" cy="-20" r="6"><animate attributeName="opacity" values="1;0.15;1" dur="1s" begin="0.125s" repeatCount="indefinite"/></circle>
              <circle cx="28" cy="0" r="6"><animate attributeName="opacity" values="1;0.15;1" dur="1s" begin="0.25s" repeatCount="indefinite"/></circle>
              <circle cx="20" cy="20" r="6"><animate attributeName="opacity" values="1;0.15;1" dur="1s" begin="0.375s" repeatCount="indefinite"/></circle>
              <circle cx="0" cy="28" r="6"><animate attributeName="opacity" values="1;0.15;1" dur="1s" begin="0.5s" repeatCount="indefinite"/></circle>
              <circle cx="-20" cy="20" r="6"><animate attributeName="opacity" values="1;0.15;1" dur="1s" begin="0.625s" repeatCount="indefinite"/></circle>
              <circle cx="-28" cy="0" r="6"><animate attributeName="opacity" values="1;0.15;1" dur="1s" begin="0.75s" repeatCount="indefinite"/></circle>
              <circle cx="-20" cy="-20" r="6"><animate attributeName="opacity" values="1;0.15;1" dur="1s" begin="0.875s" repeatCount="indefinite"/></circle>
            </g>
          </svg>)"),
        SvgDocument::fromString(R"(
          <svg width="80" height="80" viewBox="0 0 80 80">
            <rect x="8" y="20" width="12" height="40" rx="3" fill="#fbbf24">
              <animate attributeName="height" values="40;12;40" dur="0.9s" repeatCount="indefinite"/>
              <animate attributeName="y" values="20;34;20" dur="0.9s" repeatCount="indefinite"/>
            </rect>
            <rect x="26" y="20" width="12" height="40" rx="3" fill="#f97316">
              <animate attributeName="height" values="40;12;40" dur="0.9s" begin="0.15s" repeatCount="indefinite"/>
              <animate attributeName="y" values="20;34;20" dur="0.9s" begin="0.15s" repeatCount="indefinite"/>
            </rect>
            <rect x="44" y="20" width="12" height="40" rx="3" fill="#ef4444">
              <animate attributeName="height" values="40;12;40" dur="0.9s" begin="0.3s" repeatCount="indefinite"/>
              <animate attributeName="y" values="20;34;20" dur="0.9s" begin="0.3s" repeatCount="indefinite"/>
            </rect>
            <rect x="62" y="20" width="12" height="40" rx="3" fill="#ec4899">
              <animate attributeName="height" values="40;12;40" dur="0.9s" begin="0.45s" repeatCount="indefinite"/>
              <animate attributeName="y" values="20;34;20" dur="0.9s" begin="0.45s" repeatCount="indefinite"/>
            </rect>
          </svg>)"),
        SvgDocument::fromString(R"(
          <svg width="80" height="80" viewBox="0 0 80 80">
            <path stroke="#ffffff" stroke-width="2" fill="#14b8a6"
                  d="M40 8 C58 8 72 22 72 40 C72 58 58 72 40 72 C22 72 8 58 8 40 C8 22 22 8 40 8 Z">
              <animate attributeName="d" dur="2.4s" repeatCount="indefinite"
                values="M40 8 C58 8 72 22 72 40 C72 58 58 72 40 72 C22 72 8 58 8 40 C8 22 22 8 40 8 Z;
                        M40 18 C70 0 80 30 62 44 C76 70 46 78 36 64 C10 80 0 52 18 40 C4 16 26 4 40 18 Z;
                        M40 8 C58 8 72 22 72 40 C72 58 58 72 40 72 C22 72 8 58 8 40 C8 22 22 8 40 8 Z"/>
              <animate attributeName="fill" values="#14b8a6;#8b5cf6;#14b8a6" dur="2.4s" repeatCount="indefinite"/>
            </path>
          </svg>)"),
    };
    return docs[static_cast<int>(k) % 5];
}

const Canvas& checkerTile() {
    static Canvas t = [] {
        Canvas c = Canvas::createVirtual(24, 24);
        c.setFillStyle(Color{226, 232, 240}); c.fillRect(0, 0, 24, 24);
        c.setFillStyle(Color{203, 213, 225}); c.fillRect(0, 0, 12, 12); c.fillRect(12, 12, 12, 12);
        return c;
    }();
    return t;
}

const Canvas& sprite() {
    static Canvas s = [] {
        Canvas c = Canvas::createVirtual(32, 32);
        c.clearRect(0, 0, 32, 32);
        CanvasGradient g = c.createRadialGradient(12, 11, 2, 16, 16, 16);
        g.addColorStop(0, Color{255, 255, 255});
        g.addColorStop(0.35f, Color{250, 204, 21});
        g.addColorStop(1, Color{194, 65, 12});
        c.setFillStyle(g);
        c.fillCircle(16, 16, 15);
        c.setStrokeStyle(Color{124, 45, 18}); c.setLineWidth(2); c.strokeCircle(16, 16, 14);
        return c;
    }();
    return s;
}

void drawShowcase(Canvas& c, float t, float mouseX, float mouseY) {
    c.setFillStyle(c.createPattern(checkerTile(), "repeat"));
    c.fillRect(0, 0, kShowW, kShowH);
    CanvasGradient sky = c.createLinearGradient(0, 0, 0, kShowH);
    sky.addColorStop(0, "rgb(30 64 175 / 0.85)");
    sky.addColorStop(1, "rgb(147 197 253 / 0.35)");
    c.setFillStyle(sky);
    c.fillRect(0, 0, kShowW, kShowH);

    c.save();
    c.setShadow("rgba(15, 23, 42, 0.45)", 24, 0, 10);
    c.setFillStyle("#f8fafc");
    c.beginPath(); c.roundRect(40, 40, 330, 200, {Path2D::CornerRadius(28), Path2D::CornerRadius(6)}); c.fill();
    c.restore();
    c.setFillStyle("#0f172a"); c.setFont("bold 26px sans-serif"); c.fillText("cpp_canvas", 66, 92);
    c.setFont("15px sans-serif"); c.setFillStyle("#334155");
    c.fillText("One Canvas 2D API: native and browser.", 66, 122);
    c.fillText("Gradients, patterns, shadows, filters,", 66, 146);
    c.fillText("blend modes, layers, kerned text.", 66, 168);
    c.setFont("12px monospace"); c.setFillStyle("#64748b");
    c.fillText("Move the pointer: the orbs follow it.", 66, 214);

    c.save();
    c.setGlobalCompositeOperation("screen");
    for (int i = 0; i < 3; ++i) {
        const float a = t * 0.9f + i * 2.094f;
        const float x = mouseX + std::cos(a) * 70, y = mouseY + std::sin(a) * 70;
        CanvasGradient orb = c.createRadialGradient(x, y, 4, x, y, 90);
        const Color colours[3] = {Color{244, 63, 94}, Color{34, 197, 94}, Color{59, 130, 246}};
        orb.addColorStop(0, colours[i]);
        orb.addColorStop(1, Color{colours[i].r, colours[i].g, colours[i].b, 0});
        c.setFillStyle(orb);
        c.fillCircle(x, y, 90);
    }
    c.restore();

    c.save();
    c.setLineWidth(6); c.setLineCap("round"); c.setLineDash({18, 12}); c.setLineDashOffset(-t * 40);
    c.setStrokeStyle("#fbbf24");
    c.beginPath();
    for (int i = 0; i <= 60; ++i) c.lineTo(420 + i * 6.f, 420 + 40 * std::sin(i * 0.25f + t * 2));
    c.stroke();
    c.restore();
    CanvasGradient wheel = c.createConicGradient(t, 640, 150);
    for (int i = 0; i <= 6; ++i) {
        const float h = i / 6.f;
        wheel.addColorStop(h, "hsl(" + std::to_string(static_cast<int>(h * 360)) + " 90% 55%)");
    }
    c.setFillStyle(wheel); c.fillCircle(640, 150, 80);

    c.save();
    c.setFilter("drop-shadow(0 6px 6px rgb(0 0 0 / 0.4))");
    c.beginLayer();
    c.setFillStyle("#a855f7"); c.fillCircle(150, 360, 60);
    c.setFillStyle("#ec4899"); c.fillCircle(210, 360, 60);
    c.endLayer();
    c.restore();

    svgDoc(SvgKind::Star).renderFitted(c, 300, 300, 120, 120, t);
}

// ----- N drawing calls ------------------------------------------------------
const Path2D& starPath() {
    static const Path2D p = [] {
        Path2D s;
        for (int i = 0; i < 10; ++i) {
            const float r = i % 2 ? 0.45f : 1.f, a = static_cast<float>(i) * 0.6283185f - 1.5707963f;
            if (i == 0) s.moveTo(r * std::cos(a), r * std::sin(a)); else s.lineTo(r * std::cos(a), r * std::sin(a));
        }
        s.closePath();
        return s;
    }();
    return p;
}

void drawItem(Canvas& c, Kind kind, int i, float x, float y, float size, float t) {
    const Color col = kPalette[i % kPaletteSize];
    switch (kind) {
        case Kind::Rects:
            c.setFillStyle(col);
            c.fillRect(x - size * 0.5f, y - size * 0.5f, size, size);
            break;
        case Kind::Circles:
            c.setFillStyle(col);
            c.fillCircle(x, y, size * 0.5f);
            break;
        case Kind::Lines: {
            const float a = t * 2 + i;
            c.setStrokeStyle(col);
            c.beginPath();
            c.moveTo(x - std::cos(a) * size, y - std::sin(a) * size);
            c.lineTo(x + std::cos(a) * size, y + std::sin(a) * size);
            c.stroke();
            break;
        }
        case Kind::Paths:
            c.save();
            c.translate(x, y);
            c.rotate(t * (i % 2 ? 1.f : -1.f) + i);
            c.scale(size * 0.6f, size * 0.6f);
            c.setFillStyle(col);
            c.fill(starPath());
            c.restore();
            break;
        case Kind::Text:
            c.setFillStyle(col);
            c.fillText("item " + std::to_string(i), x, y);
            break;
        case Kind::Images:
            c.drawCanvas(sprite(), x - size * 0.5f, y - size * 0.5f, size, size);
            break;
        case Kind::Gradients: {
            CanvasGradient g = c.createRadialGradient(x - size * 0.2f, y - size * 0.2f, 0, x, y, size * 0.6f);
            g.addColorStop(0, Color{255, 255, 255});
            g.addColorStop(1, col);
            c.setFillStyle(g);
            c.fillCircle(x, y, size * 0.5f);
            break;
        }
        case Kind::Mixed:
        case Kind::Count:
            drawItem(c, static_cast<Kind>(i % 7), i, x, y, size, t);
            break;
    }
}

// Items spread over the box, each drifting on its own small orbit.
void drawCommands(Canvas& c, Kind kind, int count, float t, float bx, float by, float bw, float bh) {
    if (count <= 0 || bw <= 0 || bh <= 0) return;
    // Smaller as there are more, down to a few units, so the screen does not
    // become one solid colour (which culling would then make trivially cheap).
    const float size = std::clamp(std::sqrt(bw * bh / static_cast<float>(count)) * 0.7f, 4.f, 48.f);
    c.setLineWidth(std::max(1.f, size * 0.12f));
    c.setLineCap("round");
    c.setFont(std::to_string(static_cast<int>(std::clamp(size * 0.6f, 9.f, 18.f))) + "px sans-serif");
    c.setTextAlign("center");
    c.setTextBaseline("middle");
    for (int i = 0; i < count; ++i) {
        const std::uint32_t h = static_cast<std::uint32_t>(i) * 2654435761U;
        const float px = hash01(h), py = hash01(h + 1), ph = hash01(h + 2) * 6.2831853f, sp = 0.5f + hash01(h + 3);
        const float orbit = size * 1.5f;
        const float x = bx + size + px * (bw - 2 * size) + std::cos(t * sp + ph) * orbit;
        const float y = by + size + py * (bh - 2 * size) + std::sin(t * sp * 1.3f + ph) * orbit;
        drawItem(c, kind, i, x, y, size, t);
    }
    c.setTextAlign("start");
    c.setTextBaseline("alphabetic");
}

// ----- N animated SVGs ------------------------------------------------------
void drawSvgs(Canvas& c, SvgKind kind, int count, float t, float bx, float by, float bw, float bh) {
    if (count <= 0 || bw <= 0 || bh <= 0) return;
    // A grid that fits them all: columns from the box's aspect ratio.
    const int cols = std::max(1, static_cast<int>(std::ceil(std::sqrt(count * bw / bh))));
    const int rows = (count + cols - 1) / cols;
    const float cell = std::min(bw / cols, bh / rows);
    const float ox = bx + (bw - cell * cols) * 0.5f, oy = by + (bh - cell * rows) * 0.5f;
    for (int i = 0; i < count; ++i) {
        const SvgKind k = kind == SvgKind::Mixed ? static_cast<SvgKind>(i % 5) : kind;
        const float x = ox + (i % cols) * cell, y = oy + static_cast<float>(i / cols) * cell;
        // Each one a little out of step with its neighbours.
        svgDoc(k).renderFitted(c, x + cell * 0.05f, y + cell * 0.05f, cell * 0.9f, cell * 0.9f, t + hash01(static_cast<std::uint32_t>(i)) * 3);
    }
}

// ===========================================================================
// The panel: immediate-mode buttons drawn with the same canvas.
// ===========================================================================
struct Ui {
    Canvas* c = nullptr;
    float mx = 0, my = 0;
    bool clicked = false;     // the pointer went down this frame
    bool consumed = false;    // ... and landed on the panel
    float x0 = 0, x = 0, y = 0, right = 0, rowH = 26, gap = 6;

    void begin(Canvas& canvas, float left, float top, float maxRight, float mouseX, float mouseY, bool pressed) {
        c = &canvas; mx = mouseX; my = mouseY; clicked = pressed; consumed = false;
        x0 = x = left; y = top; right = maxRight;
    }
    void newline() { x = x0; y += rowH + gap; }
    bool hit(float bx, float by, float bw, float bh) const { return mx >= bx && mx < bx + bw && my >= by && my < by + bh; }
    // Wraps to a new row when the item would cross the right edge.
    void place(float w) { if (x > x0 && x + w > right) newline(); }

    void label(const std::string& text, Color colour = Color{148, 163, 184}) {
        c->setFont("13px sans-serif");
        const float w = c->measureText(text);
        place(w);
        c->setFillStyle(colour);
        c->setTextBaseline("middle");
        c->fillText(text, x, y + rowH * 0.5f);
        x += w + gap;
    }
    bool button(const std::string& text, bool active = false, float minW = 0) {
        c->setFont("13px sans-serif");
        const float w = std::max(minW, c->measureText(text) + 18);
        place(w);
        const bool over = hit(x, y, w, rowH);
        c->setFillStyle(active ? Color{59, 130, 246} : over ? Color{51, 65, 85} : Color{30, 41, 59});
        c->beginPath(); c->roundRect(x, y, w, rowH, 5); c->fill();
        if (!active) { c->setStrokeStyle(Color{71, 85, 105}); c->setLineWidth(1); c->stroke(); }
        c->setFillStyle(active ? Color{255, 255, 255} : Color{226, 232, 240});
        c->setTextAlign("center"); c->setTextBaseline("middle");
        c->fillText(text, x + w * 0.5f, y + rowH * 0.5f);
        c->setTextAlign("start");
        const bool pressed = over && clicked;
        if (pressed) consumed = true;
        x += w + gap;
        return pressed;
    }
    // A text field; true when clicked (to start editing).
    bool field(const std::string& text, bool editing, float w) {
        place(w);
        const bool over = hit(x, y, w, rowH);
        c->setFillStyle(Color{15, 23, 42});
        c->beginPath(); c->roundRect(x, y, w, rowH, 5); c->fill();
        c->setStrokeStyle(editing ? Color{96, 165, 250} : over ? Color{100, 116, 139} : Color{71, 85, 105});
        c->setLineWidth(editing ? 2.f : 1.f); c->stroke();
        c->setFont("bold 13px monospace");
        c->setFillStyle(Color{248, 250, 252});
        c->setTextAlign("right"); c->setTextBaseline("middle");
        c->fillText(text, x + w - 8, y + rowH * 0.5f);
        c->setTextAlign("start");
        const bool pressed = over && clicked;
        if (pressed) consumed = true;
        x += w + gap;
        return pressed;
    }
};

std::string withCommas(long long n) {
    std::string s = std::to_string(n), out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (i && (s.size() - i) % 3 == 0) out += ',';
        out += s[i];
    }
    return out;
}

// The 1-2-5 ladder, for the count's up and down.
int stepCount(int n, int dir) {
    static const int steps[] = {0, 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000, 200000};
    constexpr int kSteps = sizeof steps / sizeof steps[0];
    if (dir > 0) { for (int s : steps) if (s > n) return s; return steps[kSteps - 1]; }
    for (int k = kSteps - 1; k >= 0; --k) if (steps[k] < n) return steps[k];
    return 0;
}

// ===========================================================================
// The app.
// ===========================================================================
struct Settings {
    Scene scene = Scene::Showcase;
    Kind kind = Kind::Circles;
    SvgKind svg = SvgKind::Mixed;
    int commandCount = 2000;
    int svgCount = 100;
    bool gpu = true;
    bool cull = true;
    bool paused = false;
    bool panel = true;
    playground::Mode mode = playground::Mode::Canvas;
};

struct App {
    Window window;
    Settings s;
    // How much of the frame's top the custom title bar covers, this frame.
    float barInset = 0;
    // --tabs: the scenes are tabs in the custom title bar, drawn by the frame.
    bool tabs = false;
    // The GPU switch waits for the start of the next frame: it replaces the
    // canvas, which this frame is still drawing on.
    int pendingGpu = -1;
    float animTime = 0;
    double lastTime = 0;
    bool editing = false;
    std::string editText;
    playground::Playground playground;
    bool wasPlayground = false;
    // A hidden window's present() shows nothing, so it may skip the work:
    // the bench flushes the canvas itself so the drawing is really done.
    bool bench = false;

    // Rolling numbers for the panel.
    std::vector<double> history = std::vector<double>(180, 0.0);
    std::size_t historyAt = 0;
    double windowStart = 0;
    int windowFrames = 0;
    double sumDraw = 0, sumPresent = 0, sumFrame = 0;
    double fps = 0, drawMs = 0, presentMs = 0, frameMs = 0;
    int sceneOps = 0, totalOps = 0, culled = 0, gpuDraws = 0;

    int& count() { return s.scene == Scene::Svg ? s.svgCount : s.commandCount; }
    int maxCount() const { return s.scene == Scene::Svg ? 20000 : 200000; }

    std::string query() const {
        std::string q = std::string("scene=") + kSceneNames[static_cast<int>(s.scene)];
        q += std::string("&kind=") + kKindNames[static_cast<int>(s.kind)];
        q += "&count=" + std::to_string(s.commandCount);
        q += std::string("&svg=") + kSvgNames[static_cast<int>(s.svg)];
        q += "&svgs=" + std::to_string(s.svgCount);
        q += std::string("&canvas-gpu=") + (s.gpu ? "1" : "0");
        q += std::string("&cull=") + (s.cull ? "1" : "0");
        q += std::string("&mode=") + kModeNames[static_cast<int>(s.mode)];
        if (!s.panel) q += "&ui=0";
        return q;
    }
    void saveSettings() const {
#ifdef __EMSCRIPTEN__
        demo_set_query(query().c_str());
#endif
    }
    void load(const std::map<std::string, std::string>& m) {
        auto get = [&](const char* k) -> const std::string* { auto it = m.find(k); return it == m.end() ? nullptr : &it->second; };
        auto num = [](const std::string& v, int lo, int hi, int fallback) {
            char* end = nullptr;
            const long n = std::strtol(v.c_str(), &end, 10);
            return end && end != v.c_str() ? static_cast<int>(std::clamp<long>(n, lo, hi)) : fallback;
        };
        if (auto v = get("scene")) s.scene = fromName(*v, kSceneNames, s.scene);
        if (auto v = get("kind")) s.kind = fromName(*v, kKindNames, s.kind);
        if (auto v = get("svg")) s.svg = fromName(*v, kSvgNames, s.svg);
        if (auto v = get("count")) s.commandCount = num(*v, 0, 200000, s.commandCount);
        if (auto v = get("svgs")) s.svgCount = num(*v, 0, 20000, s.svgCount);
        if (auto v = get("canvas-gpu")) s.gpu = *v != "0";
        if (auto v = get("gpu")) s.gpu = *v != "0";
        if (auto v = get("cull")) s.cull = *v != "0";
        if (auto v = get("ui")) s.panel = *v != "0";
        if (auto v = get("paused")) s.paused = *v != "0";
        if (auto v = get("mode")) s.mode = *v == "svg" ? playground::Mode::Svg : playground::Mode::Canvas;
        playground.setMode(s.mode);
    }
    void setMode(playground::Mode m) { s.mode = m; playground.setMode(m); saveSettings(); }

    void setCount(int n) { count() = std::clamp(n, 0, maxCount()); saveSettings(); }
    void commitEdit() {
        if (editing && !editText.empty()) setCount(std::atoi(editText.c_str()));
        editing = false; editText.clear();
    }

    void handleKeys() {
        const Window& w = window;
        // The playground's editor types every key; the hotkeys wait.
        if (s.scene == Scene::Playground && playground.wantsKeyboard()) return;
        const bool counted = s.scene == Scene::Commands || s.scene == Scene::Svg;
        // Digits type a count; Enter takes it, Escape drops it.
        for (char ch : w.typedText())
            if (ch >= '0' && ch <= '9' && counted) {
                if (!editing) { editing = true; editText.clear(); }
                if (editText.size() < 6) editText += ch;
            }
        if (editing) {
            if (w.keyTyped(Key::Backspace) && !editText.empty()) editText.pop_back();
            if (w.keyPressed(Key::Enter)) commitEdit();
            if (w.keyPressed(Key::Escape)) { editing = false; editText.clear(); }
            return;
        }
        if (w.keyPressed(Key::Tab)) { s.scene = static_cast<Scene>((static_cast<int>(s.scene) + 1) % static_cast<int>(Scene::Count)); saveSettings(); }
        if (w.keyPressed(Key::G)) pendingGpu = s.gpu ? 0 : 1;
        if (w.keyPressed(Key::C)) { s.cull = !s.cull; saveSettings(); }
        if (w.keyPressed(Key::H)) { s.panel = !s.panel; saveSettings(); }
        if (w.keyPressed(Key::Space)) s.paused = !s.paused;
        if (w.keyPressed(Key::X)) canvasClearErrors();
        if (w.keyTyped(Key::Up) && counted) setCount(stepCount(count(), 1));
        if (w.keyTyped(Key::Down) && counted) setCount(stepCount(count(), -1));
        const int dir = w.keyTyped(Key::Right) ? 1 : w.keyTyped(Key::Left) ? -1 : 0;
        if (dir && s.scene == Scene::Commands) {
            const int n = static_cast<int>(Kind::Count);
            s.kind = static_cast<Kind>((static_cast<int>(s.kind) + dir + n) % n);
            saveSettings();
        } else if (dir && s.scene == Scene::Svg) {
            const int n = static_cast<int>(SvgKind::Count);
            s.svg = static_cast<SvgKind>((static_cast<int>(s.svg) + dir + n) % n);
            saveSettings();
        }
    }

    std::string backendName() const {
#if defined(CPP_CANVAS_SKIA)
        return "Skia (WebGL)";
#elif defined(__EMSCRIPTEN__)
        return window.accelerated() ? "WebGL2" : "Canvas 2D (browser)";
#else
        return window.accelerated() ? "OpenGL 3.3" : "software rasterizer";
#endif
    }

    // The scenes as tabs in the custom title bar (--titlebar custom --tabs).
    // The window draws only its buttons there; the strip, the tabs and which
    // of them take clicks are the frame's.
    void drawTabs(Canvas& c, float W, bool pressed) {
        const WindowRect area = window.titleBarArea();
        c.save();
        c.setFillStyle(Color{2, 6, 23});
        c.fillRect(0, area.y, W, area.h);
        c.setFont("12px sans-serif");
        c.setTextAlign("left");
        c.setTextBaseline("middle");
        std::vector<WindowRect> regions;
        const float tabW = 150, gap = 2, top = area.y + 6, h = area.h - 6;
        float x = area.x + 8;
        const float mx = window.mouseX(), my = window.mouseY();
        for (int i = 0; i < static_cast<int>(Scene::Count); ++i) {
            // Room is kept at the end to drag the window by.
            if (x + tabW > area.x + area.w - 48) break;
            const WindowRect r{x, top, tabW, h};
            const bool active = static_cast<int>(s.scene) == i;
            const bool hover = window.pointerInside() && mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
            if (active || hover) {
                c.setFillStyle(active ? Color{15, 23, 42} : Color{30, 41, 59});
                c.beginPath(); c.roundRect(r.x, r.y, r.w, r.h + 8, 8); c.fill();
            }
            c.setFillStyle(active ? Color{241, 245, 249} : Color{148, 163, 184});
            c.fillText(kSceneLabels[i], r.x + 12, r.y + r.h / 2);
            if (pressed && hover && !active) { commitEdit(); s.scene = static_cast<Scene>(i); saveSettings(); }
            regions.push_back(r);
            x += tabW + gap;
        }
        c.restore();
        window.setTitleBarRegions(std::move(regions));
    }

    // The panel: returns its bottom edge, in design units.
    float drawPanel(Canvas& c, float W, bool pressed) {
        Ui ui;
        bool onField = false;
        const float left = 12, top = barInset + 10, panelRight = std::min(W - 12, 1240.f);
        // The backdrop is sized from how tall the panel wrapped last frame.
        static float lastBottom = 120;
        c.setFillStyle(Color{2, 6, 23, 225});
        c.beginPath(); c.roundRect(left - 6, top - 6, panelRight - left + 12, lastBottom - top + 12, 8); c.fill();

        ui.begin(c, left, top, panelRight, window.mouseX(), window.mouseY(), pressed);
        for (int i = 0; i < static_cast<int>(Scene::Count); ++i)
            if (ui.button(kSceneLabels[i], static_cast<int>(s.scene) == i)) { commitEdit(); s.scene = static_cast<Scene>(i); saveSettings(); }
        ui.label("|");
        if (ui.button(s.gpu ? "GPU: on" : "GPU: off", s.gpu)) pendingGpu = s.gpu ? 0 : 1;
        if (ui.button(s.cull ? "Culling: on" : "Culling: off", s.cull)) { s.cull = !s.cull; saveSettings(); }
        if (ui.button(s.paused ? "Paused" : "Pause", s.paused)) s.paused = !s.paused;
        if (ui.button("Hide (H)")) { s.panel = false; saveSettings(); }

        if (s.scene == Scene::Playground) {
            ui.newline();
            ui.label("Write:");
            for (int i = 0; i < 2; ++i)
                if (ui.button(kModeLabels[i], static_cast<int>(s.mode) == i)) setMode(static_cast<playground::Mode>(i));
            ui.label("|");
            ui.label("Examples:");
            const auto& examples = playground.examples();
            for (std::size_t i = 0; i < examples.size(); ++i)
                if (ui.button(examples[i].name)) playground.loadExample(i);
        } else if (s.scene != Scene::Showcase) {
            ui.newline();
            if (s.scene == Scene::Commands) {
                ui.label("Draw:");
                for (int i = 0; i < static_cast<int>(Kind::Count); ++i)
                    if (ui.button(kKindNames[i], static_cast<int>(s.kind) == i)) { s.kind = static_cast<Kind>(i); saveSettings(); }
            } else {
                ui.label("SVG:");
                for (int i = 0; i < static_cast<int>(SvgKind::Count); ++i)
                    if (ui.button(kSvgNames[i], static_cast<int>(s.svg) == i)) { s.svg = static_cast<SvgKind>(i); saveSettings(); }
            }
            ui.label("|");
            ui.label("Count:");
            if (ui.button("-", false, 26)) { commitEdit(); setCount(stepCount(count(), -1)); }
            const std::string shown = editing ? editText + "_" : withCommas(count());
            if (ui.field(shown, editing, 86)) { onField = true; if (!editing) { editing = true; editText.clear(); } }
            if (ui.button("+", false, 26)) { commitEdit(); setCount(stepCount(count(), 1)); }
            const int presets[] = {10, 100, 1000, 10000, 50000};
            for (int p : presets) {
                if (p > maxCount()) continue;
                const std::string name = p >= 1000 ? std::to_string(p / 1000) + "k" : std::to_string(p);
                if (ui.button(name, count() == p)) { commitEdit(); setCount(p); }
            }
        }

        // Stats, and frame times over the last three seconds.
        ui.newline();
        char line[256];
        // On a WebGL2 page most draws go straight to the GPU, never recorded.
        const std::string onGpu = gpuDraws ? " (" + withCommas(gpuDraws) + " straight to the GPU)" : std::string();
        std::snprintf(line, sizeof line, "%5.1f fps   frame %6.2f ms  (draw %.2f + present %.2f)   ops %s scene / %s total%s, %s culled",
                      fps, frameMs, drawMs, presentMs, withCommas(sceneOps).c_str(), withCommas(totalOps).c_str(), onGpu.c_str(),
                      withCommas(culled).c_str());
        c.setFont("12px monospace");
        c.setTextBaseline("middle");
        c.setFillStyle(Color{226, 232, 240});
        ui.place(c.measureText(line));
        c.fillText(line, ui.x, ui.y + ui.rowH * 0.5f);
        ui.newline();
        std::snprintf(line, sizeof line, "%s   %d x %d px", backendName().c_str(), window.pixelWidth(), window.pixelHeight());
        c.setFillStyle(Color{148, 163, 184});
        c.fillText(line, ui.x, ui.y + ui.rowH * 0.3f);
        c.setFont("11px sans-serif");
        c.fillText(s.scene == Scene::Playground
                       ? "Click the code to edit it (Esc leaves the editor). Outside it: Tab scene, G GPU, C culling, Space pause, H panel, X clear errors"
                       : "Keys: Tab scene, G GPU, C culling, Left/Right kind, Up/Down count, digits + Enter type a count, Space pause, H panel, X clear errors",
                   ui.x, ui.y + ui.rowH * 0.3f + 16);

        // Sparkline, right-aligned on the stats rows.
        const float gw = 180, gh = 40, gx = panelRight - gw, gy = ui.y - ui.rowH - ui.gap + 2;
        if (gx > left + 520) {
            c.setFillStyle(Color{15, 23, 42});
            c.fillRect(gx, gy, gw, gh);
            const double scaleMs = 33.4;  // the top is two 60 Hz frames
            c.setStrokeStyle(Color{71, 85, 105}); c.setLineWidth(1);
            c.beginPath(); c.moveTo(gx, gy + gh * 0.5f); c.lineTo(gx + gw, gy + gh * 0.5f); c.stroke();
            c.setStrokeStyle(Color{74, 222, 128}); c.setLineWidth(1.5f);
            c.beginPath();
            const std::size_t n = history.size();
            for (std::size_t k = 0; k < n; ++k) {
                const double v = std::min(history[(historyAt + k) % n], scaleMs);
                const float px = gx + gw * static_cast<float>(k) / static_cast<float>(n - 1);
                const float py = gy + gh - static_cast<float>(v / scaleMs) * gh;
                if (k == 0) c.moveTo(px, py); else c.lineTo(px, py);
            }
            c.stroke();
        }
        c.setTextBaseline("alphabetic");
        lastBottom = ui.y + ui.rowH + 6;
        // A click anywhere but the field takes what was typed.
        if (pressed && editing && !onField) commitEdit();
        return lastBottom;
    }

    void sample(double draw, double present) {
        history[historyAt] = draw + present;
        historyAt = (historyAt + 1) % history.size();
        sumDraw += draw; sumPresent += present; sumFrame += draw + present;
        ++windowFrames;
        const double now = window.timeSeconds();
        if (now - windowStart >= 0.5) {
            fps = windowFrames / (now - windowStart);
            drawMs = sumDraw / windowFrames; presentMs = sumPresent / windowFrames; frameMs = sumFrame / windowFrames;
            windowStart = now; windowFrames = 0; sumDraw = sumPresent = sumFrame = 0;
        }
    }

    // One frame. False once the window was closed.
    bool frame() {
        if (pendingGpu >= 0) {
            s.gpu = pendingGpu == 1;
            pendingGpu = -1;
            window.setAccelerated(s.gpu);
            saveSettings();
        }
        if (!window.pump()) return false;
        window.setCursorShape(CursorShape::Arrow);   // the playground's editor asks for the I-beam
        handleKeys();

        const double now = window.timeSeconds();
        const double dt = std::min(now - lastTime, 0.1);
        lastTime = now;
        if (!s.paused) animTime += static_cast<float>(dt);
        const float t = animTime;

        Canvas& c = window.canvas();
        c.setCulling(s.cull);
        const float W = static_cast<float>(window.width()), H = static_cast<float>(window.height());
        const bool pressed = window.mousePressed(MouseButton::Left);

        const double t0 = window.timeSeconds();
        c.setTransform(static_cast<float>(window.uiScale()), 0, 0, static_cast<float>(window.uiScale()), 0, 0);
        c.setFillStyle(Color{15, 23, 42});
        c.fillRect(0, 0, W, H);
        // Below the custom title bar (--titlebar custom), which present() draws
        // over the top of the frame.
        barInset = static_cast<float>(window.titleBarHeight());
        const float top = barInset + (s.panel ? (s.scene == Scene::Showcase ? 110.f : 150.f) : 0.f);
        switch (s.scene) {
            case Scene::Showcase: {
                // The 800 x 500 showcase, fitted below the panel.
                const float k = std::min(W / kShowW, (H - top) / kShowH);
                const float ox = (W - kShowW * k) * 0.5f, oy = top + (H - top - kShowH * k) * 0.5f;
                float mx = window.mouseX(), my = window.mouseY();
                mx = window.pointerInside() ? (mx - ox) / k : kShowW * 0.6f;
                my = window.pointerInside() ? (my - oy) / k : kShowH * 0.55f;
                c.save();
                c.translate(ox, oy); c.scale(k, k);
                c.beginPath(); c.rect(0, 0, kShowW, kShowH); c.clip();
                drawShowcase(c, t, mx, my);
                c.restore();
                break;
            }
            case Scene::Commands: drawCommands(c, s.kind, s.commandCount, t, 0, top, W, H - top); break;
            case Scene::Svg: drawSvgs(c, s.svg, s.svgCount, t, 8, top + 4, W - 16, H - top - 12); break;
            case Scene::Playground: {
                // Clear of the "(H: panel)" tab when the panel is hidden.
                const float y = s.panel ? top + 4 : top + 32;
                playground.frame(window, c, WindowRect{12, y, W - 24, H - y - 12}, t, now);
                break;
            }
            case Scene::Count: break;
        }
        // Leaving the playground takes its text field and its list away from
        // the window's touch and keyboard handling.
        if (wasPlayground && s.scene != Scene::Playground) {
            window.setSoftKeyboardRegions({});
            window.setTouchScrollRegions({});
            window.setClaimedShortcuts({});
            window.dismissSoftKeyboard();
        }
        wasPlayground = s.scene == Scene::Playground;
        sceneOps = canvasOpsEmitted();
        if (tabs && barInset > 0) drawTabs(c, W, pressed);
        if (s.panel) drawPanel(c, W, pressed);
        else {
            c.setFont("11px sans-serif"); c.setFillStyle(Color{148, 163, 184});
            char tiny[64]; std::snprintf(tiny, sizeof tiny, "%.0f fps  %.1f ms  (H: panel)", fps, frameMs);
            c.setFillStyle(Color{2, 6, 23, 200}); c.fillRect(6, barInset + 6, 170, 20);
            c.setFillStyle(Color{226, 232, 240}); c.fillText(tiny, 12, barInset + 20);
            if (pressed && window.mouseX() < 176 && window.mouseY() >= barInset && window.mouseY() < barInset + 26) { s.panel = true; saveSettings(); }
        }
        const double t1 = window.timeSeconds();
        window.present();
        if (bench) window.canvas().flush();
        const double t2 = window.timeSeconds();
        const CanvasFrameStats st = canvasTakeFrameStats();
        totalOps = st.ops + st.gpuDraws; culled = st.culled; gpuDraws = st.gpuDraws;
        sample((t1 - t0) * 1000, (t2 - t1) * 1000);
        return true;
    }

    bool open(bool visible) {
        window.setAccelerated(s.gpu);
        std::string error;
        if (!window.open(kDesignW, kDesignH, "cpp_canvas demo", error, visible)) { std::fprintf(stderr, "%s\n", error.c_str()); return false; }
        window.setDesignSize(kDesignW, kDesignH);
        lastTime = windowStart = window.timeSeconds();
        saveSettings();
        return true;
    }
};

// The window's look from flags or the query: --titlebar custom (with --look,
// --light, --buttons-left/--buttons-right), --borderless,
// --on-top, --fullscreen, --maximized, --fixed (not resizable), and --tabs
// (the scenes as tabs in the custom bar; returned). The icon is drawn here,
// as a canvas.
bool applyWindowOptions(Window& window, const std::map<std::string, std::string>& m) {
    const auto on = [&](const char* key) { auto it = m.find(key); return it != m.end() && it->second != "0"; };
    WindowFlags flags = WindowFlags::Resizable;
    if (on("fixed")) flags = WindowFlags::None;
    if (on("borderless")) flags |= WindowFlags::Borderless;
    if (on("on-top")) flags |= WindowFlags::AlwaysOnTop;
    if (on("fullscreen")) flags |= WindowFlags::Fullscreen;
    if (on("maximized")) flags |= WindowFlags::Maximized;
    window.setFlags(flags);
    const auto bar = m.find("titlebar");
    if (bar != m.end() && bar->second == "custom") {
        window.setTitleBar(TitleBar::Custom);
        // --look windows1|windows10|windows11|macos|gnome|kde; the host's otherwise.
        TitleBarLook look = TitleBarLook::Host;
        const auto lk = m.find("look");
        if (lk != m.end()) {
            if (lk->second == "windows1") look = TitleBarLook::Windows1;
            else if (lk->second == "windows10") look = TitleBarLook::Windows10;
            else if (lk->second == "windows11") look = TitleBarLook::Windows11;
            else if (lk->second == "macos") look = TitleBarLook::MacOS;
            else if (lk->second == "gnome") look = TitleBarLook::Gnome;
            else if (lk->second == "kde") look = TitleBarLook::Kde;
        }
        TitleBarStyle style(look, !on("light"));
        // The demo's navy, except on Windows 1.01, whose blue is the look.
        if (!on("light") && style.look != TitleBarLook::Windows1) style.background = Color{2, 6, 23, 255};
        if (on("title-left")) style.centerTitle = false;
        if (on("buttons-left")) style.buttonsOnLeft = true;
        if (on("buttons-right")) style.buttonsOnLeft = false;
        if (on("tabs")) {
            // The frame paints the strip and the tabs; the window, its buttons.
            style.height = std::max(style.height, 38.f);
            style.background = Color{0, 0, 0, 0};
            style.showTitle = false;
        }
        window.setTitleBarStyle(style);
    }
    Canvas icon(64, 64);
    icon.clearRect(0, 0, 64, 64);
    CanvasGradient g = icon.createLinearGradient(0, 0, 64, 64);
    g.addColorStop(0, Color{56, 189, 248});
    g.addColorStop(1, Color{129, 140, 248});
    icon.setFillStyle(g);
    icon.beginPath(); icon.roundRect(2, 2, 60, 60, 14); icon.fill();
    icon.setFillStyle(Color{15, 23, 42});
    icon.beginPath(); icon.arc(32, 32, 15, 0, 6.2831853f); icon.fill();
    icon.setFillStyle(Color{250, 204, 21});
    icon.beginPath(); icon.arc(32, 32, 7, 0, 6.2831853f); icon.fill();
    window.setIcon(icon);
    return window.titleBar() == TitleBar::Custom && on("tabs");
}

std::map<std::string, std::string> flagSettings(int argc, char** argv) {
    std::map<std::string, std::string> m;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a.rfind("--", 0) != 0) continue;
        a = a.substr(2);
        const std::size_t eq = a.find('=');
        if (eq != std::string::npos) m[a.substr(0, eq)] = a.substr(eq + 1);
        else if (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) m[a] = argv[++i];
        else m[a] = "1";
    }
    return m;
}
}  // namespace

int main(int argc, char** argv) {
#ifdef __EMSCRIPTEN__
    (void)argc; (void)argv;
    static App app;
    char* q = demo_query();
    const auto query = parseQuery(q);
    std::free(q);
    app.load(query);
    app.tabs = applyWindowOptions(app.window, query);
    app.window.setDomGuard(true);
    if (!app.open(true)) return 1;
    // The loader open() painted is on screen only once the browser gets to
    // paint. The first animation frame runs just before that paint and the
    // second after it, so the program starts from the second.
    emscripten_async_call([](void*) {
        emscripten_async_call([](void*) {
            emscripten_set_main_loop_arg([](void* p) { static_cast<App*>(p)->frame(); }, &app, 0, false);
        }, nullptr, -1);
    }, nullptr, -1);
    return 0;
#else
    const auto flags = flagSettings(argc, argv);
    if (flags.count("window")) {
        App app;
        app.load(flags);
        app.tabs = applyWindowOptions(app.window, flags);
        if (!app.open(true)) return 1;
        while (app.frame()) app.window.frameDelay(60);
        return 0;
    }
    if (flags.count("bench")) {
        // Frames as fast as they go, in a window nobody sees.
        App app;
        app.load(flags);
        if (!flags.count("ui")) app.s.panel = false;
        app.bench = true;
        app.tabs = applyWindowOptions(app.window, flags);
        if (!app.open(false)) return 1;
        const int frames = std::max(1, std::atoi(flags.at("bench").c_str()));
        std::vector<double> times;
        long long ops = 0;
        for (int i = 0; i < frames && app.frame(); ++i) {
            times.push_back(app.history[(app.historyAt + app.history.size() - 1) % app.history.size()]);
            ops += app.totalOps;
        }
        if (times.empty()) return 1;
        if (flags.count("shot")) app.window.canvas().savePPM(flags.at("shot"));
        std::sort(times.begin(), times.end());
        double sum = 0; for (double v : times) sum += v;
        std::string what = "showcase";
        if (app.s.scene == Scene::Commands) what = std::string("commands: ") + kKindNames[static_cast<int>(app.s.kind)] + " x " + std::to_string(app.s.commandCount);
        if (app.s.scene == Scene::Svg) what = std::string("svg: ") + kSvgNames[static_cast<int>(app.s.svg)] + " x " + std::to_string(app.s.svgCount);
        if (app.s.scene == Scene::Playground) what = std::string("playground: ") + kModeNames[static_cast<int>(app.s.mode)];
        std::printf("%s, %s, %d x %d px, culling %s: %d frames, mean %.2f ms, median %.2f, p95 %.2f, max %.2f, %lld ops/frame\n",
                    what.c_str(), app.backendName().c_str(), app.window.pixelWidth(), app.window.pixelHeight(), app.s.cull ? "on" : "off", static_cast<int>(times.size()),
                    sum / times.size(), times[times.size() / 2], times[times.size() * 95 / 100], times.back(),
                    ops / static_cast<long long>(times.size()));
        return 0;
    }
    Canvas canvas(kShowW, kShowH);
    drawShowcase(canvas, 0.75f, kShowW * 0.6f, kShowH * 0.55f);
    if (!canvas.savePPM("canvas-demo.ppm")) { std::fprintf(stderr, "Could not save canvas-demo.ppm\n"); return 1; }
    const CanvasFrameStats st = canvasTakeFrameStats();
    std::printf("Wrote canvas-demo.ppm (%d ops, %d culled)\n", st.ops, st.culled);
    return 0;
#endif
}
