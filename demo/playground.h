#pragma once
// The demo's playground scene: an editor on one side, what it draws on the
// other, redrawn every frame as it is typed.
//
//   Canvas mode  the text is canvas commands in JavaScript (demo/script.h),
//                run every frame against a 640 x 480 canvas.
//   SVG mode     the text is an SVG document, compiled by SvgDocument and
//                drawn with its animations running.
//
// A script that stops compiling keeps the last version that did running, so
// the picture does not blank out mid-word; the error is shown and its line
// marked. In a browser each mode's text is kept in localStorage.
#include "../canvas.h"
#include "../svg.h"
#include "../window.h"
#include "editor.h"
#include "script.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

namespace playground {

#ifdef __EMSCRIPTEN__
EM_JS(char*, pg_load, (const char* key), {
  try {
    const v = localStorage.getItem(UTF8ToString(key));
    return v === null ? 0 : stringToNewUTF8(v);
  } catch (e) { return 0; }
});
EM_JS(void, pg_save, (const char* key, const char* value), {
  try { localStorage.setItem(UTF8ToString(key), UTF8ToString(value)); } catch (e) {}
});
#endif

enum class Mode : std::uint8_t { Canvas, Svg };

struct Example { const char* name; const char* code; };

inline const std::vector<Example>& canvasExamples() {
    static const std::vector<Example> examples = {
        {"Basics", R"js(// Canvas commands, by their JavaScript names. The script
// runs every frame, top to bottom, on a 640 x 480 canvas.
// t is the time in seconds. Edit anything: it redraws as you type.

ctx.fillStyle = "#0f172a";
ctx.fillRect(0, 0, width, height);

ctx.fillStyle = "#f43f5e";
ctx.fillRect(40, 40, 160, 100);

ctx.strokeStyle = "#38bdf8";
ctx.lineWidth = 6;
ctx.beginPath();
ctx.arc(320, 90, 50, 0, Math.PI * 2);
ctx.stroke();

ctx.fillStyle = "#a3e635";
ctx.beginPath();
ctx.moveTo(460, 140);
ctx.lineTo(530, 40);
ctx.lineTo(600, 140);
ctx.closePath();
ctx.fill();

// A square that turns with time.
ctx.save();
ctx.translate(320, 320);
ctx.rotate(t);
ctx.fillStyle = "#fbbf24";
ctx.fillRect(-60, -60, 120, 120);
ctx.restore();

ctx.font = "bold 30px sans-serif";
ctx.fillStyle = "white";
ctx.textAlign = "center";
ctx.fillText("Hello, canvas!", width / 2, 220);
)js"},
        {"Animation", R"js(// Loops, functions and time.
ctx.fillStyle = "#020617";
ctx.fillRect(0, 0, width, height);

function orb(x, y, r, hue) {
  const g = ctx.createRadialGradient(x - r / 3, y - r / 3, 1, x, y, r);
  g.addColorStop(0, "white");
  g.addColorStop(0.3, `hsl(${hue} 90% 60%)`);
  g.addColorStop(1, `hsl(${hue} 90% 25%)`);
  ctx.fillStyle = g;
  ctx.beginPath();
  ctx.arc(x, y, r, 0, Math.PI * 2);
  ctx.fill();
}

const n = 14;
for (let i = 0; i < n; i++) {
  const a = t * 0.8 + i / n * Math.PI * 2;
  const r = 150 + Math.sin(t * 2 + i) * 30;
  orb(320 + Math.cos(a) * r, 240 + Math.sin(a) * r * 0.6, 22, i * 360 / n);
}
orb(320, 240, 60 + Math.sin(t * 3) * 6, 45);
)js"},
        {"Gradients", R"js(// Linear, radial and conic gradients, shadows and blend modes.
const sky = ctx.createLinearGradient(0, 0, 0, height);
sky.addColorStop(0, "#1e3a8a");
sky.addColorStop(1, "#f472b6");
ctx.fillStyle = sky;
ctx.fillRect(0, 0, width, height);

const wheel = ctx.createConicGradient(t, 160, 180);
for (let i = 0; i <= 6; i++) wheel.addColorStop(i / 6, `hsl(${i * 60} 90% 55%)`);
ctx.fillStyle = wheel;
ctx.beginPath();
ctx.arc(160, 180, 100, 0, Math.PI * 2);
ctx.fill();

ctx.shadowColor = "rgba(0, 0, 0, 0.5)";
ctx.shadowBlur = 20;
ctx.shadowOffsetY = 10;
const sun = ctx.createRadialGradient(440, 160, 10, 440, 180, 110);
sun.addColorStop(0, "#fef9c3");
sun.addColorStop(1, "#f97316");
ctx.fillStyle = sun;
ctx.beginPath();
ctx.roundRect(340, 80, 200, 200, 40);
ctx.fill();
ctx.shadowColor = "transparent";

ctx.globalCompositeOperation = "screen";
const colours = ["#f43f5e", "#22c55e", "#3b82f6"];
colours.forEach((c, i) => {
  ctx.fillStyle = c;
  ctx.beginPath();
  ctx.arc(260 + i * 60 + Math.sin(t + i) * 20, 380, 70, 0, Math.PI * 2);
  ctx.fill();
});
)js"},
        {"Paths & text", R"js(// Path2D (including SVG path data), curves, dashes and text.
ctx.fillStyle = "#f8fafc";
ctx.fillRect(0, 0, width, height);

const heart = new Path2D("M10,30 A20,20,0,0,1,50,30 A20,20,0,0,1,90,30 Q90,60,50,90 Q10,60,10,30 Z");
ctx.save();
ctx.translate(40, 40);
ctx.scale(1.6, 1.6);
ctx.fillStyle = "#e11d48";
ctx.fill(heart);
ctx.restore();

ctx.strokeStyle = "#0ea5e9";
ctx.lineWidth = 5;
ctx.lineCap = "round";
ctx.setLineDash([16, 10]);
ctx.lineDashOffset = -t * 40;
ctx.beginPath();
ctx.moveTo(220, 120);
ctx.bezierCurveTo(300, 0, 420, 240, 600, 80);
ctx.stroke();
ctx.setLineDash([]);

ctx.fillStyle = "#0f172a";
ctx.font = "italic 28px serif";
ctx.fillText("Serif, italic", 40, 260);
ctx.font = "bold 28px sans-serif";
ctx.fillText("Sans, bold", 40, 310);
ctx.font = "20px monospace";
const label = `t = ${t.toFixed(2)} s`;
ctx.fillText(label, 40, 360);
const w = ctx.measureText(label).width;
ctx.strokeStyle = "#94a3b8";
ctx.lineWidth = 1;
ctx.strokeRect(36, 340, w + 8, 28);
)js"},
        {"Mouse", R"js(// mouseX and mouseY are the pointer in canvas coordinates.
ctx.fillStyle = "#111827";
ctx.fillRect(0, 0, width, height);

const cells = [];
for (let y = 0; y < 6; y++)
  for (let x = 0; x < 8; x++) cells.push({ x: 40 + x * 72, y: 30 + y * 72 });

for (const c of cells) {
  const p = new Path2D();
  p.roundRect(c.x, c.y, 60, 60, 12);
  const over = ctx.isPointInPath(p, mouseX, mouseY);
  const d = Math.hypot(c.x + 30 - mouseX, c.y + 30 - mouseY);
  ctx.fillStyle = over ? "#facc15" : `hsl(${200 + d / 3} 70% ${Math.max(20, 60 - d / 8)}%)`;
  ctx.fill(p);
}

ctx.strokeStyle = "white";
ctx.lineWidth = 2;
ctx.beginPath();
ctx.arc(mouseX, mouseY, 14, 0, Math.PI * 2);
ctx.stroke();
)js"},
        {"Stress", R"js(// Many draws a frame: try raising n, or turn the GPU off.
const n = 3000;
ctx.fillStyle = "#020617";
ctx.fillRect(0, 0, width, height);
for (let i = 0; i < n; i++) {
  const a = i * 2.39996 + t * 0.2;
  const r = Math.sqrt(i / n) * 230;
  ctx.fillStyle = `hsl(${(i * 0.12 + t * 40) % 360} 80% 60%)`;
  ctx.beginPath();
  ctx.arc(320 + Math.cos(a) * r, 240 + Math.sin(a) * r, 3 + (i % 5), 0, Math.PI * 2);
  ctx.fill();
}
console.log(n, "circles");
)js"},
    };
    return examples;
}

inline const std::vector<Example>& svgExamples() {
    static const std::vector<Example> examples = {
        {"Shapes", R"svg(<!-- An SVG document, compiled to canvas commands. -->
<svg width="400" height="300" viewBox="0 0 400 300">
  <rect width="400" height="300" fill="#f1f5f9"/>
  <rect x="30" y="30" width="120" height="90" rx="14" fill="#f43f5e"/>
  <circle cx="230" cy="75" r="48" fill="none" stroke="#0ea5e9" stroke-width="8"/>
  <polygon points="330,30 380,120 280,120" fill="#84cc16"/>
  <path d="M30 220 C 90 140, 150 300, 210 220 S 330 140, 370 220"
        fill="none" stroke="#7c3aed" stroke-width="6" stroke-linecap="round"/>
  <ellipse cx="200" cy="270" rx="150" ry="14" fill="#0f172a" opacity="0.15"/>
</svg>
)svg"},
        {"Animated", R"svg(<svg width="300" height="300" viewBox="-150 -150 300 300">
  <circle r="140" fill="#0f172a"/>
  <g>
    <animateTransform attributeName="transform" type="rotate"
                      from="0" to="360" dur="8s" repeatCount="indefinite"/>
    <circle cx="0" cy="-95" r="22" fill="#f43f5e"/>
    <circle cx="82" cy="47" r="22" fill="#22c55e"/>
    <circle cx="-82" cy="47" r="22" fill="#3b82f6"/>
  </g>
  <circle r="30" fill="#fbbf24">
    <animate attributeName="r" values="30;46;30" dur="1.5s" repeatCount="indefinite"/>
  </circle>
  <rect x="-120" y="110" width="20" height="12" rx="3" fill="#e2e8f0">
    <animate attributeName="width" values="20;240;20" dur="3s" repeatCount="indefinite"/>
    <animate attributeName="fill" values="#e2e8f0;#38bdf8;#e2e8f0" dur="3s" repeatCount="indefinite"/>
  </rect>
</svg>
)svg"},
        {"Gradients", R"svg(<svg width="420" height="300" viewBox="0 0 420 300">
  <defs>
    <linearGradient id="sky" x2="0" y2="1">
      <stop offset="0" stop-color="#1e3a8a"/>
      <stop offset="1" stop-color="#f472b6"/>
    </linearGradient>
    <radialGradient id="ball" fx="0.35" fy="0.3">
      <stop offset="0" stop-color="#fff"/>
      <stop offset="0.6" stop-color="#ef4444"/>
      <stop offset="1" stop-color="#450a0a"/>
    </radialGradient>
    <linearGradient id="stripes" x1="0" x2="0.1" spreadMethod="reflect">
      <stop offset="0" stop-color="#fde047"/>
      <stop offset="1" stop-color="#ca8a04"/>
    </linearGradient>
  </defs>
  <rect width="420" height="300" fill="url(#sky)"/>
  <ellipse cx="120" cy="140" rx="80" ry="60" fill="url(#ball)"/>
  <circle cx="300" cy="140" r="70" fill="url(#ball)" stroke="url(#stripes)" stroke-width="12"/>
  <rect x="40" y="240" width="340" height="36" rx="18" fill="url(#stripes)"/>
</svg>
)svg"},
        {"Icon", R"svg(<svg width="256" height="256" viewBox="0 0 24 24">
  <defs>
    <clipPath id="round"><circle cx="12" cy="12" r="11"/></clipPath>
    <linearGradient id="bg" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0" stop-color="#22d3ee"/>
      <stop offset="1" stop-color="#6366f1"/>
    </linearGradient>
  </defs>
  <g clip-path="url(#round)">
    <rect width="24" height="24" fill="url(#bg)"/>
    <path d="M3 17 L9 11 L13 15 L21 7 L21 24 L3 24 Z" fill="#0f172a" opacity="0.35"/>
  </g>
  <path d="M8 12.5 L11 15.5 L16.5 9" fill="none" stroke="white"
        stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/>
</svg>
)svg"},
    };
    return examples;
}

class Playground {
public:
    static constexpr float kCanvasW = 640, kCanvasH = 480;

