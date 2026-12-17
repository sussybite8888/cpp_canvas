#include "window.h"
#include "input_guard.h"
#include "touch_gesture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <vector>

#ifdef __EMSCRIPTEN__
// The browser backend. Drawing already goes to a real
// CanvasRenderingContext2D (see canvas.cpp), so what is left for a Window
// here is the geometry and the input -- and DOM events, unlike SDL's queue,
// are delivered by callback rather than polled. They land in the same Impl
// fields the native path fills, so everything above this file is unaware.
#include <emscripten.h>
#include <emscripten/html5.h>
#else
#include <SDL.h>
#endif

namespace {

#ifndef __EMSCRIPTEN__
Key fromScancode(SDL_Scancode code) {
  switch (code) {
    case SDL_SCANCODE_A: return Key::A; case SDL_SCANCODE_B: return Key::B;
    case SDL_SCANCODE_C: return Key::C; case SDL_SCANCODE_D: return Key::D;
    case SDL_SCANCODE_E: return Key::E; case SDL_SCANCODE_F: return Key::F;
    case SDL_SCANCODE_G: return Key::G; case SDL_SCANCODE_H: return Key::H;
    case SDL_SCANCODE_I: return Key::I; case SDL_SCANCODE_J: return Key::J;
    case SDL_SCANCODE_K: return Key::K; case SDL_SCANCODE_L: return Key::L;
    case SDL_SCANCODE_M: return Key::M; case SDL_SCANCODE_N: return Key::N;
    case SDL_SCANCODE_O: return Key::O; case SDL_SCANCODE_P: return Key::P;
    case SDL_SCANCODE_Q: return Key::Q; case SDL_SCANCODE_R: return Key::R;
    case SDL_SCANCODE_S: return Key::S; case SDL_SCANCODE_T: return Key::T;
    case SDL_SCANCODE_U: return Key::U; case SDL_SCANCODE_V: return Key::V;
    case SDL_SCANCODE_W: return Key::W; case SDL_SCANCODE_X: return Key::X;
    case SDL_SCANCODE_Y: return Key::Y; case SDL_SCANCODE_Z: return Key::Z;
    case SDL_SCANCODE_0: return Key::Num0; case SDL_SCANCODE_1: return Key::Num1;
    case SDL_SCANCODE_2: return Key::Num2; case SDL_SCANCODE_3: return Key::Num3;
    case SDL_SCANCODE_4: return Key::Num4; case SDL_SCANCODE_5: return Key::Num5;
    case SDL_SCANCODE_6: return Key::Num6; case SDL_SCANCODE_7: return Key::Num7;
    case SDL_SCANCODE_8: return Key::Num8; case SDL_SCANCODE_9: return Key::Num9;
    case SDL_SCANCODE_SPACE: return Key::Space;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return Key::Enter;
    case SDL_SCANCODE_ESCAPE: return Key::Escape;
    case SDL_SCANCODE_BACKSPACE: return Key::Backspace;
    case SDL_SCANCODE_TAB: return Key::Tab;
    case SDL_SCANCODE_DELETE: return Key::Delete;
    case SDL_SCANCODE_HOME: return Key::Home; case SDL_SCANCODE_END: return Key::End;
    case SDL_SCANCODE_LEFT: return Key::Left; case SDL_SCANCODE_RIGHT: return Key::Right;
    case SDL_SCANCODE_UP: return Key::Up; case SDL_SCANCODE_DOWN: return Key::Down;
    case SDL_SCANCODE_LSHIFT: return Key::LeftShift; case SDL_SCANCODE_RSHIFT: return Key::RightShift;
    case SDL_SCANCODE_LCTRL: return Key::LeftCtrl; case SDL_SCANCODE_RCTRL: return Key::RightCtrl;
    case SDL_SCANCODE_LALT: return Key::LeftAlt; case SDL_SCANCODE_RALT: return Key::RightAlt;
    case SDL_SCANCODE_MINUS: return Key::Minus; case SDL_SCANCODE_EQUALS: return Key::Equals;
    case SDL_SCANCODE_COMMA: return Key::Comma; case SDL_SCANCODE_PERIOD: return Key::Period;
    case SDL_SCANCODE_SLASH: return Key::Slash; case SDL_SCANCODE_BACKSLASH: return Key::Backslash;
    case SDL_SCANCODE_SEMICOLON: return Key::Semicolon; case SDL_SCANCODE_APOSTROPHE: return Key::Apostrophe;
    case SDL_SCANCODE_F1: return Key::F1; case SDL_SCANCODE_F2: return Key::F2;
    case SDL_SCANCODE_F3: return Key::F3; case SDL_SCANCODE_F4: return Key::F4;
    case SDL_SCANCODE_F5: return Key::F5; case SDL_SCANCODE_F6: return Key::F6;
    case SDL_SCANCODE_F7: return Key::F7; case SDL_SCANCODE_F8: return Key::F8;
    case SDL_SCANCODE_F9: return Key::F9; case SDL_SCANCODE_F10: return Key::F10;
    case SDL_SCANCODE_F11: return Key::F11; case SDL_SCANCODE_F12: return Key::F12;
    default: return Key::Unknown;
  }
}
#endif

constexpr std::size_t kKeyCount = static_cast<std::size_t>(Key::Count);
constexpr std::size_t kButtonCount = static_cast<std::size_t>(MouseButton::Count);
constexpr std::size_t kCursorCount = static_cast<std::size_t>(CursorShape::Count);

} // namespace

#ifdef __EMSCRIPTEN__
// KeyboardEvent.code -> Key. `code` is the PHYSICAL key, which is what Key
// names, so this is a rename and not a layout decision: a Dvorak typist's
// "KeyW" is the same key a QWERTY typist's is, and both walk forward.
Key fromDomCode(const char* code) {
  const std::string c = code;
  if (c.size() == 4 && c.compare(0, 3, "Key") == 0 && c[3] >= 'A' && c[3] <= 'Z') {
    return static_cast<Key>(static_cast<int>(Key::A) + (c[3] - 'A'));
  }
  if (c.size() == 6 && c.compare(0, 5, "Digit") == 0 && c[5] >= '0' && c[5] <= '9') {
    return static_cast<Key>(static_cast<int>(Key::Num0) + (c[5] - '0'));
  }
  if (c.size() == 7 && c.compare(0, 6, "Numpad") == 0 && c[6] >= '0' && c[6] <= '9') {
    return static_cast<Key>(static_cast<int>(Key::Num0) + (c[6] - '0'));
  }
  if (c.size() >= 2 && c[0] == 'F' && std::isdigit(static_cast<unsigned char>(c[1]))) {
    const int n = std::atoi(c.c_str() + 1);
    if (n >= 1 && n <= 12) return static_cast<Key>(static_cast<int>(Key::F1) + (n - 1));
  }
  struct Named { const char* code; Key key; };
  static const Named kNamed[] = {
    {"Space", Key::Space},           {"Enter", Key::Enter},
    {"NumpadEnter", Key::Enter},     {"Escape", Key::Escape},
    {"Backspace", Key::Backspace},   {"Tab", Key::Tab},
    {"Delete", Key::Delete},         {"Home", Key::Home},
    {"End", Key::End},               {"ArrowLeft", Key::Left},
    {"ArrowRight", Key::Right},      {"ArrowUp", Key::Up},
    {"ArrowDown", Key::Down},        {"ShiftLeft", Key::LeftShift},
    {"ShiftRight", Key::RightShift}, {"ControlLeft", Key::LeftCtrl},
    {"ControlRight", Key::RightCtrl},{"AltLeft", Key::LeftAlt},
    {"AltRight", Key::RightAlt},     {"MetaLeft", Key::LeftCtrl},
    {"MetaRight", Key::RightCtrl},   {"Minus", Key::Minus},
    {"NumpadSubtract", Key::Minus},  {"Equal", Key::Equals},
    {"NumpadAdd", Key::Equals},      {"Comma", Key::Comma},
    {"Period", Key::Period},         {"NumpadDecimal", Key::Period},
    {"Slash", Key::Slash},           {"NumpadDivide", Key::Slash},
    {"Backslash", Key::Backslash},   {"Semicolon", Key::Semicolon},
    {"Quote", Key::Apostrophe},
  };
  for (const Named& named : kNamed) {
    if (c == named.code) return named.key;
  }
  return Key::Unknown;
}

// KeyboardEvent.key -> Key, for the editing keys only. A phone's keyboard has
// no physical keys, so it may leave `code` empty and name only the key it
// meant -- and a Backspace or an Enter matched on `code` alone then never
// happens, which leaves a field that cannot be corrected and a chat line that
// cannot be sent. Letters are not mapped: their text arrives as text anyway,
// and a soft keyboard's "w" is not a request to walk.
Key fromDomKey(const char* name) {
  struct Named { const char* key; Key value; };
  static const Named kNamed[] = {
    {"Enter", Key::Enter},         {"Backspace", Key::Backspace},
    {"Delete", Key::Delete},       {"Tab", Key::Tab},
    {"Escape", Key::Escape},       {"ArrowLeft", Key::Left},
    {"ArrowRight", Key::Right},    {"ArrowUp", Key::Up},
    {"ArrowDown", Key::Down},      {"Home", Key::Home},
    {"End", Key::End},
  };
  for (const Named& named : kNamed) {
    if (std::strcmp(name, named.key) == 0) return named.value;
  }
  return Key::Unknown;
}

// The clipboard a page is allowed to read without asking is the one the user
// just pasted into it, so that is what is kept. navigator.clipboard.readText()
// would need a permission prompt mid-game; a paste event needs none.
EM_JS(void, web_clipboard_init, (), {
  Module.cppCanvasClipboard = "";
  // Bumped on every paste, never reset. pump() watches it for a change rather
  // than for a flag it would have to clear, so a paste that lands while the
  // page is between frames is still delivered to the frame that follows.
  Module.cppCanvasPasteSeq = 0;
  addEventListener('paste', (event) => {
    Module.cppCanvasClipboard = (event.clipboardData || window.clipboardData).getData('text') || "";
    Module.cppCanvasPasteSeq = (Module.cppCanvasPasteSeq | 0) + 1;
  });
});
EM_JS(int, web_clipboard_paste_seq, (), {
  return Module.cppCanvasPasteSeq | 0;
});
// Into a caller-owned buffer rather than a malloc'd string: _malloc is not
// exported to JavaScript by default, and needing it would make this file
// impose a link setting on every program that draws a window.
//
// So a paste comes back in two calls, the same way a stored value does: size()
// measures the UTF-8 the value will occupy, the caller sizes a buffer to match
// and get() fills it. A fixed buffer here cut a long paste mid-line instead --
// silently, because stringToUTF8 truncates rather than reporting a short write.
EM_JS(int, web_clipboard_size, (), {
  // TextEncoder rather than the runtime's lengthBytesUTF8: that helper is only
  // linked into a program when something else in it asked for one.
  return new TextEncoder().encode(Module.cppCanvasClipboard || "").length + 1;
});
EM_JS(void, web_clipboard_get, (char* out, int capacity), {
  stringToUTF8(Module.cppCanvasClipboard || "", out, capacity);
});
EM_JS(void, web_clipboard_set, (const char* text), {
  const value = UTF8ToString(text);
  Module.cppCanvasClipboard = value;
  if (navigator.clipboard) navigator.clipboard.writeText(value).catch(() => {});
});
// Window::setDomGuard. Everything in the document when it is turned on is the
// page's own; after that an element is kept only if whoever added it said so
// through Module.cppDomOwn. A WeakSet and not an id or an attribute, which the
// injected element could carry too. The observer is in no global, so a script
// cannot disconnect it by name.
EM_JS(void, web_dom_guard, (int on), {
  if (!on) { if (Module.cppDomRelease) Module.cppDomRelease(); return; }
  if (Module.cppDomOwn || typeof MutationObserver === 'undefined') return;
  const owned = new WeakSet();
  for (const node of document.querySelectorAll('*')) owned.add(node);
  const seen = new Set();
  const observer = new MutationObserver((records) => {
    for (const record of records) {
      for (const node of record.addedNodes) {
        if (owned.has(node) || !node.parentNode) continue;
        // Text is how an owned element says things; only loose in the page
        // itself is it somebody else's.
        const loose = node.nodeType === 3 && node.textContent.trim() &&
                      (record.target === document.body || record.target === document.documentElement);
        if (node.nodeType !== 1 && !loose) continue;
        node.parentNode.removeChild(node);
        const name = node.nodeName.toLowerCase();
        if (!seen.has(name)) { seen.add(name); console.warn('cpp_canvas: removed an injected ' + name); }
      }
    }
  });
  observer.observe(document, {childList: true, subtree: true});
  Module.cppDomOwn = (node) => { owned.add(node); return node; };
  Module.cppDomRelease = () => { observer.disconnect(); delete Module.cppDomOwn; delete Module.cppDomRelease; };
});
EM_JS(void, web_set_cursor, (const char* element, const char* shape), {
  const node = document.getElementById(UTF8ToString(element));
  if (node) node.style.cursor = UTF8ToString(shape);
});
// Whether the page lost the GPU canvas's WebGL context since last asked
// (detail/webgpu.h sets it): the element is then swapped for a fresh one.
EM_JS(int, web_take_gpu_lost, (), { const lost = !!Module.cppGpuLost; Module.cppGpuLost = false; return lost ? 1 : 0; });
// Window::setAccelerated on the page: read by the next element Canvas.
EM_JS(void, web_set_gpu, (int on), { Module.cppCanvasGpu = !!on; });
// Swaps the element for a shallow copy -- same id, class, style and inline
// handlers, but no context and no listeners -- so the next getContext on it
// can take new options. The old one keeps its context until it is collected.
EM_JS(void, web_replace_canvas, (const char* element), {
  const old = document.getElementById(UTF8ToString(element));
  if (!old) return;
  const fresh = old.cloneNode(false);
  Module.cppDomOwn && Module.cppDomOwn(fresh);
  old.replaceWith(fresh);
  if (Module.canvas === old) Module.canvas = fresh;
});
// CSS pixels, which are this backend's "points". Read every pump for the same
// reason the native path re-reads the window size: a resize, a zoom and a
// drag onto another display are three different events and only one of them
// is reliably delivered.
//
// The layout box, not clientWidth/clientHeight. Those are rounded to whole CSS
// pixels, and on a display whose device pixel ratio is not a whole number --
// most Android phones and tablets: 2.625, 2.75, 1.5 -- the viewport is not a
// whole number of CSS pixels either. A Pixel's 1080 device pixels are 411.43
// CSS pixels; clientWidth says 411, the backing store came out at 1079 pixels,
// and the browser stretched those 1079 across 1080 -- a resample that softens
// every edge on the screen. The unrounded width times the ratio is the panel's
// own pixel count again.
EM_JS(double, web_css_width, (const char* element), {
  const node = document.getElementById(UTF8ToString(element));
  return node ? node.getBoundingClientRect().width : 0;
});
EM_JS(double, web_css_height, (const char* element), {
  const node = document.getElementById(UTF8ToString(element));
  return node ? node.getBoundingClientRect().height : 0;
});

// How much of the element's bottom the on-screen keyboard is covering, in CSS
// pixels: zero unless OUR keyboard -- the one web_soft_keyboard raised -- is up.
//
// A phone or tablet browser does not shrink the page for its keyboard any
// more (iOS never did; Chrome on Android stopped in 108): the layout viewport,
// and with it the canvas, stays the size it was, and the keyboard is laid OVER
// the bottom of it. Only the visual viewport shrinks, and that is what this
// measures against. On an iPad in landscape that is the bottom half of the
// screen -- the chat line and most of the sign-in form -- which the player is
// then typing into blind.
//
// Gated on the stand-in <input> actually holding the focus, so the keyboard
// being put away from its own "hide" key counts as gone at once, and on the
// page not being pinch-zoomed, which shrinks the visual viewport for a reason
// that has nothing to do with a keyboard.
EM_JS(double, web_keyboard_overlap, (const char* element), {
  const view = window.visualViewport;
  const node = document.getElementById(UTF8ToString(element));
  const field = document.activeElement;
  if (!view || !node || !field || field.id !== '__cpp_canvas_soft_keyboard') return 0;
  if (Math.abs(view.scale - 1) > 0.01) return 0;
  const covered = node.getBoundingClientRect().bottom - (view.offsetTop + view.height);
  return covered > 0 ? covered : 0;
});

// Whether the primary pointing device is a finger. The same query the browser
// client asks, and the only thing a page can say about it before anything has
// been touched.
//
// Plus the one tablet that answers it wrong. An iPad asking for the desktop
// site -- the default for every iPad since iPadOS 13 -- calls itself a Mac in
// its user agent, and with a Magic Keyboard or a trackpad attached its primary
// pointer is "fine" as well. What it cannot hide is its touch points: no Mac
// has any. Without this the controls only came up after the first touch,
// which on an iPad meant a player spawned into a world they could not move in
// until they had tapped somewhere and found out they could.
EM_JS(int, web_coarse_pointer, (), {
  if (window.matchMedia && window.matchMedia('(pointer: coarse)').matches) return 1;
  const touchMac = (navigator.maxTouchPoints || 0) > 1 &&
                   /Macintosh|MacIntel/.test(navigator.userAgent + ' ' + (navigator.platform || ""));
  return touchMac ? 1 : 0;
});