    Playground() {
        for (int m = 0; m < 2; ++m) {
            Doc& d = docs_[m];
#ifdef __EMSCRIPTEN__
            if (char* saved = pg_load(storageKey(static_cast<Mode>(m)))) { d.text = saved; std::free(saved); }
#endif
            if (d.text.empty()) d.text = (m == 0 ? canvasExamples() : svgExamples())[0].code;
        }
        activate();
    }

    Mode mode() const { return mode_; }
    void setMode(Mode m) {
        if (m == mode_) return;
        docs_[static_cast<int>(mode_)].text = editor_.text();
        mode_ = m;
        activate();
    }
    const std::vector<Example>& examples() const { return mode_ == Mode::Canvas ? canvasExamples() : svgExamples(); }
    void loadExample(std::size_t i) {
        if (i >= examples().size()) return;
        editor_.replaceText(examples()[i].code);
        recompile();
    }
    /// While the editor has the keyboard, the demo's own hotkeys stay off.
    bool wantsKeyboard() const { return editor_.focused(); }

    // One frame: input, then drawing, in `area` (design units).
    void frame(Window& w, Canvas& c, const WindowRect& area, float t, double now) {
        layout(area);
        // Text fields and lists for the window's touch and keyboard handling.
        w.setSoftKeyboardRegions({editorBox_});
        w.setTouchScrollRegions({editorBox_});
        w.setClaimedShortcuts(editor_.focused() ? std::vector<Key>{Key::A, Key::Z, Key::Y} : std::vector<Key>{});
        const float mx = w.mouseX(), my = w.mouseY();
        if (mx >= editorBox_.x && mx < editorBox_.x + editorBox_.w && my >= editorBox_.y && my < editorBox_.y + editorBox_.h)
            w.setCursorShape(CursorShape::Text);

        if (editor_.update(w, editorBox_, now)) {
            recompile();
            dirtySince_ = now;
        }
        persist(now);

        drawPreview(c, w, t);
        editor_.setErrorLine(errorLine());
        editor_.draw(c, now);
        drawStatus(c);
    }

private:
    struct Doc { std::string text; };
    Doc docs_[2];
    Mode mode_ = Mode::Canvas;
    Editor editor_;
    Script live_;                       // the last script that compiled
    ScriptError compileError_, runError_;
    double runMs_ = 0;
    std::vector<std::string> logs_;
    SvgDocument svg_;
    WindowRect editorBox_, statusBox_, previewBox_;
    double dirtySince_ = -1;
    int frame_ = 0;