// The invisible <input> that stands in for a focusable canvas.
//
// Invisible rather than hidden: display:none and visibility:hidden both refuse
// focus, and a field that cannot be focused cannot summon a keyboard. The 16px
// font is not decoration either -- iOS zooms the whole page when a smaller
// field takes focus, and the zoom does not come back.
//
// Two paths bring text out of it, because keyboards disagree about what a key
// is. A desktop keyboard -- and iOS's -- sends a keydown naming the character,
// which the key handler below types and cancels, so the element never changes.
// Android's keyboards send "Unidentified" for every key and do their work on
// the element itself: composing a word, swapping in a suggestion, deleting
// through it. For those, the element's value is read after each change and
// the difference is queued as "erase N, then insert this" -- the only form
// that a correction ("helo" -> "hello") survives.
//
// The value always starts with one space the player did not type. Deleting it
// is how a Backspace past everything typed since the field was tapped shows
// up at all: a keyboard with an empty box to work on reports nothing.
EM_JS(void, web_soft_keyboard, (int wanted), {
  let node = document.getElementById('__cpp_canvas_soft_keyboard');
  if (!node) {
    if (!wanted) return;
    node = document.createElement('input');
    node.id = '__cpp_canvas_soft_keyboard';
    node.type = 'text';
    node.setAttribute('autocomplete', 'off');
    node.setAttribute('autocapitalize', 'off');
    node.setAttribute('autocorrect', 'off');
    node.setAttribute('spellcheck', 'false');
    node.setAttribute('enterkeyhint', 'go');
    node.style.cssText =
        'position:fixed;top:35%;left:50%;width:2px;height:2px;opacity:0;' +
        'font-size:16px;border:none;padding:0;background:transparent;' +
        'pointer-events:none;z-index:-1;';

    Module.cppSoftErase = 0;
    Module.cppSoftText = "";
    node.__last = ' ';
    node.__composing = false;
    // Back to the lone space, but never mid-word: resetting under a keyboard
    // that is composing throws its word away. Only once the space is gone, or
    // once the box has grown long enough to be worth trimming.
    const settle = () => {
      if (node.__composing) return;
      if (node.value.startsWith(' ') && node.value.length <= 64) return;
      node.value = ' ';
      node.__last = ' ';
    };
    // iOS scrolls the document to bring a focused field into view, overflow:
    // hidden or not, and does not always scroll it back when the keyboard
    // goes: the canvas was then left shifted up by however far it went, with
    // a black band under it, until the next rotation. Nothing on this page
    // ever scrolls on purpose, so whenever the field lets go -- from here or
    // from the keyboard's own "hide" key -- the page goes back to the top.
    node.addEventListener('blur', () => {
      if (window.scrollX || window.scrollY) window.scrollTo(0, 0);
    });
    node.addEventListener('compositionstart', () => { node.__composing = true; });
    node.addEventListener('compositionend', () => { node.__composing = false; settle(); });
    node.addEventListener('input', (event) => {
      const before = Array.from(node.__last);
      const after = Array.from(node.value);
      node.__last = node.value;
      const kind = event.inputType || "";
      // A paste is the page's own paste listener's to deliver; taking it here
      // too would put it in twice. So is a character a keydown already typed,
      // should a keyboard both name the key and insert it.
      const keyed = kind === 'insertText' && event.data === Module.cppSoftKeyed &&
                    performance.now() - (Module.cppSoftKeyedAt || 0) < 100;
      Module.cppSoftKeyed = null;
      if (kind !== 'insertFromPaste' && kind !== 'insertFromDrop' && !keyed) {
        let same = 0;
        while (same < before.length && same < after.length && before[same] === after[same]) ++same;
        let erase = before.length - same;
        // Folded into what is already queued for this frame: an erase takes
        // back queued text before it reaches anything the field holds.
        const queued = Array.from(Module.cppSoftText);
        while (erase > 0 && queued.length > 0) { queued.pop(); --erase; }
        Module.cppSoftErase += erase;
        Module.cppSoftText = queued.join("") + after.slice(same).join("");
      }
      settle();
    });
    Module.cppDomOwn && Module.cppDomOwn(node);
    document.body.appendChild(node);
  }
  if (wanted) {
    // Fresh for every tap: the tap may have put the caret somewhere else in
    // the field, and the keyboard's idea of the text around it is now wrong.
    node.value = ' ';
    node.__last = ' ';
    node.__composing = false;
    node.focus({ preventScroll: true });
  } else {
    node.blur();
  }
});
// What the keyboard did to the element since the last frame, taken once.
EM_JS(int, web_soft_erase_take, (), {
  const n = Module.cppSoftErase | 0;
  Module.cppSoftErase = 0;
  return n;
});
EM_JS(int, web_soft_text_size, (), {
  return new TextEncoder().encode(Module.cppSoftText || "").length + 1;
});
EM_JS(void, web_soft_text_take, (char* out, int capacity), {
  stringToUTF8(Module.cppSoftText || "", out, capacity);
  Module.cppSoftText = "";
});
// The character a keydown just typed, so the element's echo of it -- from a
// keyboard that both names the key and inserts it -- is not typed again.
EM_JS(void, web_soft_keyed, (const char* text), {
  Module.cppSoftKeyed = UTF8ToString(text);
  Module.cppSoftKeyedAt = performance.now();
});
// Whether each event came from the browser rather than from a script's
// dispatchEvent, written into `bit` (a wasm int) before any handler of the
// window's sees the event: capture listeners on the window run ahead of the
// element's and the window's own. Emscripten's event structs have no field for
// isTrusted. Not window.event, which any script can redefine with one line;
// these listeners are reachable from nowhere, and the bit only through the
// heap. One input to the pointer physics, not the verdict.
EM_JS(void, web_trust_watch, (int* bit), {
  const watch = (event) => { HEAP32[bit >> 2] = event.isTrusted ? 1 : 0; };
  for (const type of ['mousemove', 'mousedown', 'mouseup', 'mouseenter', 'mouseleave', 'click',
                      'touchstart', 'touchmove', 'touchend', 'touchcancel', 'focus', 'blur']) {
    addEventListener(type, watch, { capture: true, passive: true });
  }
});
// Window::setTitle. A <title> made here is handed to the DOM guard first, or
// the guard would take it straight back out.
EM_JS(void, web_set_title, (const char* text), {
  const value = UTF8ToString(text);
  let node = document.querySelector('title');
  if (!node) {
    node = document.createElement('title');
    if (Module.cppDomOwn) Module.cppDomOwn(node);
    document.head.appendChild(node);
  }
  node.textContent = value;
});
// Window::setIcon: the pixels become a PNG data URL on the page's icon link
// (made, and handed to the DOM guard, if the page has none).
EM_JS(void, web_set_icon, (const unsigned char* rgba, int width, int height), {
  try {
    const surface = document.createElement('canvas');
    surface.width = width;
    surface.height = height;
    const context = surface.getContext('2d');
    const image = context.createImageData(width, height);
    image.data.set(HEAPU8.subarray(rgba, rgba + width * height * 4));
    context.putImageData(image, 0, 0);
    const links = document.querySelectorAll('link[rel~="icon"]');
    let link = links[0];
    for (let i = 1; i < links.length; ++i) links[i].remove();
    if (!link) {
      link = document.createElement('link');
      link.rel = 'icon';
      if (Module.cppDomOwn) Module.cppDomOwn(link);
      document.head.appendChild(link);
    }
    link.type = 'image/png';
    link.removeAttribute('sizes');
    link.href = surface.toDataURL('image/png');
  } catch (e) {
    console.warn('cpp_canvas: could not set the icon: ' + e);
  }
});
// WindowFlags::Fullscreen on the page. The browser refuses it unless a click
// or key came shortly before, which is why the refusal is swallowed.
EM_JS(void, web_set_fullscreen, (int on), {
  const d = document;
  const current = d.fullscreenElement || d.webkitFullscreenElement;
  const settle = (p) => { if (p && p.catch) p.catch(() => {}); };
  try {
    if (on && !current) {
      const root = d.documentElement;
      if (root.requestFullscreen) settle(root.requestFullscreen());
      else if (root.webkitRequestFullscreen) root.webkitRequestFullscreen();
    } else if (!on && current) {
      if (d.exitFullscreen) settle(d.exitFullscreen());
      else if (d.webkitExitFullscreen) d.webkitExitFullscreen();
    }
  } catch (e) {}
});
EM_JS(int, web_is_fullscreen, (), {
  return (document.fullscreenElement || document.webkitFullscreenElement) ? 1 : 0;
});
#endif

namespace {
// TitleBar::Custom's buttons, in the order they are laid out at the right.
enum class BarButton : int { None = -1, Minimize = 0, Maximize = 1, Close = 2 };

// TitleBarLook::Host, for this build and this desktop.
TitleBarLook hostLook() {
#if defined(__EMSCRIPTEN__)
  return TitleBarLook::Windows1;
#elif defined(__APPLE__)
  return TitleBarLook::MacOS;
#elif defined(_WIN32)
  return TitleBarLook::Windows11;
#else
  // XDG_CURRENT_DESKTOP is a colon-separated list ("ubuntu:GNOME"); Plasma
  // says KDE. Everything else is closest to Adwaita, which GTK draws for
  // most of them anyway.
  const char* desktop = std::getenv("XDG_CURRENT_DESKTOP");
  if (desktop && std::strstr(desktop, "KDE")) return TitleBarLook::Kde;
  return TitleBarLook::Gnome;
#endif
}

// Where a look's buttons sit, in points. Each is a `size`-wide shape (a
// circle for the round looks) every `pitch` points, the first `margin` from
// the bar's edge; what a press hits is the pitch-wide slot around it, the
// bar's full height.
struct BarMetrics {
  bool round = false;
  float size = 0, pitch = 0, margin = 0;
};
BarMetrics barMetrics(TitleBarLook look, float height) {
  BarMetrics m;
  switch (look) {
    case TitleBarLook::MacOS:
      m.round = true; m.size = 12; m.pitch = 20;
      m.margin = std::max(8.f, (height - m.size) / 2);
      break;
    case TitleBarLook::Gnome:
      m.round = true; m.size = 24; m.pitch = 30;
      m.margin = std::max(4.f, std::min(11.f, (height - m.size) / 2));
      break;
    case TitleBarLook::Kde:
      m.round = true; m.size = 18; m.pitch = 22;
      m.margin = std::max(4.f, std::min(8.f, (height - m.size) / 2));
      break;
    case TitleBarLook::Windows1:
      // Square boxes, each with the black rule before it, flush with the edge.
      m.size = m.pitch = height * 14 / 16;
      break;
    default:
      // Windows: 46 x 32 boxes flush with the edge.
      m.size = m.pitch = height * 1.4375f;
      break;
  }
  return m;
}
}  // namespace

TitleBarStyle::TitleBarStyle(TitleBarLook lookIn, bool dark)
    : look(lookIn == TitleBarLook::Host ? hostLook() : lookIn) {
  const auto pick = [dark](Color d, Color l) { return dark ? d : l; };
  fontWeight = 400;
  centerTitle = true;
  buttonsOnLeft = false;
  switch (look) {
    case TitleBarLook::Host:  // resolved above
    case TitleBarLook::Windows10:
      height = 32;
      background = pick({32, 33, 36}, {255, 255, 255});
      text = pick({232, 234, 237}, {0, 0, 0});
      buttonHover = pick({255, 255, 255, 36}, {0, 0, 0, 26});
      closeHover = {232, 17, 35};
      fontFamily = "'Segoe UI', system-ui, sans-serif";
      fontSize = 12;
      centerTitle = false;
      break;
    case TitleBarLook::Windows1:
      // The EGA palette: light blue, white, black.
      height = 20;
      background = {84, 84, 252};
      text = {255, 255, 255};
      buttonHover = {0, 0, 0, 0};
      closeHover = {0, 0, 0, 0};
      fontFamily = "Fixedsys, 'Fixedsys Excelsior', 'Lucida Console', Monaco, 'DejaVu Sans Mono', ui-monospace, monospace";
      fontSize = 14;
      fontWeight = 700;
      break;
    case TitleBarLook::Windows11:
      height = 32;
      background = pick({32, 32, 32}, {243, 243, 243});
      text = pick({255, 255, 255}, {26, 26, 26});
      buttonHover = pick({255, 255, 255, 15}, {0, 0, 0, 10});
      closeHover = {196, 43, 28};
      fontFamily = "'Segoe UI Variable Text', 'Segoe UI', system-ui, sans-serif";
      fontSize = 12;
      centerTitle = false;
      break;
    case TitleBarLook::MacOS:
      height = 28;
      background = pick({54, 54, 54}, {236, 236, 236});
      text = pick({223, 223, 223}, {77, 77, 77});
      buttonHover = pick({255, 255, 255, 36}, {0, 0, 0, 26});
      closeHover = buttonHover;
      fontFamily = "-apple-system, BlinkMacSystemFont, system-ui, sans-serif";
      fontSize = 13;
      fontWeight = 600;
      buttonsOnLeft = true;
      break;
    case TitleBarLook::Gnome:
      height = 46;
      background = pick({48, 48, 48}, {235, 235, 235});
      text = pick({255, 255, 255}, {46, 46, 46});
      buttonHover = pick({255, 255, 255, 38}, {0, 0, 0, 38});
      closeHover = buttonHover;
      fontFamily = "'Adwaita Sans', Cantarell, system-ui, sans-serif";
      fontSize = 15;
      fontWeight = 700;
      break;
    case TitleBarLook::Kde:
      height = 30;
      background = pick({42, 46, 50}, {222, 224, 226});
      text = pick({252, 252, 252}, {35, 38, 41});
      buttonHover = pick({252, 252, 252, 60}, {35, 38, 41, 45});
      closeHover = {218, 68, 83};
      fontFamily = "'Noto Sans', system-ui, sans-serif";
      fontSize = 13;
      break;
  }
}

struct Window::Impl {
#ifdef __EMSCRIPTEN__
  // The element every frame is drawn into, and the two clocks the native path
  // keeps in SDL performance counters.
  std::string elementId = "canvas";
  double startMillis = 0, lastFrameMillis = 0;
  // Whether the element's 2D context was made desynchronized. Fixed for the
  // element's life, so it trails `desynchronized` until replaceElement().
  bool elementDesynchronized = false;
  // Whether the element-targeted DOM callbacks are installed -- between
  // open() and close(), and the reason replaceElement() moves them across.
  bool canvasEventsBound = false;

  // Edge events, waiting for a frame to observe them.
  //
  // The native backend clears the edges at the top of pump() because the
  // events that refill them are still sitting in SDL`s queue, and the drain
  // immediately below re-applies them. DOM events have no queue: they were
  // delivered by callback at some point between the last frame and this one,
  // so clearing on entry throws every one of them away. A click that goes down
  // and up inside one frame gap -- which at 16ms a frame is most clicks --
  // would then never be seen at all, and no button in the game would work.
  //
  // So the callbacks record here and pump() moves the set across in one go.
  // Accumulating rather than overwriting is what lets a press and its release
  // arrive on the same frame, exactly as they do natively when both come out
  // of a single drain.
  std::array<bool, kKeyCount> pendingPressed{}, pendingReleased{}, pendingTypedKeys{};
  std::array<bool, kButtonCount> pendingDownEdge{}, pendingUpEdge{};
  float pendingWheel = 0;
  std::string pendingTyped;
  int pendingErase = 0;
  // The paste counter as of the last frame, and whether it moved since.
  int pasteSeq = 0;
  bool pasted = false;

  void takePendingEvents() {
    takeSoftKeyboardEdits();
    pressed = pendingPressed;
    released = pendingReleased;
    typedKeys = pendingTypedKeys;
    mouseDownEdge = pendingDownEdge;
    mouseUpEdge = pendingUpEdge;
    wheel = pendingWheel;
    typed = pendingTyped;
    typedErase = pendingErase;

    pendingPressed.fill(false);
    pendingReleased.fill(false);
    pendingTypedKeys.fill(false);
    pendingDownEdge.fill(false);
    pendingUpEdge.fill(false);
    pendingWheel = 0;
    pendingTyped.clear();
    pendingErase = 0;

    // A paste is a page event rather than a key: the browser fires it after
    // the keystroke's own default action, and fires it for the context menu
    // and the touch keyboard too. Watching the counter is what catches all
    // three without the page ever reading the clipboard unprompted.
    const int seq = web_clipboard_paste_seq();
    pasted = seq != pasteSeq;
    pasteSeq = seq;
  }

  /// Folds what the keyboard did to the on-screen keyboard's element into
  /// this frame's typing, AFTER whatever keydowns typed: an erase takes back
  /// characters still waiting to be typed before it reaches the field. See
  /// web_soft_keyboard.
  void takeSoftKeyboardEdits() {
    int erase = web_soft_erase_take();
    const int size = web_soft_text_size();
    std::string text;
    if (size > 1) {
      text.assign(static_cast<std::size_t>(size), '\0');
      web_soft_text_take(&text[0], size);
      text.resize(std::strlen(text.c_str()));
    }
    for (; erase > 0 && !pendingTyped.empty(); --erase) {
      // One character, however many bytes: back over the continuation bytes.
      std::size_t at = pendingTyped.size() - 1;
      while (at > 0 && (static_cast<unsigned char>(pendingTyped[at]) & 0xC0) == 0x80) --at;
      pendingTyped.erase(at);
    }
    pendingErase += erase;
    pendingTyped += text;
  }
#else
  SDL_Window* window = nullptr;
  SDL_Renderer* renderer = nullptr;
  SDL_Texture* texture = nullptr;
  // GPU mode: the canvas draws itself through this OpenGL context
  // (canvasAttachGpu) and present() shows it, with no renderer or texture.
  SDL_GLContext gl = nullptr;
  std::vector<std::uint8_t> rgba;
  Uint64 startCounter = 0, lastFrameCounter = 0;
  // Opened with visible = false: nothing is ever uploaded or presented.
  bool hidden = false;
#endif
  std::unique_ptr<Canvas> canvas;
  // Whether open() tries the GPU (native only). CPP_CANVAS_GPU=0 turns it off.
  bool accelerated = [] { const char* e = std::getenv("CPP_CANVAS_GPU"); return !(e && e[0] == '0'); }();
  // The window as the OS sees it, in points.
  // Doubles because a page's are not whole numbers: see web_css_width.
  double pointWidth = 0, pointHeight = 0;
  // The canvas's backing store, in pixels.
  int pixelWidth = 0, pixelHeight = 0;
  // The design space, in design units. Zero until setDesignSize().
  int designWidth = 0, designHeight = 0;
  // The reported size, in design units. Ceiled, never floored: a full-screen
  // fill written as fillRect(0, 0, width(), height()) has to cover the last
  // pixel column, and half a design unit of overdraw is cheaper than a seam.
  int viewWidth = 0, viewHeight = 0;
  double devicePixelRatio = 1.0;
  double renderScale = 1.0;
  // What setDesynchronized asked for. See elementDesynchronized for what the
  // page actually has.
  bool desynchronized = false;
  // setAccelerated changed the GPU choice on an open page: the element is
  // swapped for a fresh one (a WebGL element can never have a 2D context, nor
  // the reverse) at the next refreshGeometry.
  bool gpuSwap = false;
  // What setInputGuard asked for. Only the browser handlers read it.
  bool inputGuard = false;
  // Whether the event being handled came from the browser (web_trust_watch).
  int eventTrusted = 1;
  bool trustWatched = false;
  // Points per design unit, and canvas pixels per design unit. `fit` is what
  // the mouse is divided by; `uiScale` is the caller's base transform.
  double fit = 1.0;
  double uiScale = 1.0;
  // See Window::setViewLift and Window::softKeyboardOverlap. Both in design
  // units; both zero natively, where nothing covers the window.
  double viewLift = 0;
  double keyboardOverlap = 0;
  /// The frame's lift as the pointer sees it: a point on the screen is that
  /// much further down the frame the caller drew.
  float lift() const { return static_cast<float>(viewLift); }
  bool shouldClose = false;

  // -- the window itself: title, icon, flags, title bar ---------------------
  // Kept here as well as in the OS, so a window made again by setAccelerated
  // (or opened after they were set) comes back the same.
  std::string title;
  std::vector<std::uint8_t> iconRgba;
  int iconWidth = 0, iconHeight = 0;
  WindowFlags flags = WindowFlags::Resizable;
  TitleBar titleBar = TitleBar::System;
  TitleBarStyle barStyle;
  // The bar button under the pointer, and the one a left press on the bar
  // landed on (None for the bar's empty part).
  BarButton barHover = BarButton::None;
  BarButton barPressed = BarButton::None;
  // Buttons whose press landed on the bar: their release is the bar's too, and
  // they read as up to the caller until then.
  std::array<bool, kButtonCount> barHeld{};
  // See Window::setTitleBarRegions: the caller's interactive parts of the bar,
  // in design units.
  std::vector<WindowRect> barRegions;
#ifndef __EMSCRIPTEN__
  // Double-click on the bar's empty part, outside Windows (which does it
  // itself): when, and where, the last press there was.
  double barLastPress = -1;
  int barLastX = 0, barLastY = 0;
  bool barButtonWasDown = false;
#endif