    static const char* storageKey(Mode m) { return m == Mode::Canvas ? "cpp_canvas.playground.canvas" : "cpp_canvas.playground.svg"; }
    void activate() {
        editor_.setSyntax(mode_ == Mode::Canvas ? Syntax::Script : Syntax::Markup);
        editor_.setText(docs_[static_cast<int>(mode_)].text);
        compileError_ = runError_ = ScriptError{};
        logs_.clear();
        live_ = Script();
        recompile();
    }
    void recompile() {
        docs_[static_cast<int>(mode_)].text = editor_.text();
        if (mode_ == Mode::Svg) { svg_ = SvgDocument::fromString(editor_.text()); return; }
        Script next;
        compileError_ = next.compile(editor_.text());
        if (compileError_.ok()) { live_ = std::move(next); runError_ = ScriptError{}; }
    }
    // Saved half a second after the typing stops, not on every key.
    void persist(double now) {
        if (dirtySince_ < 0 || now - dirtySince_ < 0.5) return;
        dirtySince_ = -1;
#ifdef __EMSCRIPTEN__
        pg_save(storageKey(mode_), editor_.text().c_str());
#endif
    }
    int errorLine() const {
        if (mode_ == Mode::Svg) return 0;
        if (!compileError_.ok()) return compileError_.line;
        return runError_.ok() ? 0 : runError_.line;
    }