  bool has(WindowFlags flag) const { return hasFlag(flags, flag); }
  bool borderless() const { return has(WindowFlags::Borderless) || titleBar == TitleBar::Custom; }
  bool liveFullscreen() const {
#ifdef __EMSCRIPTEN__
    return web_is_fullscreen() != 0;
#else
    return window && (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
#endif
  }
  bool liveMaximized() const {
#ifdef __EMSCRIPTEN__
    return false;
#else
    return window && (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0;
#endif
  }
  bool barShown() const { return titleBar == TitleBar::Custom && !liveFullscreen(); }
  // Whether the window is the one taking input: the bar greys out, as the
  // system's does, while it is not. A hidden window renders to a file, and
  // there it is drawn active.
  bool barActive() const {
#ifdef __EMSCRIPTEN__
    return true;
#else
    return hidden || !window || (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
#endif
  }
  BarMetrics barMetricsNow() const { return barMetrics(barStyle.look, barStyle.height); }
  // A button's slot: what a press on it hits.
  float barButtonWidth() const { return barMetricsNow().pitch; }
  // How far the buttons reach in from their edge, in points.
  float barButtonsExtent(int count) const {
    if (count <= 0) return 0;
    const BarMetrics m = barMetricsNow();
    return m.margin + m.pitch * (count - 1) + m.size + (m.round ? m.margin / 2 : 0.f);
  }

  // The bar's buttons and the left edges of their slots, in points; each is
  // barButtonWidth() wide and the bar's height tall. Returns how many.
  int barButtons(std::array<std::pair<BarButton, float>, 3>& out) const {
    std::array<BarButton, 3> order{};
    int count = 0;
#ifdef __EMSCRIPTEN__
    // A page cannot be minimized or closed by its program; the one button
    // takes it fullscreen.
    order[count++] = BarButton::Maximize;
#else
    if (barStyle.buttonsOnLeft) {
      order[count++] = BarButton::Close;
      order[count++] = BarButton::Minimize;
      if (has(WindowFlags::Resizable)) order[count++] = BarButton::Maximize;
    } else {
      order[count++] = BarButton::Minimize;
      if (has(WindowFlags::Resizable)) order[count++] = BarButton::Maximize;
      order[count++] = BarButton::Close;
    }
#endif
    const BarMetrics m = barMetricsNow();
    // The first shape's left edge, then its slot's, centred on it.
    const float first = barStyle.buttonsOnLeft
        ? m.margin
        : static_cast<float>(pointWidth) - m.margin - m.pitch * (count - 1) - m.size;
    const float start = first - (m.pitch - m.size) / 2;
    for (int i = 0; i < count; ++i) out[i] = {order[i], start + m.pitch * i};
    return count;
  }
  BarButton barButtonAt(double x, double y) const {
    if (y < 0 || y >= barStyle.height || x < 0 || x >= pointWidth) return BarButton::None;
    std::array<std::pair<BarButton, float>, 3> buttons{};
    const int count = barButtons(buttons);
    for (int i = 0; i < count; ++i) {
      if (x >= buttons[i].second && x < buttons[i].second + barButtonWidth()) return buttons[i].first;
    }
    return BarButton::None;
  }
  bool onBar(double x, double y) const {
    return barShown() && y >= 0 && y < barStyle.height && x >= 0 && x < pointWidth;
  }
  // Whether a point (in points, like the bar) is on one of the caller's
  // regions. The regions are in the frame's design units, which the pointer
  // reaches through the fit and the view lift.
  bool onBarRegion(double x, double y) const {
    for (const WindowRect& r : barRegions) {
      const double x0 = r.x * fit, y0 = (r.y - viewLift) * fit;
      if (x >= x0 && x < x0 + r.w * fit && y >= y0 && y < y0 + r.h * fit) return true;
    }
    return false;
  }
  // The bar's empty part: what drags the window and double-click maximizes.
  bool onBarDragArea(double x, double y) const {
    return onBar(x, y) && barButtonAt(x, y) == BarButton::None && !onBarRegion(x, y);
  }
  // A design-unit pointer position (with the view lift in it) in points.
  double pointsX(float x) const { return x * fit; }
  double pointsY(float y) const { return (y - lift()) * fit; }

  void toggleMaximize() {
#ifdef __EMSCRIPTEN__
    web_set_fullscreen(web_is_fullscreen() ? 0 : 1);
#else
    if (!window || !has(WindowFlags::Resizable)) return;
    if (liveMaximized()) SDL_RestoreWindow(window);
    else SDL_MaximizeWindow(window);
#endif
  }
  void barAction(BarButton button) {
    switch (button) {
      case BarButton::Minimize:
#ifndef __EMSCRIPTEN__
        if (window) SDL_MinimizeWindow(window);
#endif
        break;
      case BarButton::Maximize: toggleMaximize(); break;
      case BarButton::Close: shouldClose = true; break;
      case BarButton::None: break;
    }
  }

  // A press of `index` at (x, y) points: true when it is the bar's.
  bool barPress(std::size_t index, double x, double y) {
    if (!onBar(x, y)) return false;
    // The caller's tab (or whatever it drew there): its press, not the bar's.
    if (barButtonAt(x, y) == BarButton::None && onBarRegion(x, y)) return false;
    barHeld[index] = true;
    if (index == static_cast<std::size_t>(MouseButton::Left)) barPressed = barButtonAt(x, y);
    return true;
  }
  // A release of `index` at (x, y) points: true when its press was the bar's.
  bool barRelease(std::size_t index, double x, double y) {
    if (!barHeld[index]) return false;
    barHeld[index] = false;
    if (index == static_cast<std::size_t>(MouseButton::Left)) {
      const BarButton pressed = barPressed;
      barPressed = BarButton::None;
      if (pressed != BarButton::None && barButtonAt(x, y) == pressed) barAction(pressed);
    }
    return true;
  }

  // Which button the pointer is over right now, for the hover highlight.
  BarButton hoveredBarButton() const {
    if (!barShown()) return BarButton::None;
#ifdef __EMSCRIPTEN__
    if (!pointerInside || pointerIsTouch) return BarButton::None;
    return barButtonAt(pointsX(mouseX), pointsY(mouseY));
#else
    // Asked of the OS rather than taken from the motion events: over the
    // bar's draggable part the platform keeps the pointer for itself, and the
    // move that left a button for it may never be reported.
    if (!window || !(SDL_GetWindowFlags(window) & SDL_WINDOW_MOUSE_FOCUS)) return BarButton::None;
    int gx = 0, gy = 0, wx = 0, wy = 0;
    SDL_GetGlobalMouseState(&gx, &gy);
    SDL_GetWindowPosition(window, &wx, &wy);
    return barButtonAt(gx - wx, gy - wy);
#endif
  }

  // TitleBar::Custom, over the top of the frame in canvas pixels.
  void drawBar(Canvas& c) {
    if (!barShown() || !(pointWidth > 0)) return;
    const float s = static_cast<float>(pixelWidth / pointWidth);
    const float h = barStyle.height * s;
    const float w = static_cast<float>(c.pixelWidth());
    const float bw = barButtonWidth() * s;
    c.save();
    c.resetTransform();
    c.setGlobalAlpha(1);
    c.setGlobalCompositeOperation("source-over");
    c.setFilter("none");
    c.setShadow("transparent", 0);
    c.setLineDash({});
    const TitleBarLook look = barStyle.look;
    const bool active = barActive();
    // Windows1 draws on a grid of whole pixels, `u` to its 16th of the bar.
    const float u = std::max(1.f, std::floor(h / 16));
    // Transparent: the caller painted the bar in its frame.
    if (barStyle.background.a != 0) {
      if (look == TitleBarLook::Windows1) {
        // Black rules above and below; between them the background, or
        // plain white in the background.
        c.setFillStyle(Color{0, 0, 0});
        c.fillRect(0, 0, w, h);
        c.setFillStyle(active ? barStyle.background : Color{255, 255, 255});
        c.fillRect(0, u, w, h - 2 * u);
      } else {
        c.setFillStyle(barStyle.background);
        c.fillRect(0, 0, w, h);
      }
    }

    std::array<std::pair<BarButton, float>, 3> buttons{};
    const int count = barButtons(buttons);
    const BarButton lit = barPressed != BarButton::None ? barPressed : barHover;
    const BarMetrics m = barMetricsNow();
#ifdef __EMSCRIPTEN__
    const bool fullscreenButton = true;
#else
    const bool fullscreenButton = false;
#endif
    const auto scaled = [](Color c0, float k) {
      c0.a = static_cast<std::uint8_t>(std::min(255.f, std::round(c0.a * k)));
      return c0;
    };
    const auto disc = [&c](float x0, float y0, float r) {
      c.beginPath();
      c.arc(x0, y0, r, 0, 6.2831853f);
      c.fill();
    };
    // Gnome draws heavier glyphs than the rest.
    const float line = std::max(1.f, std::round((look == TitleBarLook::Gnome ? 1.5f : 1.f) * s));
    c.setLineWidth(line);
    c.setLineCap("butt");
    c.setLineJoin("miter");
    for (int i = 0; i < count; ++i) {
      const BarButton b = buttons[i].first;
      const float x = buttons[i].second * s;
      const bool hot = b == lit;
      const bool down = hot && barPressed == b;
      // Glyphs on the pixel grid: a 1-pixel line is sharp only on a half pixel.
      const float half = std::fmod(line, 2.f) != 0 ? 0.5f : 0.f;
      const float cx = std::round(x + bw / 2) + half, cy = std::round(h / 2) + half;

      if (look == TitleBarLook::Windows1) {
        // A black rule, then a white box; pressed, the box goes black and its
        // glyph white. Glyphs are blocks on the pixel grid.
        const float x0 = std::round(x), x1 = std::round(x + bw);
        const float bx = x0 + u, by = u, bwid = x1 - bx, bh = h - 2 * u;
        c.setFillStyle(Color{0, 0, 0});
        c.fillRect(x0, 0, u, h);
        c.setFillStyle(down ? Color{0, 0, 0} : Color{255, 255, 255});
        c.fillRect(bx, by, bwid, bh);
        c.setFillStyle(down ? Color{255, 255, 255} : Color{0, 0, 0});
        // The glyph's 13 x 14 cell, centred in the box.
        const float gx = bx + std::floor((bwid - 13 * u) / 2), gy = by + std::floor((bh - 14 * u) / 2);
        const auto block = [&](float cx0, float cy0, float cw, float ch) {
          c.fillRect(gx + cx0 * u, gy + cy0 * u, cw * u, ch * u);
        };
        switch (b) {
          case BarButton::Minimize:
            block(3, 9, 7, 2);
            break;
          case BarButton::Maximize:
            // The zoom box: a bar and a stem, as the original has it.
            block(1, 6, 9, 2);
            block(7, 8, 3, 6);
            break;
          case BarButton::Close:
            for (int k = 0; k < 7; ++k) {
              block(3 + k, 4 + k, 1, 1); block(4 + k, 4 + k, 1, 1);
              block(9 - k, 4 + k, 1, 1); block(10 - k, 4 + k, 1, 1);
            }
            break;
          case BarButton::None: break;
        }
        continue;
      }

      if (look == TitleBarLook::MacOS) {
        // The lights: coloured while the window is active or the pointer is
        // over any of them, grey otherwise; glyphs only under the pointer.
        static const Color fills[3] = {{254, 188, 46}, {40, 200, 64}, {255, 95, 87}};
        static const Color marks[3] = {{153, 87, 0}, {0, 101, 0}, {77, 0, 2}};
        const bool groupHot = lit != BarButton::None;
        const int k = static_cast<int>(b);
        const bool dark = barStyle.background.r + barStyle.background.g + barStyle.background.b < 384;
        Color fill = active || groupHot ? fills[k] : (dark ? Color{86, 86, 86} : Color{208, 208, 208});
        if (down) fill = Color(fill.r * 3 / 4, fill.g * 3 / 4, fill.b * 3 / 4);
        const float r = m.size * s / 2;
        c.setFillStyle(fill);
        disc(cx, cy, r);
        if (!dark) {
          c.setStrokeStyle(Color{0, 0, 0, 28});
          c.beginPath();
          c.arc(cx, cy, r - 0.5f * line, 0, 6.2831853f);
          c.stroke();
        }
        if (!groupHot) continue;
        c.setStrokeStyle(marks[k]);
        c.setFillStyle(marks[k]);
        const float g = r * 0.5f;
        c.beginPath();
        switch (b) {
          case BarButton::Minimize:
            c.moveTo(cx - g * 1.1f, cy); c.lineTo(cx + g * 1.1f, cy);
            c.stroke();
            break;
          case BarButton::Maximize:
            // Two corner triangles, pointing out.
            c.moveTo(cx - g, cy - g); c.lineTo(cx + g * 0.2f, cy - g); c.lineTo(cx - g, cy + g * 0.2f);
            c.closePath();
            c.moveTo(cx + g, cy + g); c.lineTo(cx - g * 0.2f, cy + g); c.lineTo(cx + g, cy - g * 0.2f);
            c.closePath();
            c.fill();
            break;
          case BarButton::Close:
            c.moveTo(cx - g * 0.8f, cy - g * 0.8f); c.lineTo(cx + g * 0.8f, cy + g * 0.8f);
            c.moveTo(cx + g * 0.8f, cy - g * 0.8f); c.lineTo(cx - g * 0.8f, cy + g * 0.8f);
            c.stroke();
            break;
          case BarButton::None: break;
        }
        continue;
      }

      const Color hover = b == BarButton::Close ? barStyle.closeHover : barStyle.buttonHover;
      Color glyph = barStyle.text;
      if (!m.round) {
        // Windows: the slot lights.
        if (hot) {
          c.setFillStyle(down && b != BarButton::Close ? scaled(hover, 1.6f) : hover);
          c.fillRect(x, 0, bw, h);
          if (b == BarButton::Close) glyph = Color{255, 255, 255};
        }
      } else {
        // Gnome's buttons are always there, faint; Kde's appear under the pointer.
        Color fill{0, 0, 0, 0};
        if (look == TitleBarLook::Gnome) fill = scaled(hover, hot ? (down ? 2.f : 1.f) : 2.f / 3.f);
        else if (hot) fill = down ? scaled(hover, 1.5f) : hover;
        if (fill.a != 0) {
          c.setFillStyle(fill);
          disc(cx, cy, m.size * s / 2);
        }
        if (look == TitleBarLook::Kde && hot && b == BarButton::Close) glyph = Color{255, 255, 255};
      }
      if (!active && !hot) glyph = scaled(glyph, 0.55f);
      c.setStrokeStyle(glyph);

      const float g = std::round((look == TitleBarLook::Gnome || look == TitleBarLook::Kde ? 4.f : 5.f) * s);
      c.beginPath();
      if (b == BarButton::Maximize && fullscreenButton) {
        // The page's one button takes it fullscreen: four corners.
        const float k = std::round(g * 0.6f);
        c.moveTo(cx - g, cy - g + k); c.lineTo(cx - g, cy - g); c.lineTo(cx - g + k, cy - g);
        c.moveTo(cx + g - k, cy - g); c.lineTo(cx + g, cy - g); c.lineTo(cx + g, cy - g + k);
        c.moveTo(cx + g, cy + g - k); c.lineTo(cx + g, cy + g); c.lineTo(cx + g - k, cy + g);
        c.moveTo(cx - g + k, cy + g); c.lineTo(cx - g, cy + g); c.lineTo(cx - g, cy + g - k);
        c.stroke();
        continue;
      }
      const bool restore = b == BarButton::Maximize && liveMaximized();
      if (look == TitleBarLook::Kde) {
        // Breeze: chevrons down and up, a diamond to restore.
        const float v = std::round(2 * s);
        switch (b) {
          case BarButton::Minimize:
            c.moveTo(cx - g, cy - v); c.lineTo(cx, cy + v); c.lineTo(cx + g, cy - v);
            break;
          case BarButton::Maximize:
            if (restore) {
              c.moveTo(cx, cy - g); c.lineTo(cx + g, cy); c.lineTo(cx, cy + g); c.lineTo(cx - g, cy);
              c.closePath();
            } else {
              c.moveTo(cx - g, cy + v); c.lineTo(cx, cy - v); c.lineTo(cx + g, cy + v);
            }
            break;
          case BarButton::Close: {
            const float e = std::round(3.5f * s);
            c.moveTo(cx - e, cy - e); c.lineTo(cx + e, cy + e);
            c.moveTo(cx + e, cy - e); c.lineTo(cx - e, cy + e);
            break;
          }
          case BarButton::None: break;
        }
        c.stroke();
        continue;
      }
      // Windows and Gnome: a bar, a box (or two), a cross.
      const float corner = look == TitleBarLook::Windows11 ? std::round(1.5f * s) : 0.f;
      switch (b) {
        case BarButton::Minimize: {
          // Gnome's sits low, where the window goes.
          const float y = look == TitleBarLook::Gnome ? cy + std::round(3 * s) : cy;
          c.moveTo(cx - g, y); c.lineTo(cx + g, y);
          break;
        }
        case BarButton::Maximize:
          if (restore) {
            // A box with another behind it.
            const float d = std::round(2 * s);
            if (corner > 0) {
              c.roundRect(cx - g, cy - g + d, 2 * g - d, 2 * g - d, corner);
              c.moveTo(cx - g + d, cy - g + d);
              c.arcTo(cx - g + d, cy - g, cx + g, cy - g, corner);
              c.arcTo(cx + g, cy - g, cx + g, cy + g - d, corner);
              c.lineTo(cx + g, cy + g - d);
            } else {
              c.rect(cx - g, cy - g + d, 2 * g - d, 2 * g - d);
              c.moveTo(cx - g + d, cy - g + d); c.lineTo(cx - g + d, cy - g);
              c.lineTo(cx + g, cy - g); c.lineTo(cx + g, cy + g - d); c.lineTo(cx + g - d, cy + g - d);
            }
          } else if (corner > 0) {
            c.roundRect(cx - g, cy - g, 2 * g, 2 * g, corner);
          } else {
            c.rect(cx - g, cy - g, 2 * g, 2 * g);
          }
          break;
        case BarButton::Close:
          c.moveTo(cx - g, cy - g); c.lineTo(cx + g, cy + g);
          c.moveTo(cx + g, cy - g); c.lineTo(cx - g, cy + g);
          break;
        case BarButton::None: break;
      }
      c.stroke();
    }

    // The title, with the icon before it, between the buttons and the far
    // edge, cut with an ellipsis when it does not fit.
    const bool win1 = look == TitleBarLook::Windows1;
    const float pad = (win1 ? 2 * u : 10 * s);
    const float used = barButtonsExtent(count) * s;
    float left = (barStyle.buttonsOnLeft ? used : 0.f) + pad;
    float right = (barStyle.buttonsOnLeft ? w : w - used) - pad;
    if (!barStyle.showTitle) { c.restore(); return; }
    if (win1) {
      // The system box, where later versions put the icon: white, three
      // bars, a black rule after it. It opens no menu here.
      const float side = barStyle.buttonsOnLeft ? w - std::round(h - 2 * u) : 0.f;
      const float bwid = std::round(h - 3 * u);
      const float bx = barStyle.buttonsOnLeft ? side + u : 0.f;
      c.setFillStyle(Color{0, 0, 0});
      c.fillRect(barStyle.buttonsOnLeft ? side : bwid, 0, u, h);
      c.setFillStyle(Color{255, 255, 255});
      c.fillRect(bx, u, bwid, h - 2 * u);
      c.setFillStyle(Color{0, 0, 0});
      const float gx = bx + std::floor((bwid - 9 * u) / 2);
      const float gy = u + std::floor((h - 2 * u - 10 * u) / 2);
      for (int k = 0; k < 3; ++k) c.fillRect(gx, gy + (2 + 4 * k) * u, 9 * u, 2 * u);
      if (barStyle.buttonsOnLeft) right = side - pad;
      else left = bwid + u + pad;
    }
    const bool icon = !iconRgba.empty() && !win1;
    const float iconSize = std::round(std::min(16 * s, h - 4 * s));
    const float iconGap = icon ? iconSize + 6 * s : 0.f;
    c.setFont(std::to_string(barStyle.fontWeight) + " " + std::to_string(barStyle.fontSize * s) + "px " +
              barStyle.fontFamily);
    c.setTextAlign("left");
    c.setTextBaseline("middle");
    std::string text = title;
    const float room = right - left - iconGap;
    if (room > 0 && !text.empty() && c.measureText(text) > room) {
      const std::string ellipsis = "\xE2\x80\xA6";
      while (!text.empty() && c.measureText(text + ellipsis) > room) {
        std::size_t at = text.size() - 1;
        while (at > 0 && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80) --at;
        text.erase(at);
      }
      text += ellipsis;
    }
    if (room <= 0) text.clear();
    const float whole = iconGap + (text.empty() ? 0.f : c.measureText(text));
    float x = left;
    if (barStyle.centerTitle) x = std::max(left, std::min((w - whole) / 2, right - whole));
    if (icon && right - left >= iconSize) {
      c.setImageSmoothingEnabled(true);
      c.drawImage(iconRgba.data(), iconWidth, iconHeight, std::round(x), std::round((h - iconSize) / 2),
                  iconSize, iconSize);
    }
    if (!text.empty() && win1) {
      // White on a black slab the bar's inner height, a little wider than
      // the text; black on the white of a background window.
      const float tw = c.measureText(text);
      const float sx = std::round(x - 2 * u), sw = std::round(tw + 4 * u);
      if (active) {
        c.setFillStyle(Color{0, 0, 0});
        c.fillRect(sx, u, sw, h - 2 * u);
      }
      c.setFillStyle(active ? barStyle.text : Color{0, 0, 0});
      c.fillText(text, x, h / 2);
    } else if (!text.empty()) {
      c.setFillStyle(active ? barStyle.text : scaled(barStyle.text, 0.55f));
      c.fillText(text, x + iconGap, h / 2);
    }
    c.restore();
  }

#ifndef __EMSCRIPTEN__
  // SDL's hit test for a borderless window: the bar's empty part moves the
  // window and its edges resize it, both handled by the OS so the drag is as
  // smooth as a native frame's.
  static SDL_HitTestResult hitTest(SDL_Window* win, const SDL_Point* p, void* data) {
    const Impl* impl = static_cast<const Impl*>(data);
    const Uint32 f = SDL_GetWindowFlags(win);
    if (!(f & SDL_WINDOW_BORDERLESS) || (f & SDL_WINDOW_FULLSCREEN)) return SDL_HITTEST_NORMAL;
    int w = 0, h = 0;
    SDL_GetWindowSize(win, &w, &h);
    if ((f & SDL_WINDOW_RESIZABLE) && !(f & SDL_WINDOW_MAXIMIZED)) {
      constexpr int grip = 6;
      const bool l = p->x < grip, r = p->x >= w - grip, t = p->y < grip, b = p->y >= h - grip;
      if (t && l) return SDL_HITTEST_RESIZE_TOPLEFT;
      if (t && r) return SDL_HITTEST_RESIZE_TOPRIGHT;
      if (b && l) return SDL_HITTEST_RESIZE_BOTTOMLEFT;
      if (b && r) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
      if (t) return SDL_HITTEST_RESIZE_TOP;
      if (b) return SDL_HITTEST_RESIZE_BOTTOM;
      if (l) return SDL_HITTEST_RESIZE_LEFT;
      if (r) return SDL_HITTEST_RESIZE_RIGHT;
    }
    if (impl->titleBar == TitleBar::Custom && impl->onBarDragArea(p->x, p->y)) {
      return SDL_HITTEST_DRAGGABLE;
    }
    return SDL_HITTEST_NORMAL;
  }

  // Pushes `flags` and the title bar to the window. `was` is what the window
  // had, so only what changed is toggled: maximizing a window that already is
  // would otherwise restore and re-maximize it.
  void applyFlags(WindowFlags was) {
    if (!window) return;
    SDL_SetWindowResizable(window, has(WindowFlags::Resizable) ? SDL_TRUE : SDL_FALSE);
    SDL_SetWindowBordered(window, borderless() ? SDL_FALSE : SDL_TRUE);
#if SDL_VERSION_ATLEAST(2, 0, 16)
    SDL_SetWindowAlwaysOnTop(window, has(WindowFlags::AlwaysOnTop) ? SDL_TRUE : SDL_FALSE);
#endif
    SDL_SetWindowHitTest(window, borderless() ? &Impl::hitTest : nullptr, this);
    if (hidden) return;
    const auto changed = [&](WindowFlags flag) { return hasFlag(was, flag) != has(flag); };
    if (changed(WindowFlags::Fullscreen)) {
      SDL_SetWindowFullscreen(window, has(WindowFlags::Fullscreen) ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }
    if (changed(WindowFlags::Minimized)) {
      if (has(WindowFlags::Minimized)) SDL_MinimizeWindow(window);
      else SDL_RestoreWindow(window);
    }
    if (changed(WindowFlags::Maximized) || (changed(WindowFlags::Minimized) && has(WindowFlags::Maximized))) {
      if (has(WindowFlags::Maximized)) SDL_MaximizeWindow(window);
      else if (!has(WindowFlags::Minimized)) SDL_RestoreWindow(window);
    }
  }

  void applyIcon() {
    if (!window || iconRgba.empty()) return;
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(
        iconRgba.data(), iconWidth, iconHeight, 32, iconWidth * 4, SDL_PIXELFORMAT_RGBA32);
    if (!surface) return;
    SDL_SetWindowIcon(window, surface);
    SDL_FreeSurface(surface);
  }

  // A press on the bar's empty part, seen as SDL's report that the platform
  // took one (SDL_WINDOWEVENT_HIT_TEST): two within the double-click time
  // maximize. Windows maximizes on its own and is left to it.
  void barHitTestEvent() {
#if !defined(_WIN32)
    int gx = 0, gy = 0, wx = 0, wy = 0;
    const bool down = (SDL_GetGlobalMouseState(&gx, &gy) & SDL_BUTTON_LMASK) != 0;
    const bool pressed = down && !barButtonWasDown;
    barButtonWasDown = down;
    if (!pressed || titleBar != TitleBar::Custom) return;
    SDL_GetWindowPosition(window, &wx, &wy);
    const int x = gx - wx, y = gy - wy;
    if (!onBarDragArea(x, y)) return;
    const double now = nowSeconds();
    if (barLastPress >= 0 && now - barLastPress < 0.5 && std::abs(x - barLastX) <= 4 && std::abs(y - barLastY) <= 4) {
      barLastPress = -1;
      toggleMaximize();
      return;
    }
    barLastPress = now;
    barLastX = x;
    barLastY = y;
#endif
  }
#endif

  std::array<bool, kKeyCount> down{}, pressed{}, released{}, typedKeys{};
  std::array<bool, kButtonCount> mouseHeld{}, mouseDownEdge{}, mouseUpEdge{};
  float mouseX = 0, mouseY = 0, wheel = 0;
  std::string typed;
  int typedErase = 0;
  bool shift = false, ctrl = false, alt = false;

  // -- touch ----------------------------------------------------------------
  // Contacts arrive from a DOM callback or the SDL queue, are parked here, and
  // are turned into this frame's stream -- and into the mirrored mouse -- by
  // drainTouches() at the top of the frame that will read them. The two-stage
  // shape is the browser's requirement (see Impl::takePendingEvents) and the
  // native path uses it too so the mirror rule below exists exactly once.
  std::vector<TouchEvent> pendingTouches, touchEvents;
  std::vector<TouchPoint> touches;
  std::vector<std::int64_t> claimed;
  std::int64_t mirrored = 0;
  bool mirroring = false;
  bool touchSeen = false;
  /// Whether a finger has put the mirrored pointer over the window. A touch
  /// device fires no mouseenter and has no OS pointer to ask about, so without
  /// this every "is the pointer even in the window" test -- which is what the
  /// title screen gates its buttons on -- answers no, forever.
  bool touchInside = false;
  /// Whether a finger, rather than a mouse, last put the pointer where it is.
  bool pointerIsTouch = false;
  Window::TouchClaimHandler touchClaim;
  std::vector<WindowRect> keyboardRegions;
  /// See Window::setClaimedShortcuts.
  std::vector<Key> claimedShortcuts;
  /// What the mirrored finger is doing when it may be scrolling a list, and
  /// what that does to the left button. See touch_gesture.h.
  TouchScrollGesture gesture;

  void recordTouch(TouchPhase phase, std::int64_t id, float x, float y) {
    touchSeen = true;
    pendingTouches.push_back(TouchEvent{phase, TouchPoint{id, x, y}});
  }

  /// Whether a point is on one of the text fields the client last painted. See
  /// the note on Window::setSoftKeyboardRegions for why the window is the one
  /// holding this list at all. Always false natively, where nothing publishes
  /// any.
  bool onKeyboardField(float x, float y) const {
    for (const WindowRect& region : keyboardRegions) {
      if (x >= region.x && x <= region.x + region.w && y >= region.y &&
          y <= region.y + region.h) {
        return true;
      }
    }
    return false;
  }

  void applyMouse(const TouchScrollGesture::Mouse& out) {
    const auto left = static_cast<std::size_t>(MouseButton::Left);
    if (out.moved) {
      mouseX = out.x;
      mouseY = out.y;
      touchInside = true;
      pointerIsTouch = true;
    }
    if (out.press) {
      mouseHeld[left] = true;
      mouseDownEdge[left] = true;
    }
    if (out.release) {
      mouseHeld[left] = false;
      mouseUpEdge[left] = true;
    }
  }

  /// Moves the parked contacts into this frame's stream, keeps the live set,
  /// and mirrors the one unclaimed contact onto the left mouse button.
  void drainTouches(double now) {
    gesture.setUnitsPerPoint(fit > 0 ? 1.0 / fit : 1.0);
    // Before the contacts: a press held long enough, a fling still coasting
    // and a pointer move an earlier press deferred all belong to this frame
    // whether or not a finger moved in it.
    applyMouse(gesture.beginFrame(now));
    touchEvents.swap(pendingTouches);
    pendingTouches.clear();
    for (const TouchEvent& event : touchEvents) {
      const TouchPoint& point = event.point;
      switch (event.phase) {
        case TouchPhase::Began: {
          touches.push_back(point);
          // Asked once, on the way in: a control that wants this contact says
          // so now, and never sees the mouse move under it afterwards.
          if (touchClaim && touchClaim(point)) {
            claimed.push_back(point.id);
            break;
          }
          // A second unclaimed finger does NOT take the pointer from the first.
          // Two mirrored contacts would be one mouse teleporting between them,
          // which is worse than ignoring the second.
          if (mirroring) break;
          mirroring = true;
          mirrored = point.id;
          touchInside = true;
          // A text field's tap is never held: it is the one gesture the page
          // is left to finish (see onTouch), and the field has to see its
          // press on the frame the keyboard is asked for.
          applyMouse(gesture.began(point, now, onKeyboardField(point.x, point.y)));
          break;
        }
        case TouchPhase::Moved: {
          for (TouchPoint& live : touches) {
            if (live.id == point.id) { live.x = point.x; live.y = point.y; }
          }
          if (mirroring && point.id == mirrored) applyMouse(gesture.moved(point, now));
          break;
        }
        case TouchPhase::Ended: {
          touches.erase(std::remove_if(touches.begin(), touches.end(),
                                       [&](const TouchPoint& live) {
                                         return live.id == point.id;
                                       }),
                        touches.end());
          claimed.erase(std::remove(claimed.begin(), claimed.end(), point.id), claimed.end());
          if (mirroring && point.id == mirrored) {
            mirroring = false;
            applyMouse(gesture.ended(point, now));
          }
          break;
        }
      }
    }
  }

  double nowSeconds() const {
#ifdef __EMSCRIPTEN__
    return emscripten_get_now() / 1000.0;
#else
    return static_cast<double>(SDL_GetPerformanceCounter()) / SDL_GetPerformanceFrequency();
#endif
  }
#ifdef __EMSCRIPTEN__
  bool pointerInside = false;
#endif

#ifndef __EMSCRIPTEN__
  // Built on first use and kept: SDL_CreateSystemCursor allocates, and a
  // window that asks for a shape asks for it every frame.
  std::array<SDL_Cursor*, kCursorCount> cursors{};
#endif
  CursorShape cursorRequested = CursorShape::Arrow;
  // Count means "nothing has been pushed to the OS yet".
  CursorShape cursorApplied = CursorShape::Count;

#ifdef __EMSCRIPTEN__
  void applyCursor() {
    if (cursorRequested == cursorApplied) return;
    const char* shape = "default";
    if (cursorRequested == CursorShape::Hand) shape = "pointer";
    else if (cursorRequested == CursorShape::Text) shape = "text";
    web_set_cursor(elementId.c_str(), shape);
    cursorApplied = cursorRequested;
  }
#else
  void applyCursor() {
    if (cursorRequested == cursorApplied) return;
    const auto slot = static_cast<std::size_t>(cursorRequested);
    if (slot >= kCursorCount) return;
    if (!cursors[slot]) {
      SDL_SystemCursor system = SDL_SYSTEM_CURSOR_ARROW;
      if (cursorRequested == CursorShape::Hand) system = SDL_SYSTEM_CURSOR_HAND;
      else if (cursorRequested == CursorShape::Text) system = SDL_SYSTEM_CURSOR_IBEAM;
      cursors[slot] = SDL_CreateSystemCursor(system);
      // A shape the platform will not make is not retried every frame; the
      // pointer keeps whatever it already had.
      if (!cursors[slot]) { cursorApplied = cursorRequested; return; }
    }
    SDL_SetCursor(cursors[slot]);
    cursorApplied = cursorRequested;
  }
#endif

  // The half of the geometry that is the same in a window and in a page:
  // point size, device pixel ratio and backing-store size in, design-space
  // viewport out. Both backends fill the inputs their own way and then call
  // this, so the rule below is stated once.
  void recomputeScales() {
    // The fit is measured in POINTS, not pixels: it decides how big the design
    // space looks to a person, and a Retina display does not make a window
    // physically smaller. Measuring it in pixels would halve the design space
    // on exactly the displays this exists to fix.
    //
    // MAX, not min. Both cover the window; the difference is what a window
    // that is not the design aspect ratio does with the leftover.
    //
    //   min covers by revealing extra on the long axis, and pays for it by
    //       letting the SHORT axis set the scale. A window dragged narrow
    //       then shrinks everything -- 400x1000 points comes out at 0.21x
    //       with 1920x4800 units of world on screen. That is a zoom control
    //       made out of the window's edge, and it hands whoever finds it a
    //       view four times the size of everyone else's.
    //   max covers by cropping the short axis, and lets the LONG axis set the
    //       scale. The viewport is then never larger than the design size on
    //       either axis -- exactly it at the design ratio, less on the odd
    //       one -- so no window shape reveals more world than any other, and
    //       none of them makes anything smaller.
    //
    // The cost is that a very lopsided window has very little room: at
    // 3000x300 the viewport is 1920x192 and the HUD is squeezed. That is the
    // right way to lose. Shrinking the world to make room would be the zoom
    // this exists to refuse.
    if (designWidth > 0 && designHeight > 0) {
      fit = std::max(pointWidth / designWidth, pointHeight / designHeight);
      if (!(fit > 0)) fit = 1.0;
    } else {
      fit = 1.0;
    }
    uiScale = fit * devicePixelRatio * renderScale;
    if (!(uiScale > 0)) uiScale = 1.0;

    // Ceiled so a full-screen fill written as fillRect(0, 0, width(), height())
    // reaches the last pixel, and nudged first because it otherwise does not:
    // a window at exactly the design aspect ratio divides out to
    // 1920.0000000000002, and a bare ceil turns that into a 1921-unit viewport
    // that flickers back to 1920 at the next size. The nudge is thirteen
    // orders of magnitude below the coverage it gives up.
    constexpr double kSnap = 1e-6;
    viewWidth = std::max(1, static_cast<int>(std::ceil(pixelWidth / uiScale - kSnap)));
    viewHeight = std::max(1, static_cast<int>(std::ceil(pixelHeight / uiScale - kSnap)));
    canvas->setLogicalSize(viewWidth, viewHeight);
  }

#ifdef __EMSCRIPTEN__
  // The page's answer to the same question. CSS pixels are the points, the
  // browser owns the device pixel ratio, and the canvas element's backing
  // store is ours to set -- which is what constructing a Canvas on it does.
  //
  // Called every pump for the reason the native one is: a resize, a browser
  // zoom and a drag onto a second display all change these numbers, and only
  // some of them fire an event.
  void refreshGeometry() {
    const double cssWidth = web_css_width(elementId.c_str());
    const double cssHeight = web_css_height(elementId.c_str());
    if (!(cssWidth > 0) || !(cssHeight > 0)) return;

    pointWidth = cssWidth;
    pointHeight = cssHeight;
    devicePixelRatio = emscripten_get_device_pixel_ratio();
    if (!(devicePixelRatio > 0)) devicePixelRatio = 1.0;

    const int wantPixelW =
        std::max(1, static_cast<int>(std::lround(cssWidth * devicePixelRatio * renderScale)));
    const int wantPixelH =
        std::max(1, static_cast<int>(std::lround(cssHeight * devicePixelRatio * renderScale)));
#ifdef CPP_CANVAS_SKIA
    // Never swapped: the element holds the WebGL context every surface lives
    // in (canvas_skia.cpp), and a fresh element would orphan all of them. A
    // changed `desynchronized` takes effect on the next page load instead.
    const bool swapElement = false;
#else
    // The other reason for a fresh element: a GPU process lost the context and
    // the browser has not given it back. A browser only tries for so long, and
    // a context whose tries were all spent with the GPU still down would stay
    // lost for good with nothing else to shift it.
    if (web_take_gpu_lost()) gpuSwap = true;
    const bool wantFreshElement = elementDesynchronized != desynchronized || gpuSwap ||
                                  canvasCheckContexts() == CanvasContexts::LostTooLong;
    // A finger still down holds off the swap: its touchmove and touchend go
    // to the element it landed on, and a detached one passes them to nobody.
    const bool swapElement =
        canvas && wantFreshElement && touches.empty() && pendingTouches.empty();
#endif
    if (swapElement) {
      // The old canvas goes first, while its GL context is still the
      // current one its textures are deleted from.
      canvas.reset();
      gpuSwap = false;
      replaceElement();
    }
    if (wantPixelW != pixelWidth || wantPixelH != pixelHeight || !canvas || swapElement) {
      pixelWidth = wantPixelW;
      pixelHeight = wantPixelH;
      // Constructing a Canvas on the element resizes its backing store and
      // takes its 2D context -- a new one only on a fresh element, which is
      // the one time `desynchronized` is read -- so this is the resize, and
      // also why callers must not hold canvas() across pump().
      if (!canvas || swapElement) elementDesynchronized = desynchronized;
      canvas = std::make_unique<Canvas>(pixelWidth, pixelHeight, elementId, desynchronized);
    }

    recomputeScales();
    keyboardOverlap = fit > 0 ? web_keyboard_overlap(elementId.c_str()) / fit : 0.0;
  }

  // Puts a fresh copy of the element in the page, so the next Canvas built on
  // it takes a context with the current options. The element-targeted
  // callbacks come off the old one while it can still be found by id, and go
  // on the copy; the window-targeted ones never moved.
  void replaceElement() {
    const bool rebind = canvasEventsBound;
    if (rebind) bindCanvasEvents(false);
    web_replace_canvas(elementId.c_str());
    if (rebind) bindCanvasEvents(true);
    // The copy carries the style attribute, cursor included, but nothing
    // guarantees that is the shape this frame asks for.
    cursorApplied = CursorShape::Count;
  }

  // The callbacks that listen on the element itself rather than the window.
  // Removal finds its target by selector, which is why replaceElement() takes
  // them off before the swap and not after.
  void bindCanvasEvents(bool on) {
    const char* target = "#canvas";
    void* user = on ? this : nullptr;
    emscripten_set_mousemove_callback(target, user, EM_FALSE, on ? Impl::onMouse : nullptr);
    emscripten_set_mousedown_callback(target, user, EM_FALSE, on ? Impl::onMouse : nullptr);
    emscripten_set_mouseenter_callback(target, user, EM_FALSE,
                                       on ? Impl::onPointerBoundary : nullptr);
    emscripten_set_mouseleave_callback(target, user, EM_FALSE,
                                       on ? Impl::onPointerBoundary : nullptr);
    emscripten_set_wheel_callback(target, user, EM_FALSE, on ? Impl::onWheel : nullptr);
    emscripten_set_touchstart_callback(target, user, EM_FALSE, on ? Impl::onTouch : nullptr);
    emscripten_set_touchmove_callback(target, user, EM_FALSE, on ? Impl::onTouch : nullptr);
    // Not an input path: the only thing this listens for is the moment a
    // browser will let the on-screen keyboard be raised. See Impl::onClick.
    emscripten_set_click_callback(target, user, EM_FALSE, on ? Impl::onClick : nullptr);
    canvasEventsBound = on;
  }

  // DOM event handlers. Static members rather than free functions because
  // Impl is private to Window, and they write straight into the same fields
  // the native pump() fills from the SDL queue.
  static Impl* implOf(void* userData) { return static_cast<Impl*>(userData); }

  // The pointer arrives in CSS pixels relative to the canvas; the caller draws
  // and hit-tests in design units, so the point-to-design fit is all that has to
  // be divided out -- exactly as in the native SDL_MOUSEMOTION case.
  static void recordPointer(Impl* impl, double targetX, double targetY) {
    const float toDesign = impl->fit > 0 ? static_cast<float>(1.0 / impl->fit) : 1.0f;
    impl->mouseX = static_cast<float>(targetX) * toDesign;
    impl->mouseY = static_cast<float>(targetY) * toDesign + impl->lift();
  }

  // The input guard's pointer rule (see input_guard.h): a mouse sample the
  // pointer physics does not believe is moved to a random point on the
  // canvas, in the same CSS pixels the event's own coordinates are in. That
  // sample only; the next is judged on its own.
  PointerPhysics pointerPhysics;

  void randomPoint(double& targetX, double& targetY) const {
    targetX = emscripten_random() * pointWidth;
    targetY = emscripten_random() * pointHeight;
  }

  void judgePointer(PointerSample::Kind kind, const EmscriptenMouseEvent* event,
                    double& targetX, double& targetY) {
    if (!inputGuard) return;
    PointerSample sample;
    sample.kind = kind;
    sample.millis = event->timestamp;
    sample.x = targetX;
    sample.y = targetY;
    sample.sinceFrameMillis = emscripten_get_now() - lastFrameMillis;
    sample.scripted = !eventTrusted;
    pointerPhysics.setBounds(pointWidth, pointHeight);
    if (!pointerPhysics.judge(sample)) randomPoint(targetX, targetY);
  }

  // Touch has no physics to judge -- a finger lands wherever it lands -- so
  // only the browser's word is taken: a contact a script made is moved.
  void disguiseIfScripted(double& targetX, double& targetY) const {
    if (!inputGuard || eventTrusted) return;
    randomPoint(targetX, targetY);
  }

  // The input guard's key rule. Set on a keydown it dropped, so the keyup
  // that ends that key is dropped with it rather than releasing a key no
  // frame ever saw go down.
  KeyRateLimit keyRate;
  std::array<bool, kKeyCount> droppedKeys{};

  static void recordModifiers(Impl* impl, bool shift, bool ctrl, bool alt, bool meta) {
    impl->shift = shift;
    // Meta counts as ctrl, so a Mac's Cmd shortcuts reach code written for Ctrl
    // -- which is what SDL's KMOD_GUI does natively.
    impl->ctrl = ctrl || meta;
    impl->alt = alt;
  }

  static EM_BOOL onMouse(int type, const EmscriptenMouseEvent* event, void* userData) {
    Impl* impl = implOf(userData);
    // The page's own mousedown/mouseup echo of a touch that was deliberately
    // left unconsumed (see onTouch). That contact was already mirrored onto
    // this same button as it happened; letting the echo through would press
    // whatever it landed on a second time.
    if (emscripten_get_now() < impl->ghostUntilMillis) return EM_TRUE;
    double targetX = event->targetX, targetY = event->targetY;
    impl->judgePointer(type == EMSCRIPTEN_EVENT_MOUSEMOVE   ? PointerSample::Kind::Move
                       : type == EMSCRIPTEN_EVENT_MOUSEDOWN ? PointerSample::Kind::Press
                                                            : PointerSample::Kind::Release,
                       event, targetX, targetY);
    recordPointer(impl, targetX, targetY);
    impl->pointerIsTouch = false;
    recordModifiers(impl, event->shiftKey, event->ctrlKey, event->altKey, event->metaKey);
    if (type == EMSCRIPTEN_EVENT_MOUSEMOVE || type == EMSCRIPTEN_EVENT_MOUSEDOWN) {
      // A pointer event targeted at the canvas is also authoritative when the
      // pointer was already there as callbacks were installed and no enter
      // event was delivered afterwards.
      impl->pointerInside = true;
    }
    if (type == EMSCRIPTEN_EVENT_MOUSEMOVE) return EM_TRUE;

    std::size_t index = kButtonCount;
    if (event->button == 0) index = static_cast<std::size_t>(MouseButton::Left);
    else if (event->button == 1) index = static_cast<std::size_t>(MouseButton::Middle);
    else if (event->button == 2) index = static_cast<std::size_t>(MouseButton::Right);
    if (index < kButtonCount) {
      const bool downNow = type == EMSCRIPTEN_EVENT_MOUSEDOWN;
      impl->mouseHeld[index] = downNow;
      (downNow ? impl->pendingDownEdge : impl->pendingUpEdge)[index] = true;
    }
    return EM_TRUE;
  }

  static EM_BOOL onPointerBoundary(int type, const EmscriptenMouseEvent* event,
                                   void* userData) {
    Impl* impl = implOf(userData);
    double targetX = event->targetX, targetY = event->targetY;
    impl->judgePointer(type == EMSCRIPTEN_EVENT_MOUSEENTER ? PointerSample::Kind::Enter
                                                          : PointerSample::Kind::Leave,
                       event, targetX, targetY);
    recordPointer(impl, targetX, targetY);
    impl->pointerInside = type == EMSCRIPTEN_EVENT_MOUSEENTER;
    if (impl->pointerInside) return EM_TRUE;

    // Match the page client's mouseleave rule: a drag that leaves the canvas
    // releases its latched buttons instead of leaving gameplay stuck down.
    for (std::size_t i = 0; i < kButtonCount; ++i) {
      if (impl->mouseHeld[i]) {
        impl->mouseHeld[i] = false;
        impl->pendingUpEdge[i] = true;
      }
    }
    return EM_TRUE;
  }

  static EM_BOOL onTouch(int type, const EmscriptenTouchEvent* event, void* userData) {
    Impl* impl = implOf(userData);
    const float toDesign = impl->fit > 0 ? static_cast<float>(1.0 / impl->fit) : 1.0f;
    TouchPhase phase = TouchPhase::Began;
    if (type == EMSCRIPTEN_EVENT_TOUCHMOVE) phase = TouchPhase::Moved;
    else if (type != EMSCRIPTEN_EVENT_TOUCHSTART) phase = TouchPhase::Ended;

    bool leaveToThePage = false;
    for (int i = 0; i < event->numTouches; ++i) {
      const EmscriptenTouchPoint& point = event->touches[i];
      // Only the contacts this event is ABOUT. A DOM touch event carries every
      // finger on the screen, changed or not, and treating them all as moves
      // would replay a stationary finger's position on every frame.
      if (!point.isChanged) continue;
      double targetX = point.targetX, targetY = point.targetY;
      impl->disguiseIfScripted(targetX, targetY);
      const float x = static_cast<float>(targetX) * toDesign;
      const float y = static_cast<float>(targetY) * toDesign + impl->lift();
      if (phase == TouchPhase::Began) {
        // A tap on a field is the one gesture this window does NOT consume.
        // Every browser refuses to raise its keyboard for a focus() made
        // during a touch it has been told to ignore, and a consumed touch
        // produces no click either -- so consuming it would leave no moment
        // at all where the keyboard could be asked for. See onClick.
        if (impl->onKeyboardField(x, y)) {
          impl->passthrough = point.identifier;
          impl->passthroughLive = true;
        } else {
          // Anywhere else takes the keyboard away, and needs no gesture to
          // do it.
          impl->lowerKeyboard();
        }
      }
      if (impl->passthroughLive && point.identifier == impl->passthrough) {
        leaveToThePage = true;
        if (phase == TouchPhase::Ended) {
          impl->passthroughLive = false;
          // The page is about to replay this gesture as mousedown, mouseup
          // and click. The first two are already in this frame's stream from
          // the mirror, so they are dropped -- see onMouse.
          impl->ghostUntilMillis = emscripten_get_now() + kGhostWindowMillis;
        }
      }
      impl->recordTouch(phase, point.identifier, x, y);
    }
    // A finger on the canvas is the game's, whole: consumed so the page does
    // not scroll, zoom, select, or -- the one that would double every tap --
    // follow the touch with a synthesised mouse click of its own. The one
    // exception is the tap that is asking for a keyboard, above.
    return leaveToThePage ? EM_FALSE : EM_TRUE;
  }

  /// The keyboard, raised from the one event every mobile browser honours.
  ///
  /// It has to be a real gesture -- a browser will not open its keyboard for a
  /// focus() made from a timer or an animation frame -- and of the events a
  /// gesture produces, `click` is the one that works everywhere. The browser
  /// build focuses its own hidden input from exactly here, which is the
  /// evidence this follows: raising it from `touchstart` instead looks right,
  /// passes a desktop browser's touch emulation, and does nothing at all on a
  /// phone.
  static EM_BOOL onClick(int type, const EmscriptenMouseEvent* event, void* userData) {
    Impl* impl = implOf(userData);
    const float toDesign = impl->fit > 0 ? static_cast<float>(1.0 / impl->fit) : 1.0f;
    // The click follows the mouseup it came from, which the pointer physics
    // has already judged; it is not a sample of its own.
    double targetX = event->targetX, targetY = event->targetY;
    if (impl->inputGuard &&
        (!impl->eventTrusted || !impl->pointerPhysics.lastBelieved())) {
      impl->randomPoint(targetX, targetY);
    }
    const float x = static_cast<float>(targetX) * toDesign;
    const float y = static_cast<float>(targetY) * toDesign + impl->lift();
    if (impl->onKeyboardField(x, y)) {
      web_soft_keyboard(1);
      impl->softKeyboardUp = true;
    }
    return EM_TRUE;
  }

  void lowerKeyboard() {
    if (!softKeyboardUp) return;
    web_soft_keyboard(0);
    softKeyboardUp = false;
  }

  bool softKeyboardUp = false;
  /// The contact whose gesture is being left to the page, so that a click
  /// comes out of it.
  std::int64_t passthrough = 0;
  bool passthroughLive = false;
  /// Until when the page's own mouse events are its replay of a touch this
  /// window already mirrored, rather than a mouse. Long enough to cover the
  /// mousedown/mouseup pair a browser synthesises after a touchend, which is
  /// immediate on a canvas with `touch-action: none` and up to a third of a
  /// second without one.
  static constexpr double kGhostWindowMillis = 700.0;
  double ghostUntilMillis = 0;

  static EM_BOOL onWheel(int type, const EmscriptenWheelEvent* event, void* userData) {
    // Sign flipped and normalised to notches: a browser's deltaY grows
    // downward and is reported in pixels, lines or pages depending on the
    // device, while wheelDelta() is the notches-up SDL reports.
    const double perNotch = event->deltaMode == DOM_DELTA_PIXEL ? 100.0 : 1.0;
    implOf(userData)->pendingWheel += static_cast<float>(-event->deltaY / perNotch);
    return EM_TRUE;
  }

  static EM_BOOL onKey(int type, const EmscriptenKeyboardEvent* event, void* userData) {
    Impl* impl = implOf(userData);
    recordModifiers(impl, event->shiftKey, event->ctrlKey, event->altKey, event->metaKey);

    // What a keyboard with no keys calls a key it is still composing with.
    // It is not one: the text arrives on the on-screen keyboard's element, and
    // cancelling this event would only get in the way of it.
    const bool composing = event->keyCode == 229 || std::strcmp(event->key, "Unidentified") == 0 ||
                           std::strcmp(event->key, "Process") == 0;
    if (composing) return EM_FALSE;

    Key key = fromDomCode(event->code);
    // A phone's keyboard may name the key and leave its physical code empty.
    if (key == Key::Unknown) key = fromDomKey(event->key);
    const std::size_t i = static_cast<std::size_t>(key);
    if (type == EMSCRIPTEN_EVENT_KEYUP) {
      if (i < kKeyCount && impl->droppedKeys[i]) {
        impl->droppedKeys[i] = false;
        return EM_TRUE;
      }
      if (i < kKeyCount) { impl->down[i] = false; impl->pendingReleased[i] = true; }
      return EM_TRUE;
    }

    // The input guard's key rule (see input_guard.h): a key faster than a
    // person types is not pressed, typed or held. Still answered below the
    // way a kept key would be, so the page does not act on it instead -- a
    // dropped Space must not scroll -- and Ctrl/Cmd combinations still reach
    // the browser. A dropped repeat of a key already down leaves it down: its
    // keyup is still to come and still has to release it.
    const bool dropped =
        impl->inputGuard && !impl->keyRate.admit(emscripten_get_now(), event->repeat);
    // A later keydown of the same key that IS kept -- the repeat of one whose
    // first press was dropped -- puts it down after all, and its keyup then
    // has to be heard.
    if (i < kKeyCount) impl->droppedKeys[i] = dropped && !impl->down[i];

    if (!dropped && i < kKeyCount) {
      // `repeat` is the browser auto-repeating a held key: it must feed text
      // fields but must not read as a fresh press to game logic -- except for
      // the two erase keys, which a field has to see repeat on.
      if (!event->repeat) impl->pendingPressed[i] = true;
      else if (key == Key::Backspace || key == Key::Delete) impl->pendingPressed[i] = true;
      impl->pendingTypedKeys[i] = true;
      impl->down[i] = true;
    }

    // KeyboardEvent.key is the character the layout produced when it is one, and
    // a name like "ArrowLeft" when it is not. One code point -- however many
    // UTF-8 bytes that is -- is the test for the difference.
    if (!dropped && !event->ctrlKey && !event->metaKey) {
      const char* text = event->key;
      const std::size_t bytes = std::strlen(text);
      const bool oneCodePoint =
          bytes > 0 && bytes <= 4 &&
          (bytes == 1 ? static_cast<unsigned char>(text[0]) >= 0x20 &&
                            static_cast<unsigned char>(text[0]) != 0x7F
                      : (static_cast<unsigned char>(text[0]) & 0x80) != 0);
      if (oneCodePoint) {
        impl->pendingTyped += text;
        web_soft_keyed(text);
      }
    }

    // Consumed, so the page does not also scroll on Space, tab away, or open a
    // quick-find on '/'. Ctrl and Cmd combinations are left to the browser:
    // reload and the developer tools are not the game's to swallow -- unless
    // the client has claimed that one combination (setClaimedShortcuts).
    if (event->ctrlKey || event->metaKey) {
      const auto& claimed = impl->claimedShortcuts;
      return std::find(claimed.begin(), claimed.end(), key) != claimed.end() ? EM_TRUE : EM_FALSE;
    }
    return (key == Key::F5 || key == Key::F12) ? EM_FALSE : EM_TRUE;
  }

  // The page went away, or the canvas lost the pointer mid-drag. Either way the
  // held state has to be dropped: a button whose release happened somewhere else
  // would otherwise stay down forever.
  // Where the pointer went while the window was not ours nobody can say, so
  // the pointer physics lets its next sample be anywhere -- when the browser
  // says the focus really changed, and not on a script's say-so.
  static EM_BOOL onFocus(int type, const EmscriptenFocusEvent* event, void* userData) {
    Impl* impl = implOf(userData);
    if (impl->eventTrusted) impl->pointerPhysics.noteFocusChange(emscripten_get_now());
    return EM_TRUE;
  }

  static EM_BOOL onBlur(int type, const EmscriptenFocusEvent* event, void* userData) {
    Impl* impl = implOf(userData);
    if (impl->eventTrusted) impl->pointerPhysics.noteFocusChange(emscripten_get_now());
    for (std::size_t i = 0; i < kButtonCount; ++i) {
      if (impl->mouseHeld[i]) { impl->mouseHeld[i] = false; impl->pendingUpEdge[i] = true; }
    }
    for (std::size_t i = 0; i < kKeyCount; ++i) {
      if (impl->down[i]) { impl->down[i] = false; impl->pendingReleased[i] = true; }
    }
    // A press no frame has read yet is the shortcut that took the page away:
    // Ctrl/Cmd+1..9 switching browser tabs, Ctrl/Cmd+T opening one. Its
    // modifier is cleared just below, so left pending it would reach the game
    // as a BARE key on the first frame back -- a "2" that swaps loadout slots,
    // a "T" that empties one -- once for every tab switch.
    impl->pendingPressed.fill(false);
    impl->pendingTypedKeys.fill(false);
    // Their keyups are going to whatever took the focus; left marked, the
    // next real release of each would be swallowed and the key stuck down.
    impl->droppedKeys.fill(false);
    impl->shift = impl->ctrl = impl->alt = false;
    // A contact whose lift happens somewhere the page cannot see is a stick
    // held forever. Dropped whole rather than replayed as an end: whoever owns
    // them reads the live set, and there is nothing left in it.
    impl->touches.clear();
    // And the ones still waiting for a frame. A start parked here would
    // otherwise be drained on the way back as a contact that never ends.
    impl->pendingTouches.clear();
    impl->claimed.clear();
    impl->mirroring = false;
    impl->touchInside = false;
    impl->gesture.cancel();
    return EM_TRUE;
  }
#endif

#ifndef __EMSCRIPTEN__
  // Recomputes every derived size from the window's current point size, the
  // display's scale factor and the render-resolution setting, rebuilding the
  // canvas and the upload texture only when the pixel count actually changed.
  //
  // Called every pump rather than only on a resize event: dragging a window
  // between a Retina and a non-Retina monitor changes the drawable size
  // WITHOUT changing the window's point size, and SDL reports that as neither
  // a RESIZED nor a SIZE_CHANGED event on every platform. Two integer queries
  // a frame is a cheaper way to be right than a table of per-platform events.
  int drawableWidth = 0, drawableHeight = 0;
  // A renderer instead: the GPU path could not take this canvas.
  void dropGpu() {
    if (!gl) return;
    std::fprintf(stderr, "[window] GPU canvas unavailable; drawing in software\n");
    canvas.reset();
    SDL_GL_DeleteContext(gl);
    gl = nullptr;
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    pixelWidth = pixelHeight = 0;
    if (renderer) refreshGeometry();
  }
  void refreshGeometry() {
    if (!window || (!renderer && !gl)) return;

    int points[2] = {0, 0};
    SDL_GetWindowSize(window, &points[0], &points[1]);
    int drawable[2] = {0, 0};
    if (gl) SDL_GL_GetDrawableSize(window, &drawable[0], &drawable[1]);
    else SDL_GetRendererOutputSize(renderer, &drawable[0], &drawable[1]);
    drawableWidth = drawable[0];
    drawableHeight = drawable[1];
    if (points[0] <= 0 || points[1] <= 0 || drawable[0] <= 0 || drawable[1] <= 0) return;

    pointWidth = points[0];
    pointHeight = points[1];
    devicePixelRatio = static_cast<double>(drawable[0]) / points[0];

    const int wantPixelW = std::max(1, static_cast<int>(std::lround(drawable[0] * renderScale)));
    const int wantPixelH = std::max(1, static_cast<int>(std::lround(drawable[1] * renderScale)));
    if (wantPixelW != pixelWidth || wantPixelH != pixelHeight || !canvas) {
      pixelWidth = wantPixelW;
      pixelHeight = wantPixelH;
      // Canvas cannot be resized in place, so the backing surfaces are
      // rebuilt. This is why callers must not hold canvas() across pump().
      canvas.reset();  // its GPU objects go while the context is current
      canvas = std::make_unique<Canvas>(pixelWidth, pixelHeight);
      if (gl && !canvasAttachGpu(*canvas, &SDL_GL_GetProcAddress)) dropGpu();
      if (!gl) {
        rgba.assign(static_cast<std::size_t>(pixelWidth) * pixelHeight * 4, 0);
        if (texture) SDL_DestroyTexture(texture);
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                    SDL_TEXTUREACCESS_STREAMING, pixelWidth, pixelHeight);
      }
    }

    recomputeScales();
  }
#endif

  void clearEdges() {
    pressed.fill(false);
    released.fill(false);
    typedKeys.fill(false);
    mouseDownEdge.fill(false);
    mouseUpEdge.fill(false);
    wheel = 0;
    typed.clear();
    typedErase = 0;
  }
};

Window::Window() : impl_(std::make_unique<Impl>()) {}
Window::~Window() { close(); }

bool Window::open(int width, int height, const std::string& title, std::string& errorOut,
                  bool visible) {
#ifdef __EMSCRIPTEN__
  // width/height are the native window's opening size; in a page the element
  // is already laid out by CSS and its size is the answer. The title belongs
  // to the document, which the shell page owns, and so does whether it shows.
  (void)width; (void)height; (void)visible;
  close();
  // Kept for the custom title bar; the document's own title is left alone
  // until setTitle() is called.
  impl_->title = title;

  impl_->refreshGeometry();
  if (!impl_->canvas) {
    errorOut = "no element with id '" + impl_->elementId + "' to draw into";
    return false;
  }

  // Move, down, wheel, touchstart and touchmove on the element: see
  // Impl::bindCanvasEvents.
  impl_->bindCanvasEvents(true);
  // Release is watched on the WINDOW, not the canvas: a drag that ends off the
  // element would otherwise never report its mouseup and the button would
  // stay held.
  emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, impl_.get(), EM_FALSE, Impl::onMouse);
  // Touch up and cancel on the window too, for the same reason mouseup is: a
  // finger that leaves the element still has to release whatever it was
  // holding.
  emscripten_set_touchend_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, impl_.get(), EM_FALSE,
                                   Impl::onTouch);
  emscripten_set_touchcancel_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, impl_.get(), EM_FALSE,
                                      Impl::onTouch);
  emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, impl_.get(), EM_FALSE, Impl::onKey);
  emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, impl_.get(), EM_FALSE, Impl::onKey);
  emscripten_set_blur_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, impl_.get(), EM_FALSE, Impl::onBlur);
  emscripten_set_focus_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, impl_.get(), EM_FALSE, Impl::onFocus);
  if (!impl_->trustWatched) {
    web_trust_watch(&impl_->eventTrusted);
    impl_->trustWatched = true;
  }
  web_clipboard_init();

  impl_->startMillis = emscripten_get_now();
  impl_->lastFrameMillis = impl_->startMillis;
  open_ = true;
  loaderPaint();
  return true;
#else
  close();
  impl_->hidden = !visible;
  // A hidden window is not enough on its own on macOS: the process would
  // still be made a foreground app, gain a Dock icon and take focus from
  // whatever the person was doing. A background app gets none of that. Read
  // by SDL_Init, so it has to be set first.
  SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, visible ? "0" : "1");
  if (SDL_Init(SDL_INIT_VIDEO) != 0) { errorOut = SDL_GetError(); return false; }

  // SDL turns a finger into a mouse of its own by default. This window mirrors
  // touch onto the mouse itself, and has to -- the browser backend has no SDL
  // to do it -- so the platform's copy is switched off rather than left to
  // double every tap.
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");

  // ALLOW_HIGHDPI is what makes the drawable bigger than the window on a
  // Retina display. Without it the OS hands the renderer a 1x surface and
  // stretches it, so every pixel drawn is a blurry pair of pixels shown. With
  // it the caller has to deal in three sizes -- see the header -- which is
  // what uiScale() and the design space are for.
  impl_->title = title;
  Uint32 windowFlags = (visible ? SDL_WINDOW_SHOWN : SDL_WINDOW_HIDDEN) | SDL_WINDOW_ALLOW_HIGHDPI;
  if (impl_->has(WindowFlags::Resizable)) windowFlags |= SDL_WINDOW_RESIZABLE;
  if (impl_->borderless()) windowFlags |= SDL_WINDOW_BORDERLESS;
  if (impl_->has(WindowFlags::AlwaysOnTop)) windowFlags |= SDL_WINDOW_ALWAYS_ON_TOP;
  // A window nobody sees keeps the size it was asked for, so a run that only
  // renders frames renders the frames it asked for.
  if (visible) {
    if (impl_->has(WindowFlags::Fullscreen)) windowFlags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    if (impl_->has(WindowFlags::Maximized)) windowFlags |= SDL_WINDOW_MAXIMIZED;
    if (impl_->has(WindowFlags::Minimized)) windowFlags |= SDL_WINDOW_MINIMIZED;
  }
  // The GPU first (an OpenGL 3.3 core context the canvas draws with), the
  // renderer if that cannot be had.
  if (impl_->accelerated) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    impl_->window = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                     width, height, windowFlags | SDL_WINDOW_OPENGL);
    if (impl_->window) {
      impl_->gl = SDL_GL_CreateContext(impl_->window);
      if (impl_->gl) {
        SDL_GL_MakeCurrent(impl_->window, impl_->gl);
        SDL_GL_SetSwapInterval(1);
      } else {
        SDL_DestroyWindow(impl_->window);
        impl_->window = nullptr;
      }
    }
  }
  if (!impl_->window)
    impl_->window = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                     width, height, windowFlags);
  if (!impl_->window) { errorOut = SDL_GetError(); SDL_Quit(); return false; }
  impl_->applyIcon();
  if (impl_->borderless()) SDL_SetWindowHitTest(impl_->window, &Impl::hitTest, impl_.get());

  // The canvas is stretched to the drawable whenever renderScale() < 1, and
  // nearest -- SDL's default -- makes that stretch look like a mistake rather
  // than a setting. The browser build's equivalent is `image-rendering: auto`.
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");

  if (!impl_->gl) impl_->renderer = SDL_CreateRenderer(impl_->window, -1,
                                       SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!impl_->gl && !impl_->renderer) {
    // Software is slow but correct; a missing GPU path must not be fatal.
    impl_->renderer = SDL_CreateRenderer(impl_->window, -1, SDL_RENDERER_SOFTWARE);
  }
  if (!impl_->gl && !impl_->renderer) {
    errorOut = SDL_GetError();
    SDL_DestroyWindow(impl_->window); impl_->window = nullptr; SDL_Quit();
    return false;
  }

  // Builds the canvas, the texture and every derived scale from what the OS
  // actually gave us, which on a HiDPI display is not what was asked for.
  impl_->refreshGeometry();
  if (!impl_->canvas || (!impl_->gl && !impl_->texture)) {
    errorOut = SDL_GetError();
    close();
    return false;
  }

  impl_->startCounter = SDL_GetPerformanceCounter();
  impl_->lastFrameCounter = impl_->startCounter;

  SDL_StartTextInput();
  open_ = true;
  loaderPaint();
  return true;