    void layout(const WindowRect& a) {
        const float gap = 10, statusH = 92;
        if (a.w >= 820) {
            const float ew = std::clamp(a.w * 0.44f, 380.f, 640.f);
            editorBox_ = {a.x, a.y, ew, a.h - statusH - gap};
            statusBox_ = {a.x, a.y + a.h - statusH, ew, statusH};
            previewBox_ = {a.x + ew + gap, a.y, a.w - ew - gap, a.h};
        } else {
            const float eh = std::max(120.f, (a.h - statusH - 2 * gap) * 0.5f);
            editorBox_ = {a.x, a.y, a.w, eh};
            statusBox_ = {a.x, a.y + eh + gap, a.w, statusH};
            previewBox_ = {a.x, a.y + eh + statusH + 2 * gap, a.w, a.h - eh - statusH - 2 * gap};
        }
    }

    void drawPreview(Canvas& c, Window& w, float t) {
        const WindowRect& p = previewBox_;
        c.setFillStyle(Color{30, 41, 59});
        c.beginPath(); c.roundRect(p.x, p.y, p.w, p.h, 6); c.fill();
        const float pad = 12;
        float docW = kCanvasW, docH = kCanvasH;
        if (mode_ == Mode::Svg) { docW = svg_.width(); docH = svg_.height(); }
        if (!(docW > 0 && docH > 0)) return;
        const float k = std::min((p.w - 2 * pad) / docW, (p.h - 2 * pad - 18) / docH);
        if (!(k > 0)) return;
        const float ox = p.x + (p.w - docW * k) * 0.5f, oy = p.y + 18 + (p.h - 18 - docH * k) * 0.5f;

        c.setFont("11px sans-serif");
        c.setFillStyle(Color{148, 163, 184});
        c.setTextBaseline("top");
        char label[96];
        std::snprintf(label, sizeof label, "%s  %.0f x %.0f%s", mode_ == Mode::Canvas ? "canvas" : "svg", docW, docH,
                      k < 0.999f || k > 1.001f ? ("  (shown at " + std::to_string(static_cast<int>(std::lround(k * 100))) + "%)").c_str() : "");
        c.fillText(label, p.x + pad, p.y + 8);
        c.setTextBaseline("alphabetic");

        c.save();
        c.setShadow(Color{0, 0, 0, 120}, 16, 0, 6);
        c.setFillStyle(Color{255, 255, 255});
        c.fillRect(ox, oy, docW * k, docH * k);
        c.restore();

        c.save();
        c.beginPath(); c.rect(ox, oy, docW * k, docH * k); c.clip();
        if (mode_ == Mode::Svg) {
            svg_.renderFitted(c, ox, oy, docW * k, docH * k, t);
        } else {
            c.translate(ox, oy);
            c.scale(k, k);
            Script::Inputs in;
            in.t = t;
            in.width = kCanvasW; in.height = kCanvasH;
            in.mouseX = (w.mouseX() - ox) / k; in.mouseY = (w.mouseY() - oy) / k;
            in.frame = frame_++;
            const double t0 = w.timeSeconds();
            runError_ = live_.run(c, in);
            runMs_ = (w.timeSeconds() - t0) * 1000;
            logs_ = live_.logs();
        }
        c.restore();
    }