#endif
}

void Window::loaderPaint() {
  impl_->canvas->setFillStyle(Color{16, 16, 16, 255});
  impl_->canvas->fillRect(0, 0, impl_->canvas->width(), impl_->canvas->height()); // always clear canvas when initialized
  impl_->canvas->setFillStyle(Color{0, 0, 255, 255});
  impl_->canvas->fillRect(0, 0, impl_->canvas->width(), 32); // fill the rectangle to clear the canvas
  impl_->canvas->setFillStyle(Color{255, 255, 255, 255});
  impl_->canvas->fillText("Waiting for application...", 10, 10);
  #ifndef __EMSCRIPTEN__
  SDL_PumpEvents();
  #endif
  present();
}

void Window::close() {
#ifdef __EMSCRIPTEN__
  if (open_) {
    impl_->bindCanvasEvents(false);
    emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, nullptr);
    emscripten_set_touchend_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, nullptr);
    emscripten_set_touchcancel_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE,
                                        nullptr);
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, nullptr);
    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, nullptr);
    emscripten_set_blur_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, nullptr);
    emscripten_set_focus_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, nullptr);
  }
  impl_->cursorRequested = CursorShape::Arrow;
  impl_->cursorApplied = CursorShape::Count;
  impl_->pendingTouches.clear();
  impl_->touchEvents.clear();
  impl_->touches.clear();
  impl_->claimed.clear();
  impl_->mirroring = false;
  impl_->touchInside = false;
  impl_->gesture.cancel();
#ifdef __EMSCRIPTEN__
  impl_->pointerInside = false;
#endif
#else
  if (impl_->texture) { SDL_DestroyTexture(impl_->texture); impl_->texture = nullptr; }
  if (impl_->renderer) { SDL_DestroyRenderer(impl_->renderer); impl_->renderer = nullptr; }
  if (impl_->gl) { impl_->canvas.reset(); SDL_GL_DeleteContext(impl_->gl); impl_->gl = nullptr; }
  for (SDL_Cursor*& cursor : impl_->cursors) {
    if (cursor) { SDL_FreeCursor(cursor); cursor = nullptr; }
  }
  impl_->cursorRequested = CursorShape::Arrow;
  impl_->cursorApplied = CursorShape::Count;
  if (impl_->window) { SDL_DestroyWindow(impl_->window); impl_->window = nullptr; SDL_Quit(); }
#endif
  impl_->canvas.reset();
  impl_->barHeld.fill(false);
  impl_->barPressed = BarButton::None;
  impl_->barHover = BarButton::None;
  open_ = false;
}

bool Window::pump() {
#ifdef __EMSCRIPTEN__
  if (!open_) return false;
  // No queue to drain: the DOM already delivered every event by callback while
  // the page was between frames. Taking the pending set IS the drain, and it
  // must NOT be preceded by a clear -- see Impl::takePendingEvents.
  impl_->takePendingEvents();
  // After the edge state has been moved across, never before: the mirrored
  // contact writes a mouse edge, and takePendingEvents ASSIGNS that array
  // rather than merging into it.
  impl_->drainTouches(impl_->nowSeconds());
  // The custom title bar's presses and releases, which the caller never sees.
  // After the touches, which mirror onto the same edges.
  {
    const double x = impl_->pointsX(impl_->mouseX), y = impl_->pointsY(impl_->mouseY);
    for (std::size_t i = 0; i < kButtonCount; ++i) {
      if (impl_->mouseDownEdge[i] && impl_->barPress(i, x, y)) impl_->mouseDownEdge[i] = false;
      if (impl_->mouseUpEdge[i] && impl_->barRelease(i, x, y)) impl_->mouseUpEdge[i] = false;
      if (impl_->barHeld[i]) impl_->mouseHeld[i] = false;
    }
  }
  // After that, so this frame's pointer positions are converted with the
  // geometry this frame will be drawn with, as the native path does too.
  impl_->refreshGeometry();
  return !impl_->shouldClose;
#else
  if (!open_) return false;
  impl_->clearEdges();
  // Before the events are read, so this frame's mouse positions are converted
  // with the geometry this frame will be drawn with.
  impl_->refreshGeometry();

  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    switch (event.type) {
      case SDL_QUIT:
        impl_->shouldClose = true;
        break;

      case SDL_WINDOWEVENT:
        if (event.window.event == SDL_WINDOWEVENT_HIT_TEST) impl_->barHitTestEvent();
        break;

      case SDL_KEYDOWN: {
        // repeat != 0 is the OS auto-repeating a held key: it must feed text
        // fields but must not read as a fresh press to game logic.
        const Key k = fromScancode(event.key.keysym.scancode);
        const std::size_t i = static_cast<std::size_t>(k);
        if (i < kKeyCount) {
          if (!event.key.repeat) impl_->pressed[i] = true;
          impl_->typedKeys[i] = true;
          impl_->down[i] = true;
        }
        // The two erase keys are the ones a text field must see repeat on:
        // holding either has to keep deleting, as it does in the browser.
        if (event.key.repeat && (k == Key::Backspace || k == Key::Delete)) {
          impl_->pressed[i] = true;
        }
        break;
      }

      case SDL_KEYUP: {
        const std::size_t i = static_cast<std::size_t>(fromScancode(event.key.keysym.scancode));
        if (i < kKeyCount) { impl_->down[i] = false; impl_->released[i] = true; }
        break;
      }

      case SDL_TEXTINPUT:
        impl_->typed += event.text.text;
        break;

      case SDL_MOUSEMOTION: {
        // Event coordinates are in points. The caller draws and hit-tests in
        // design units, so points are all that has to be divided out -- the
        // device pixel ratio and the render scale are the base transform's
        // business, not the pointer's.
        const float toDesign = impl_->fit > 0 ? static_cast<float>(1.0 / impl_->fit) : 1.0f;
        impl_->mouseX = event.motion.x * toDesign;
        impl_->mouseY = event.motion.y * toDesign + impl_->lift();
        impl_->pointerIsTouch = false;
        break;
      }

      case SDL_MOUSEBUTTONDOWN:
      case SDL_MOUSEBUTTONUP: {
        impl_->pointerIsTouch = false;
        std::size_t index = kButtonCount;
        if (event.button.button == SDL_BUTTON_LEFT) index = static_cast<std::size_t>(MouseButton::Left);
        else if (event.button.button == SDL_BUTTON_MIDDLE) index = static_cast<std::size_t>(MouseButton::Middle);
        else if (event.button.button == SDL_BUTTON_RIGHT) index = static_cast<std::size_t>(MouseButton::Right);
        if (index < kButtonCount) {
          const bool downNow = event.type == SDL_MOUSEBUTTONDOWN;
          // The custom title bar's own, never the caller's. Points, like the
          // event: no lift applies to the bar, which is drawn over the frame.
          if (downNow ? impl_->barPress(index, event.button.x, event.button.y)
                      : impl_->barRelease(index, event.button.x, event.button.y)) {
            break;
          }
          impl_->mouseHeld[index] = downNow;
          (downNow ? impl_->mouseDownEdge : impl_->mouseUpEdge)[index] = true;
        }
        break;
      }

      case SDL_MOUSEWHEEL:
        impl_->wheel += event.wheel.preciseY != 0 ? event.wheel.preciseY
                                                  : static_cast<float>(event.wheel.y);
        break;

      case SDL_FINGERDOWN:
      case SDL_FINGERMOTION:
      case SDL_FINGERUP: {
        // SDL reports a finger as a FRACTION of the window, not in points, so
        // this multiplies by the point size before dividing by the same fit
        // the mouse is divided by.
        const double toDesign = impl_->fit > 0 ? 1.0 / impl_->fit : 1.0;
        const float x = static_cast<float>(event.tfinger.x * impl_->pointWidth * toDesign);
        const float y = static_cast<float>(event.tfinger.y * impl_->pointHeight * toDesign) +
                        impl_->lift();
        const TouchPhase phase = event.type == SDL_FINGERDOWN  ? TouchPhase::Began
                                 : event.type == SDL_FINGERUP ? TouchPhase::Ended
                                                              : TouchPhase::Moved;
        impl_->recordTouch(phase, static_cast<std::int64_t>(event.tfinger.fingerId), x, y);
        break;
      }

      default:
        break;
    }
  }

  // After the queue, for the same reason the web path drains after taking its
  // pending set: the mirror writes this frame's mouse edges.
  impl_->drainTouches(impl_->nowSeconds());

  const SDL_Keymod mods = SDL_GetModState();
  impl_->shift = (mods & KMOD_SHIFT) != 0;
  impl_->ctrl = (mods & (KMOD_CTRL | KMOD_GUI)) != 0;
  impl_->alt = (mods & KMOD_ALT) != 0;

  return !impl_->shouldClose;
#endif
}

Canvas& Window::canvas() { return *impl_->canvas; }
int Window::width() const { return impl_->viewWidth; }
int Window::height() const { return impl_->viewHeight; }
int Window::pixelWidth() const { return impl_->pixelWidth; }
int Window::pixelHeight() const { return impl_->pixelHeight; }
double Window::uiScale() const { return impl_->uiScale; }
double Window::devicePixelRatio() const { return impl_->devicePixelRatio; }
double Window::renderScale() const { return impl_->renderScale; }
double Window::unitsPerPoint() const { return impl_->fit > 0 ? 1.0 / impl_->fit : 1.0; }
double Window::softKeyboardOverlap() const { return impl_->keyboardOverlap; }
void Window::setViewLift(double units) { impl_->viewLift = units > 0 ? units : 0.0; }
double Window::viewLift() const { return impl_->viewLift; }

void Window::setDesignSize(int width, int height) {
  impl_->designWidth = std::max(0, width);
  impl_->designHeight = std::max(0, height);
  impl_->refreshGeometry();
}

void Window::setRenderScale(double scale) {
  // Clamped rather than rejected: this comes straight off a settings slider,
  // and a canvas of zero pixels is not a preference anyone can hold.
  const double clamped = std::min(1.0, std::max(0.25, scale));
  if (clamped == impl_->renderScale) return;
  impl_->renderScale = clamped;
  impl_->refreshGeometry();
}

bool Window::desynchronized() const { return impl_->desynchronized; }

void Window::setAccelerated(bool on) {
#ifdef __EMSCRIPTEN__
  impl_->accelerated = on;
#ifndef CPP_CANVAS_SKIA
  web_set_gpu(on ? 1 : 0);
  if (!open_ || accelerated() == on) return;
  // Now if it can be; otherwise each pump retries until no finger is down.
  impl_->gpuSwap = true;
  impl_->refreshGeometry();
#endif
#else
  impl_->accelerated = on;
  if (!open_ || accelerated() == on) return;
  // Whether a window can have a GL context is fixed when it is made, so it is
  // made again: same place, size, title and visibility, and the clock carries
  // on from where it was.
  int x = 0, y = 0, w = 0, h = 0;
  SDL_GetWindowPosition(impl_->window, &x, &y);
  SDL_GetWindowSize(impl_->window, &w, &h);
  const std::string title = impl_->title;
  const bool visible = !impl_->hidden;
  // Whatever the user did to the window since (maximized it, say) is what it
  // comes back as.
  impl_->flags = flags();
  const bool placed = !impl_->has(WindowFlags::Fullscreen) && !impl_->has(WindowFlags::Maximized);
  const Uint64 now = SDL_GetPerformanceCounter();
  const Uint64 sinceStart = now - impl_->startCounter, sinceFrame = now - impl_->lastFrameCounter;
  std::string error;
  if (!open(w, h, title, error, visible)) {
    canvasReportError("[window] could not reopen the window " + std::string(on ? "with" : "without") + " the GPU: " + error);
    return;
  }
  if (placed) SDL_SetWindowPosition(impl_->window, x, y);
  const Uint64 after = SDL_GetPerformanceCounter();
  impl_->startCounter = after - sinceStart;
  impl_->lastFrameCounter = after - sinceFrame;
#endif
}
bool Window::accelerated() const {
#if defined(__EMSCRIPTEN__) && defined(CPP_CANVAS_SKIA)
  return false;
#elif defined(__EMSCRIPTEN__)
  return impl_->canvas && canvasHasGpu(*impl_->canvas);
#else
  return impl_->gl != nullptr;
#endif
}
void Window::setDesynchronized(bool on) {
  if (on == impl_->desynchronized) return;
  impl_->desynchronized = on;
#ifdef __EMSCRIPTEN__
  // Now if it can be; otherwise each pump retries until no finger is down.
  impl_->refreshGeometry();
#endif
}

void Window::setInputGuard(bool on) { impl_->inputGuard = on; }
void Window::setDomGuard(bool on) {
#ifdef __EMSCRIPTEN__
  web_dom_guard(on ? 1 : 0);
#else
  (void)on;
#endif
}

void Window::present() {
#ifdef __EMSCRIPTEN__
  if (!open_) return;
  // Rendering errors over the frame, in the canvas itself: the page's DOM
  // may not be the app's to draw on.
  if (impl_->canvas) {
    impl_->barHover = impl_->hoveredBarButton();
    impl_->drawBar(*impl_->canvas);
  }
  if (impl_->canvas && impl_->pointWidth > 0) canvasDrawErrors(*impl_->canvas, static_cast<float>(impl_->pixelWidth / impl_->pointWidth));
  // The frame's drawing calls have been accumulating in wasm memory; this is
  // where they become calls on the page's 2D context. Nothing below this line
  // draws, so it is the last point at which they can be handed over, and
  // batching them is worth about a third of the client's main-thread time.
  canvasFlushOps();
  // There is nothing to upload: the frame was drawn INTO the page's canvas
  // element, through its own 2D context, so it is already on screen. (On the
  // Skia backend the flush is what copies it there.) The cursor is the only
  // thing this still owes the host, on the same terms as the native path --
  // last word of the frame wins.
  impl_->applyCursor();
#else
  if (!open_) return;
  // Here rather than in setCursorShape: the shape is asserted by whatever is
  // under the pointer during the frame, and only the last word of the frame
  // should reach the OS.
  impl_->applyCursor();
  if (!impl_->canvas) return;
  // The custom title bar over the top of the frame, under any errors.
  impl_->barHover = impl_->hidden ? BarButton::None : impl_->hoveredBarButton();
  impl_->drawBar(*impl_->canvas);
  // Rendering errors over the frame, in the canvas itself (see canvasDrawErrors).
  if (!impl_->hidden && impl_->pointWidth > 0) canvasDrawErrors(*impl_->canvas, static_cast<float>(impl_->pixelWidth / impl_->pointWidth));
  if (impl_->gl) {
    // The canvas is a texture already: drawn over the window, stretched to
    // the drawable as the renderer would.
    if (impl_->hidden) { impl_->canvas->flush(); return; }
    canvasShowGpu(*impl_->canvas, impl_->drawableWidth, impl_->drawableHeight);
    SDL_GL_SwapWindow(impl_->window);
    return;
  }
  if (!impl_->texture) return;
  // Nobody can see it, and a GPU presenting into a window that is not on
  // screen is free to stall the frame until it is.
  if (impl_->hidden) return;

  // The canvas executes what it has recorded (culling first) and hands over
  // its own pixels: straight RGBA, which is the texture's byte order. No copy
  // of the frame is made on the way.
  const std::uint8_t* upload = impl_->canvas->pixelData();
  if (impl_->canvas->pixelWidth() != impl_->pixelWidth || impl_->canvas->pixelHeight() != impl_->pixelHeight) upload = impl_->rgba.data();

  SDL_UpdateTexture(impl_->texture, nullptr, upload, impl_->pixelWidth * 4);
  SDL_RenderClear(impl_->renderer);
  SDL_RenderCopy(impl_->renderer, impl_->texture, nullptr, nullptr);
  SDL_RenderPresent(impl_->renderer);
#endif
}