    void drawStatus(Canvas& c) {
        const WindowRect& b = statusBox_;
        c.save();
        c.setFillStyle(Color{11, 17, 32});
        c.beginPath(); c.roundRect(b.x, b.y, b.w, b.h, 6); c.fill();
        c.beginPath(); c.rect(b.x, b.y, b.w, b.h); c.clip();   // a box: cheaper than the rounded one
        c.setFont("12px monospace");
        c.setTextBaseline("top");
        float y = b.y + 8;
        const float x = b.x + 10, lineH = 16;
        const auto line = [&](const std::string& text, Color colour) {
            if (y + lineH > b.y + b.h) return;
            c.setFillStyle(colour);
            c.fillText(text, x, y);
            y += lineH;
        };
        if (mode_ == Mode::Canvas) {
            if (!compileError_.ok()) {
                line("Line " + std::to_string(compileError_.line) + ": " + compileError_.message, Color{248, 113, 113});
                line("(still showing the last version that ran)", Color{100, 116, 139});
            } else if (!runError_.ok()) {
                line("Line " + std::to_string(runError_.line) + ": " + runError_.message, Color{248, 113, 113});
            } else {
                char ok[64];
                std::snprintf(ok, sizeof ok, "Running: the script takes %.2f ms a frame", runMs_);
                line(ok, Color{74, 222, 128});
            }
            for (const std::string& l : logs_) line("> " + l, Color{203, 213, 225});
        } else {
            const auto& warnings = svg_.warnings();
            if (svg_.empty() && warnings.empty()) line("Nothing to draw yet.", Color{148, 163, 184});
            else if (warnings.empty()) line(svg_.animated() ? "Compiled: animated" : "Compiled", Color{74, 222, 128});
            for (const std::string& wmsg : warnings) line(wmsg, Color{251, 191, 36});
        }
        c.setFillStyle(Color{71, 85, 105});
        c.setTextAlign("right");
        c.fillText(editor_.focused() ? "Esc: leave the editor" : "Click the code to edit", b.x + b.w - 10, b.y + b.h - lineH - 4);
        c.setTextAlign("start");
        c.setTextBaseline("alphabetic");
        c.restore();
    }
};

}  // namespace playground