double Window::frameDelay(double targetFps) {
#ifdef __EMSCRIPTEN__
  // The rate is requestAnimationFrame's to set and there is no thread to
  // sleep, so this only measures. Clamped like the native path: a backgrounded
  // tab stops being called and comes back with a dt of minutes.
  (void)targetFps;
  const double now = emscripten_get_now();
  const double dt = (now - impl_->lastFrameMillis) / 1000.0;
  impl_->lastFrameMillis = now;
  return std::min(std::max(dt, 0.0), 0.25);
#else
  const Uint64 frequency = SDL_GetPerformanceFrequency();
  const Uint64 now = SDL_GetPerformanceCounter();
  const double elapsed = static_cast<double>(now - impl_->lastFrameCounter) / frequency;

  if (targetFps > 0) {
    const double target = 1.0 / targetFps;
    if (elapsed < target) {
      const double remaining = target - elapsed;
      // Sleep the bulk and spin the last millisecond: SDL_Delay's resolution
      // is coarse enough that sleeping the whole remainder overshoots and
      // makes the frame rate visibly uneven.
      if (remaining > 0.002) SDL_Delay(static_cast<Uint32>((remaining - 0.001) * 1000.0));
      while (static_cast<double>(SDL_GetPerformanceCounter() - impl_->lastFrameCounter) / frequency < target) {}
    }
  }

  const Uint64 frameEnd = SDL_GetPerformanceCounter();
  const double dt = static_cast<double>(frameEnd - impl_->lastFrameCounter) / frequency;
  impl_->lastFrameCounter = frameEnd;
  // Clamp: a breakpoint or a paused window otherwise returns a dt of minutes,
  // which teleports everything the caller integrates.
  return std::min(dt, 0.25);
#endif
}

double Window::timeSeconds() const {
#ifdef __EMSCRIPTEN__
  return (emscripten_get_now() - impl_->startMillis) / 1000.0;
#else
  return static_cast<double>(SDL_GetPerformanceCounter() - impl_->startCounter) /
         SDL_GetPerformanceFrequency();
#endif
}

bool Window::keyDown(Key k) const {
  const std::size_t i = static_cast<std::size_t>(k);
  return i < kKeyCount && impl_->down[i];
}
bool Window::keyPressed(Key k) const {
  const std::size_t i = static_cast<std::size_t>(k);
  return i < kKeyCount && impl_->pressed[i];
}
bool Window::keyReleased(Key k) const {
  const std::size_t i = static_cast<std::size_t>(k);
  return i < kKeyCount && impl_->released[i];
}
bool Window::keyTyped(Key k) const {
  const std::size_t i = static_cast<std::size_t>(k);
  return i < kKeyCount && impl_->typedKeys[i];
}
bool Window::mouseDown(MouseButton b) const {
  const std::size_t i = static_cast<std::size_t>(b);
  return i < kButtonCount && impl_->mouseHeld[i];
}
bool Window::mousePressed(MouseButton b) const {
  const std::size_t i = static_cast<std::size_t>(b);
  return i < kButtonCount && impl_->mouseDownEdge[i];
}
bool Window::mouseReleased(MouseButton b) const {
  const std::size_t i = static_cast<std::size_t>(b);
  return i < kButtonCount && impl_->mouseUpEdge[i];
}
float Window::mouseX() const { return impl_->mouseX; }
float Window::mouseY() const { return impl_->mouseY; }
bool Window::pointerInside() const {
  // A mirrored finger counts: it is where the pointer is, and it is the only
  // pointer a touch-only device has. It stays counted after the lift, as a
  // mouse left where it was released would.
  if (impl_->touchInside) return true;
#ifdef __EMSCRIPTEN__
  return impl_->pointerInside;
#else
  return SDL_GetMouseFocus() != nullptr;
#endif
}
float Window::wheelDelta() const { return impl_->wheel; }

const std::vector<TouchEvent>& Window::touchEvents() const { return impl_->touchEvents; }
const std::vector<TouchPoint>& Window::touches() const { return impl_->touches; }
bool Window::touchSeen() const { return impl_->touchSeen; }

bool Window::coarsePointer() const {
#ifdef __EMSCRIPTEN__
  return web_coarse_pointer() != 0;
#else
  // A desktop window is driven by a mouse. A touchscreen laptop can still
  // touch it -- touchSeen() is what answers that -- but "the primary pointing
  // device is a finger" is a thing only a page can be asked.
  return false;
#endif
}

void Window::setTouchClaimHandler(TouchClaimHandler handler) {
  impl_->touchClaim = std::move(handler);
}

void Window::setTouchScrollRegions(std::vector<WindowRect> regions) {
  impl_->gesture.setRegions(std::move(regions));
}
const TouchPan& Window::touchPan() const { return impl_->gesture.pan(); }
bool Window::touchScrolling() const { return impl_->gesture.scrolling(); }
bool Window::pointerIsTouch() const { return impl_->pointerIsTouch; }

void Window::setSoftKeyboardRegions(std::vector<WindowRect> regions) {
#ifdef __EMSCRIPTEN__
  impl_->keyboardRegions = std::move(regions);
#else
  (void)regions;
#endif
}

void Window::setClaimedShortcuts(std::vector<Key> keys) {
#ifdef __EMSCRIPTEN__
  impl_->claimedShortcuts = std::move(keys);
#else
  (void)keys;
#endif
}

void Window::dismissSoftKeyboard() {
#ifdef __EMSCRIPTEN__
  if (!impl_->softKeyboardUp) return;
  // Never while a finger is still down, and never while the click that a
  // field tap is waiting for has yet to arrive. The caller polls this every
  // frame on "is anything holding the caret", and a tap does not focus the
  // field it landed on until it is released -- so for those few frames the
  // answer is honestly "nothing", and acting on it would take away the
  // keyboard that same tap is in the middle of asking for.
  if (!impl_->touches.empty()) return;
  if (emscripten_get_now() < impl_->ghostUntilMillis) return;
  impl_->lowerKeyboard();
#endif
}
const std::string& Window::typedText() const { return impl_->typed; }
int Window::typedErase() const { return impl_->typedErase; }
bool Window::shiftHeld() const { return impl_->shift; }
bool Window::ctrlHeld() const { return impl_->ctrl; }
bool Window::altHeld() const { return impl_->alt; }

std::string Window::clipboardText() const {
#ifdef __EMSCRIPTEN__
  // What the user last pasted into the page or copied out of it. A page may
  // not read the system clipboard unprompted, so this is as much as there is
  // -- which is why a field asks `pastedText()` instead: that reports it only
  // on the frame a paste event actually delivered it.
  //
  // Sized from the value, not from a fixed buffer. Bounding it here looks like
  // the same thing as bounding it at the field and is not: a field trims a
  // paste it cannot take whole, but it has to be handed the whole paste to trim
  // it. A 4KB buffer cut anything longer mid-line, which a multiline field --
  // the skin studio's, whose own cap is twice that -- then failed to parse.
  // The cap that is left is only there so a clipboard holding a document does
  // not become an allocation of that size; no field takes anywhere near it.
  constexpr int kMaxClipboardBytes = 1 << 20;
  const int size = std::min(web_clipboard_size(), kMaxClipboardBytes);
  if (size <= 1) return {};
  std::string out(static_cast<std::size_t>(size), '\0');
  web_clipboard_get(&out[0], size);
  out.resize(std::strlen(out.c_str()));
  return out;
#else
  if (!SDL_HasClipboardText()) return {};
  // SDL hands over a buffer it allocated; it is the caller's to free, and
  // leaking one per paste would be a slow leak in a long session.
  char* text = SDL_GetClipboardText();
  if (!text) return {};
  std::string out(text);
  SDL_free(text);
  return out;
#endif
}

std::string Window::pastedText() const {
#ifdef __EMSCRIPTEN__
  if (!impl_->pasted) return {};
  return clipboardText();
#else
  // The desktop has no paste event, so the shortcut is the event. Cmd folds
  // into ctrl through KMOD_GUI above, which is what makes the Mac combination
  // land here as well.
  const std::size_t v = static_cast<std::size_t>(Key::V);
  if (!impl_->ctrl || v >= kKeyCount || !impl_->pressed[v]) return {};
  return clipboardText();
#endif
}

void Window::setClipboardText(const std::string& text) {
#ifdef __EMSCRIPTEN__
  web_clipboard_set(text.c_str());
#else
  SDL_SetClipboardText(text.c_str());
#endif
}

void Window::setCursorVisible(bool visible) {
#ifdef __EMSCRIPTEN__
  web_set_cursor(impl_->elementId.c_str(), visible ? "default" : "none");
  // The shape cache no longer describes what is showing.
  impl_->cursorApplied = CursorShape::Count;
#else
  SDL_ShowCursor(visible ? SDL_ENABLE : SDL_DISABLE);
#endif
}

void Window::setCursorShape(CursorShape shape) {
  if (shape < CursorShape::Count) impl_->cursorRequested = shape;
}

// -- the window itself ---------------------------------------------------------

void Window::setTitle(const std::string& title) {
  impl_->title = title;
#ifdef __EMSCRIPTEN__
  web_set_title(title.c_str());
#else
  if (impl_->window) SDL_SetWindowTitle(impl_->window, title.c_str());
#endif
}
const std::string& Window::title() const { return impl_->title; }

bool Window::setIcon(const std::uint8_t* rgba, int width, int height) {
  // 4096 on a side is far past any icon and keeps the byte count in an int.
  if (!rgba || width <= 0 || height <= 0 || width > 4096 || height > 4096) return false;
  impl_->iconRgba.assign(rgba, rgba + static_cast<std::size_t>(width) * height * 4);
  impl_->iconWidth = width;
  impl_->iconHeight = height;
#ifdef __EMSCRIPTEN__
  web_set_icon(impl_->iconRgba.data(), width, height);
#else
  impl_->applyIcon();
#endif
  return true;
}
bool Window::setIcon(const Canvas& image) {
  const int w = image.pixelWidth(), h = image.pixelHeight();
  if (w <= 0 || h <= 0) return false;
  const std::vector<std::uint8_t> rgba = image.getImageData(0, 0, w, h);
  if (rgba.size() != static_cast<std::size_t>(w) * h * 4) return false;
  return setIcon(rgba.data(), w, h);
}

void Window::setFlags(WindowFlags flags) {
  const WindowFlags was = this->flags();
  impl_->flags = flags;
#ifdef __EMSCRIPTEN__
  if (hasFlag(was, WindowFlags::Fullscreen) != hasFlag(flags, WindowFlags::Fullscreen)) {
    web_set_fullscreen(hasFlag(flags, WindowFlags::Fullscreen) ? 1 : 0);
  }
#else
  impl_->applyFlags(was);
#endif
}
void Window::setFlag(WindowFlags flag, bool on) {
  const WindowFlags now = flags();
  setFlags(on ? (now | flag) : (now & ~flag));
}
WindowFlags Window::flags() const {
  WindowFlags f = impl_->flags;
#ifdef __EMSCRIPTEN__
  if (open_) {
    f &= ~WindowFlags::Fullscreen;
    if (web_is_fullscreen()) f |= WindowFlags::Fullscreen;
  }
#else
  // A hidden window never took the shown-only flags, so it reports what was
  // asked for.
  if (impl_->window && !impl_->hidden) {
    const Uint32 live = SDL_GetWindowFlags(impl_->window);
    f &= ~(WindowFlags::Fullscreen | WindowFlags::Maximized | WindowFlags::Minimized);
    if (live & SDL_WINDOW_FULLSCREEN) f |= WindowFlags::Fullscreen;
    if (live & SDL_WINDOW_MAXIMIZED) f |= WindowFlags::Maximized;
    if (live & SDL_WINDOW_MINIMIZED) f |= WindowFlags::Minimized;
  }
#endif
  return f;
}

void Window::setTitleBar(TitleBar bar) {
  if (bar == impl_->titleBar) return;
  const WindowFlags was = flags();
  impl_->titleBar = bar;
  impl_->barHeld.fill(false);
  impl_->barPressed = BarButton::None;
#ifndef __EMSCRIPTEN__
  impl_->applyFlags(was);
#else
  (void)was;
#endif
}
TitleBar Window::titleBar() const { return impl_->titleBar; }
void Window::setTitleBarStyle(const TitleBarStyle& style) {
  impl_->barStyle = style;
  if (impl_->barStyle.look == TitleBarLook::Host) impl_->barStyle.look = hostLook();
  if (!(impl_->barStyle.height > 0)) impl_->barStyle.height = 1;
}
const TitleBarStyle& Window::titleBarStyle() const { return impl_->barStyle; }
WindowRect Window::titleBarArea() const {
  if (titleBarHeight() <= 0) return WindowRect{};
  std::array<std::pair<BarButton, float>, 3> buttons{};
  const double used = impl_->barButtonsExtent(impl_->barButtons(buttons));
  const double toDesign = 1.0 / impl_->fit;
  WindowRect area;
  area.x = static_cast<float>((impl_->barStyle.buttonsOnLeft ? used : 0.0) * toDesign);
  area.y = static_cast<float>(impl_->viewLift);
  area.w = static_cast<float>(std::max(0.0, impl_->pointWidth - used) * toDesign);
  area.h = static_cast<float>(impl_->barStyle.height * toDesign);
  return area;
}
void Window::setTitleBarRegions(std::vector<WindowRect> regions) {
  impl_->barRegions = std::move(regions);
}
double Window::titleBarHeight() const {
  if (!open_ || !impl_->barShown() || !(impl_->fit > 0)) return 0;
  return impl_->barStyle.height / impl_->fit;
}

// ---------------------------------------------------------------------------
// showWindow: a self-contained demo loop (native only).
// ---------------------------------------------------------------------------
#ifndef __EMSCRIPTEN__
namespace {
inline std::uint32_t div255u(std::uint32_t x) { x += 128; return (x + (x >> 8)) >> 8; }
}  // namespace
bool Canvas::showWindow(const std::string& title, const std::function<void(Canvas&, float)>& drawFrame) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return false;
    SDL_Window* window = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width_, height_, SDL_WINDOW_SHOWN);
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : nullptr;
    SDL_Texture* texture = renderer ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, width_, height_) : nullptr;
    if (!texture) { if (renderer) SDL_DestroyRenderer(renderer); if (window) SDL_DestroyWindow(window); SDL_Quit(); return false; }
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width_) * height_ * 4);
    const Uint64 start = SDL_GetPerformanceCounter(), frequency = SDL_GetPerformanceFrequency();
    bool running = true;
    while (running) {
        const Uint64 frameStart = SDL_GetPerformanceCounter();
        SDL_Event event;
        while (SDL_PollEvent(&event)) if (event.type == SDL_QUIT) running = false;
        if (drawFrame) drawFrame(*this, static_cast<float>(SDL_GetPerformanceCounter() - start) / frequency);
        const std::uint8_t* px = pixelData();
        for (std::size_t i = 0; i < rgba.size(); i += 4) {
            const std::uint32_t a = px[i + 3];
            rgba[i] = static_cast<std::uint8_t>(div255u(px[i] * a + 255 * (255 - a)));
            rgba[i + 1] = static_cast<std::uint8_t>(div255u(px[i + 1] * a + 255 * (255 - a)));
            rgba[i + 2] = static_cast<std::uint8_t>(div255u(px[i + 2] * a + 255 * (255 - a)));
            rgba[i + 3] = 255;
        }
        SDL_UpdateTexture(texture, nullptr, rgba.data(), width_ * 4);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);
        const Uint32 elapsed = static_cast<Uint32>((SDL_GetPerformanceCounter() - frameStart) * 1000 / frequency);
        if (elapsed < 16) SDL_Delay(16 - elapsed);
    }
    SDL_DestroyTexture(texture); SDL_DestroyRenderer(renderer); SDL_DestroyWindow(window); SDL_Quit();
    return true;
}
#endif
