#pragma once

// An interactive window with input, for applications that own their own frame
// loop.
//
// Canvas::showWindow() takes the loop over and reports nothing but "closed",
// which is enough for a demo and not enough for anything interactive. A Window
// inverts that: the caller drives the loop, pumps events when it likes, draws
// into the window's Canvas, and presents when it is ready.
//
// SDL is an implementation detail and does not appear in this header.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "canvas.h"

// Physical keys, named independently of any backend's numbering.
enum class Key : std::uint16_t {
    Unknown = 0,
    A, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    Space, Enter, Escape, Backspace, Tab,
    Left, Right, Up, Down,
    LeftShift, RightShift, LeftCtrl, RightCtrl, LeftAlt, RightAlt,
    Minus, Equals, Comma, Period, Slash, Backslash, Semicolon, Apostrophe,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    // APPEND ONLY, never renumber: a user's hotkeys are persisted by value, so
    // inserting a name mid-list silently rebinds every key after it.
    Delete, Home, End,
    Count
};

enum class MouseButton : std::uint8_t { Left = 0, Middle, Right, Count };

// One finger on a touchscreen, in the same design units the mouse arrives in.
//
// `id` is the contact's, stable from the moment it lands until it lifts, and
// is what a caller matches a move against -- two fingers on the screen produce
// two interleaved streams and the position alone cannot tell them apart.
struct TouchPoint {
    std::int64_t id = 0;
    float x = 0;
    float y = 0;
};

enum class TouchPhase : std::uint8_t { Began, Moved, Ended };

// A rectangle in design units. The window layer has no geometry type of its
// own and must not borrow the application's, so it carries this one.
struct WindowRect {
    float x = 0;
    float y = 0;
    float w = 0;
    float h = 0;
};

struct TouchEvent {
    TouchPhase phase = TouchPhase::Began;
    TouchPoint point;
};

// A finger dragging a scrollable list, or the list still coasting after it.
// See Window::setTouchScrollRegions.
struct TouchPan {
    /// Whether this frame belongs to a drag or a fling at all.
    bool active = false;
    /// Where the finger landed, in design units. A list takes the pan when
    /// this is inside it -- NOT the finger's current position, so a finger
    /// that wanders off the list it grabbed keeps scrolling that list.
    float originX = 0;
    float originY = 0;
    /// How far the finger moved this frame, in design units, positive right
    /// and down. Content follows the finger: a list's offset goes DOWN by dy.
    float dx = 0;
    float dy = 0;
};

// The pointer's shape. `Text` is the I-beam a text field asks for.
enum class CursorShape : std::uint8_t { Arrow = 0, Hand, Text, Count };

// How a window behaves on the desktop, combined with |. See Window::setFlags.
//
// In a browser the page, not the program, owns the browser window: only
// Fullscreen does anything there (the page goes fullscreen; the browser
// allows it only shortly after a click or a key). The rest are kept and
// reported, and otherwise ignored.
enum class WindowFlags : std::uint32_t {
    None = 0,
    /// The user can drag the window's edges. On by default.
    Resizable = 1u << 0,
    /// No frame and no system title bar. Implied by TitleBar::Custom.
    Borderless = 1u << 1,
    /// Kept above every other window.
    AlwaysOnTop = 1u << 2,
    /// Covers its display (natively a borderless desktop-sized window, no
    /// mode change).
    Fullscreen = 1u << 3,
    Maximized = 1u << 4,
    Minimized = 1u << 5,
};
constexpr WindowFlags operator|(WindowFlags a, WindowFlags b) {
    return static_cast<WindowFlags>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
}
constexpr WindowFlags operator&(WindowFlags a, WindowFlags b) {
    return static_cast<WindowFlags>(static_cast<std::uint32_t>(a) & static_cast<std::uint32_t>(b));
}
constexpr WindowFlags operator~(WindowFlags a) {
    return static_cast<WindowFlags>(~static_cast<std::uint32_t>(a));
}
inline WindowFlags& operator|=(WindowFlags& a, WindowFlags b) { return a = a | b; }
inline WindowFlags& operator&=(WindowFlags& a, WindowFlags b) { return a = a & b; }
/// Whether `set` has every bit of `flag` (and `flag` has at least one).
constexpr bool hasFlag(WindowFlags set, WindowFlags flag) {
    return flag != WindowFlags::None && (set & flag) == flag;
}

// Who draws the title bar. See Window::setTitleBar.
enum class TitleBar : std::uint8_t {
    /// The operating system's own, which looks different on every platform
    /// and is not there at all in a browser.
    System = 0,
    /// One the window draws itself, the same on every platform and in a
    /// browser: the title, and minimize / maximize / close buttons.
    Custom,
};

// Whose title bar TitleBar::Custom imitates: the shape of its buttons, and
// the height, colours, font and layout a TitleBarStyle starts from.
enum class TitleBarLook : std::uint8_t {
    /// The platform the program runs on: MacOS on macOS, Windows11 on
    /// Windows, Kde under KDE Plasma and Gnome on other Linux desktops, and
    /// Windows1 in a browser, whose page is one window that fills its tile.
    /// A TitleBarStyle resolves it when it is made, so `look` is never Host
    /// afterwards.
    Host = 0,
    /// After Windows 1.01, whose windows were tiled: a black-ruled blue bar,
    /// the title white on black in the middle, the system box at the
    /// left and white boxes for the buttons at the right, which invert while
    /// pressed. Its zoom box (the page's fullscreen button in a browser) is
    /// the original's; minimize and close boxes are added beside it in a
    /// native window, which needs them. One palette: `dark` does nothing.
    Windows1,
    /// Flat square buttons flush with the right edge, thin glyphs, solid red
    /// behind close under the pointer.
    Windows10,
    /// Windows10's layout with Windows 11's glyphs (a rounded maximize box)
    /// and its darker red.
    Windows11,
    /// Red, yellow and green lights at the left, their glyphs shown while
    /// the pointer is over them, grey while the window is in the background.
    MacOS,
    /// Adwaita: round grey buttons, a bold centred title, a taller bar.
    Gnome,
    /// Breeze: round buttons that light under the pointer, chevrons for
    /// minimize and maximize, a red close.
    Kde,
};

// The look of TitleBar::Custom. Lengths are in points (CSS pixels in a page),
// so the bar is the same physical size on every display.
//
// Made from a look, which fills every field below with that look's own
// values; the program then changes whichever it likes:
//
//     TitleBarStyle style;                         // the host's look
//     TitleBarStyle mac(TitleBarLook::MacOS);      // macOS everywhere
//     TitleBarStyle light(TitleBarLook::Host, false);
//     light.background = Color{250, 250, 250, 255};
//
// Changing `look` afterwards changes only the buttons' shapes and where they
// sit; the colours, height and the rest stay what they were.
struct TitleBarStyle {
    /// Also converts: window.setTitleBarStyle(TitleBarLook::Gnome).
    TitleBarStyle(TitleBarLook look = TitleBarLook::Host, bool dark = true);

    TitleBarLook look;
    float height;
    /// Fully transparent (alpha 0): the window draws no background at all,
    /// and the caller paints the bar itself in its frame -- a tab strip, say.
    Color background;
    Color text;
    /// Behind a button under the pointer, over `background`. Gnome also
    /// draws it, fainter, behind every button at rest.
    Color buttonHover;
    /// Behind the close button under the pointer. MacOS ignores both hover
    /// colours: its lights keep their own.
    Color closeHover;
    /// A CSS font-family list.
    std::string fontFamily;
    float fontSize;
    /// A CSS font weight: 400 normal, 700 bold.
    int fontWeight;
    /// The icon and the title. Off for a caller that fills the bar itself.
    bool showTitle = true;
    /// The title centred across the bar; otherwise after the icon, on the
    /// buttons' far side.
    bool centerTitle;
    /// Close, minimize, maximize at the left, as macOS has them; otherwise
    /// minimize, maximize, close at the right.
    bool buttonsOnLeft;
};

class Window {
public:
    Window();
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // Creates the window. Returns false with `errorOut` set on failure.
    //
    // `visible = false` makes a window that never reaches the screen: it is
    // created hidden, the process stays out of the Dock and never takes focus,
    // and present() uploads nothing. Everything else -- the canvas, its
    // scales, the event queue -- works as it does for a shown one, which is
    // what a run that only renders frames to a file wants.
    bool open(int width, int height, const std::string& title, std::string& errorOut,
              bool visible = true);
    void close();
    bool isOpen() const { return open_; }

    // Drains OS events into the input state below. Returns false once the user
    // has asked to close the window.
    //
    // Edge state (pressed/released this frame, wheel, typed text) is cleared at
    // the START of each pump, so it stays readable for the whole frame that
    // follows -- the alternative, clearing after the frame, loses events that
    // arrive while the frame is still being drawn.
    bool pump();

    // The canvas the frame is drawn into. Its backing store is the window's
    // drawable area (times renderScale()); its user-space size -- what
    // Canvas::width()/height() report -- is the design space below. Recreated
    // on resize, so do not hold the reference across a pump().
    Canvas& canvas();

    // Uploads the canvas and shows it.
    void present();

    // -- scaling -------------------------------------------------------------
    //
    // Three sizes exist and only one of them is the drawing code's business.
    //
    //   points   what the OS calls the window's size. Half the pixels on a
    //            Retina display, and never used for layout.
    //   pixels   the backing store: points x devicePixelRatio x renderScale.
    //            Presentation only.
    //   design   the coordinate space every draw call is written in, fixed by
    //            setDesignSize(). This is what width()/height() report and
    //            what the mouse arrives in.
    //
    // The design space is what keeps the game from zooming out, and the design
    // size is a MAXIMUM. A window is never letterboxed: it is covered, with
    // the LONG axis setting the scale, so a window at the design aspect ratio
    // reports exactly the design size however many pixels or points it has,
    // and one at any other aspect ratio reports FEWER units on its short axis
    // rather than more on its long one.
    //
    // Reporting more would be the bug. Covering the other way -- letting the
    // short axis set the scale so nothing is ever cropped -- means a window
    // dragged narrow or wide shrinks everything and reveals the world it made
    // room for, which is a zoom control made out of the window's edge.

    // Declares the design space. Until it is called the window reports points,
    // which is what a plain tool wants.
    void setDesignSize(int width, int height);

    // Design units on each axis. At the design aspect ratio these are the
    // design size exactly, at any window size and on any display.
    int width() const;
    int height() const;

    // Canvas pixels per design unit. The caller MUST apply this as the base
    // transform of every frame -- scale(uiScale(), uiScale()) -- or nothing
    // will line up with the sizes reported above.
    double uiScale() const;

    // The display's pixels per point: 2 on a Retina display, 1 elsewhere.
    // Changes when the window is dragged onto another monitor.
    double devicePixelRatio() const;

    // The fraction of the display's native resolution the canvas is rendered
    // at, 0.25 to 1. Below 1 the canvas is smaller than the drawable and the
    // host stretches it on the way to the screen. This buys CPU rasterizer
    // time on desktop and native Canvas2D fill-rate in a browser. Only the
    // sharpness moves: uiScale() absorbs the change, so nothing shifts.
    void setRenderScale(double scale);
    double renderScale() const;

    // Design units per point -- per CSS pixel in a page. The inverse of the
    // fit: what a length that is about a FINGER, which is the same size on
    // every screen, has to be multiplied by to be drawn or hit-tested in the
    // design space. 44 points is a fingertip; on a phone in landscape that is
    // about a hundred design units, on an iPad about sixty.
    double unitsPerPoint() const;

    // Draw the canvas with the GPU when the machine has it: natively OpenGL
    // 3.3 (on by default, CPP_CANVAS_GPU=0 turns it off), in a browser WebGL2
    // (on by default, ?canvas-gpu=0 turns it off). Before open() it is the
    // choice open() makes. On an open window it switches at once: natively
    // the window is made again in the same place, in a browser the canvas
    // element is swapped for a fresh one. Either way the canvas() is new, as
    // after a resize. accelerated() says whether the window has the GPU now.
    void setAccelerated(bool on);
    bool accelerated() const;

    // Browser only: draws into a `desynchronized` (low-latency) 2D context,
    // which skips the compositor and can show a frame half drawn -- a
    // flicker -- so it is off unless asked for. The option can only be given
    // to an element's first context, so a change replaces the canvas element
    // with a fresh copy and rebuilds the canvas() on it. That waits for no
    // finger to be down: a touch stays bound to the element it started on,
    // and its end would never be heard from a detached one. Recorded and
    // otherwise ignored natively.
    void setDesynchronized(bool on);

    // Browser only: treats input as possibly synthetic (see input_guard.h). A
    // mouse sample that does not move the way a physical mouse or trackpad
    // can -- a teleport, a click where the pointer never travelled to, a
    // ruler-straight constant-speed line -- lands at a random point on the
    // canvas instead of the one it names, as does a touch a script made; keys
    // pressed faster than a person types are dropped. Off unless asked for:
    // the headless rigs drive the page with exactly that kind of input.
    // Recorded and otherwise ignored natively.
    void setInputGuard(bool on);

    // Browser only: removes elements something else adds to the document after
    // this call -- an extension's overlay, an injected script's panel. What
    // is there already stays; a page that adds its own later passes each one
    // to Module.cppDomOwn(node) before the current task ends. It tidies, it
    // does not prevent: an injected <script> has run by the time it is
    // removed (a Content-Security-Policy is what stops that), and anyone at
    // the console can call cppDomOwn. Off unless asked for. Page-wide.
    void setDomGuard(bool on);
    bool desynchronized() const;

    // The backing store's size, for a caller that has to reason in real
    // pixels. Layout never does.
    int pixelWidth() const;
    int pixelHeight() const;

    // Waits out the remainder of a frame at `targetFps`. Returns the seconds
    // the last frame actually took, so the caller can integrate with real dt.
    double frameDelay(double targetFps);

    double timeSeconds() const;

    // -- input ---------------------------------------------------------------

    bool keyDown(Key k) const;
    bool keyPressed(Key k) const;    ///< went down this frame
    bool keyReleased(Key k) const;   ///< came up this frame
    /// Went down this frame OR was auto-repeated by a held key -- what a text
    /// field's caret and erase keys read, since holding an arrow has to keep
    /// walking the caret. Game logic stays on keyPressed, where a held key is
    /// one press.
    bool keyTyped(Key k) const;

    bool mouseDown(MouseButton b) const;
    bool mousePressed(MouseButton b) const;
    bool mouseReleased(MouseButton b) const;

    float mouseX() const;
    float mouseY() const;
    /// Whether the pointer is currently over the window/canvas. Browser
    /// builds track DOM enter/leave events; desktop builds ask SDL.
    bool pointerInside() const;
    float wheelDelta() const;

    // -- touch ---------------------------------------------------------------
    //
    // A touchscreen is not a mouse with one button, but almost everything in a
    // canvas UI wants it to be: every panel, button and drag in this client is
    // written against mousePressed/mouseDown. So one contact -- the first one
    // down -- is MIRRORED onto the left mouse button, and the rest of the
    // client never learns the difference.
    //
    // The exception is whatever wants the raw stream: an on-screen stick has
    // to track a finger while a second one holds a button, which one mirrored
    // pointer cannot express. Such a control claims its contacts through
    // setTouchClaimHandler below, and a claimed contact is kept out of the
    // mirror entirely -- otherwise dragging the stick would also drag the
    // mouse across the HUD behind it.

    /// Every touch that began, moved or ended since the last pump, in arrival
    /// order. Cleared at each pump, like the other edge state.
    const std::vector<TouchEvent>& touchEvents() const;

    /// The contacts currently down, claimed and mirrored alike.
    const std::vector<TouchPoint>& touches() const;

    /// Whether a finger has ever touched this window. The honest test for "is
    /// this a touch device", where `coarsePointer()` is only the browser's
    /// guess -- but it answers nothing until the player has touched something.
    bool touchSeen() const;

    /// Whether the primary pointing device is a coarse one -- a finger rather
    /// than a mouse. The page's `(pointer: coarse)` media query in a browser,
    /// and false in a desktop window, which is what it is there.
    bool coarsePointer() const;

    /// Consulted the instant a finger lands, with that contact's position in
    /// design units. Returning true keeps it out of the mouse mirror, because
    /// something else owns it.
    ///
    /// It must be a PURE hit test: it is asked once per contact, and the
    /// control that answers still has to act on the event stream itself.
    using TouchClaimHandler = std::function<bool(const TouchPoint&)>;
    void setTouchClaimHandler(TouchClaimHandler handler);

    // -- dragging a list -----------------------------------------------------
    //
    // A list scrolls on the wheel and a finger has no wheel. Worse, a finger
    // dragged across a list is the mouse dragged across it, and the press it
    // lands with has already pressed whatever was under it. So the caller
    // publishes where its scrollable lists are, and a finger that lands in one
    // has its press HELD until it shows what it is: a vertical move is a pan
    // (touchPan(), and nothing is ever pressed), a sideways move or a hold is
    // a press where it landed, and a lift is a tap. See touch_gesture.h.
    //
    // Published at the end of a frame, like the keyboard regions, because the
    // decision is made as the finger lands -- before the next frame has laid
    // anything out.

    /// Where this frame's scrollable lists are, in design units. Only lists
    /// whose content overflows belong here: a finger on one that cannot move
    /// gains nothing from having its press held.
    void setTouchScrollRegions(std::vector<WindowRect> regions);

    /// This frame's list drag. Inactive when no finger is dragging a list and
    /// none is coasting.
    const TouchPan& touchPan() const;

    /// Whether the pointer is where it is because of a list drag, not because
    /// it is pointing at anything: from the moment a finger lands on a list
    /// until it presses, and after a pan until the next finger lands. The
    /// pointer follows the finger but nothing is pressed, so whatever shows
    /// on hover alone (a tooltip) should stay down.
    bool touchScrolling() const;

    /// Whether the pointer was last put where it is by a finger. A finger is
    /// not a hovering pointer: once it lifts, the position it left behind is
    /// where something WAS pressed, not something being pointed at.
    bool pointerIsTouch() const;

    // -- the on-screen keyboard ----------------------------------------------
    //
    // A canvas cannot take keyboard focus, so a phone browser never opens its
    // keyboard for one however many text fields are painted on it. The answer
    // is a real (invisible) <input> that IS focusable: focusing it summons the
    // keyboard, and the keystrokes it produces bubble to the page and reach
    // this window's own key handler exactly as a physical keyboard's do.
    //
    // The focus has to happen inside the touch that asked for it -- a browser
    // refuses to raise the keyboard from a timer or an animation frame -- so
    // the decision cannot wait for the frame that would notice the field was
    // focused. The caller instead publishes where its fields ARE, and the
    // touch handler answers for itself, in the gesture, before the frame runs.
    //
    // Native builds have a real keyboard and ignore all of this.

    /// Where this frame's text fields are, in design units. A touch landing in
    /// one raises the on-screen keyboard; a touch landing outside all of them
    /// dismisses it.
    void setSoftKeyboardRegions(std::vector<WindowRect> regions);

    /// Takes the keyboard away, for a field that was closed by something other
    /// than a touch -- Escape, a send, a panel closing under it.
    void dismissSoftKeyboard();

    /// How much of the bottom of the window the on-screen keyboard covers, in
    /// design units. Zero while it is down, on a floating or split iPad
    /// keyboard (which covers no fixed band), and always natively.
    ///
    /// Mobile browsers lay their keyboard OVER the page instead of resizing
    /// it, so the window keeps its size and simply loses its bottom to the
    /// keyboard -- on a tablet in landscape, half of it. Re-read every pump.
    double softKeyboardOverlap() const;

    /// Slides the frame up by `units` design units, to bring a field the
    /// keyboard would cover into view. The caller draws its frame translated
    /// by -viewLift() (after the uiScale() base transform); the window, for
    /// its part, reports every pointer and touch position from then on in the
    /// coordinates of that translated frame, so a tap lands on what is drawn
    /// under the finger and every hit test above this stays as it was. Zero
    /// -- the default -- is no lift. Negative values are taken as zero.
    void setViewLift(double units);
    double viewLift() const;

    /// UTF-8 typed this frame, for text fields. Distinct from keyPressed:
    /// this is what the keyboard layout produced, not which key was struck.
    const std::string& typedText() const;

    /// Characters to erase from before the caret BEFORE typedText() goes in.
    ///
    /// A phone keyboard does not type keys, it edits text: it composes a word,
    /// swaps it for the suggestion that was tapped, deletes through it. None of
    /// that is a keystroke -- Android reports every one as an "Unidentified"
    /// key -- so the page reads what the keyboard did to the on-screen
    /// keyboard's <input> and hands it over as "take back N, then insert
    /// this". Always zero natively, where every edit IS a keystroke.
    int typedErase() const;

    /// True while a modifier is held, for shortcuts.
    bool shiftHeld() const;
    bool ctrlHeld() const;
    bool altHeld() const;

    /// The Ctrl/Cmd combinations the client wants for itself instead of the
    /// browser: a text editor's Ctrl+S, which a page otherwise answers with
    /// its own Save dialog. Every other combination stays the browser's, which
    /// is what keeps reload and the developer tools working over the canvas.
    ///
    /// Published every frame by whatever holds the keyboard, as the soft
    /// keyboard's regions are, because the keydown it decides arrives between
    /// frames. Natively there is no browser to keep a shortcut from, and this
    /// does nothing.
    void setClaimedShortcuts(std::vector<Key> keys);

    /// The system clipboard's text, for a field's paste. Empty when the
    /// clipboard holds no text at all; the caller still has to filter it,
    /// since what arrives is whatever the user last copied ANYWHERE.
    std::string clipboardText() const;
    void setClipboardText(const std::string& text);

    /// The text a paste asked for THIS frame, empty when nothing was pasted.
    ///
    /// Not the same question as `clipboardText()`, and deliberately not the
    /// same mechanism on the two backends. The desktop reads the clipboard on
    /// Ctrl/Cmd+V, since that keystroke IS the event there. A page may not read
    /// the clipboard on a keystroke without a permission prompt, so the web
    /// build reports what the page's own `paste` event delivered instead --
    /// which needs no prompt and also picks up a paste from the context menu
    /// or a touch keyboard, neither of which is a Ctrl+V at all.
    std::string pastedText() const;

    void setCursorVisible(bool visible);

    // The pointer's shape over this window. Records a request; the shape
    // reaches the OS at the next present(), and only when it differs from the
    // one already showing. That is what lets a frame reset the shape to Arrow
    // and let whatever is under the pointer overrule it, without the cursor
    // flickering between the two.
    void setCursorShape(CursorShape shape);
    void loaderPaint();

    // -- the window itself ---------------------------------------------------
    //
    // Every setter here may be called before open(), which then makes the
    // window that way, or on an open window, which changes at once. Each
    // survives setAccelerated()'s re-creation of the window.

    /// The window's title: the title bar's text natively, the document's
    /// <title> in a browser. open() sets it natively; in a browser the page's
    /// own title stays until this is called.
    void setTitle(const std::string& title);
    const std::string& title() const;

    /// The window's icon -- the taskbar / Dock / alt-tab icon natively, the
    /// page's favicon in a browser. Tightly packed straight-alpha RGBA,
    /// width * height * 4 bytes, copied. 32 x 32 or 64 x 64 suits every
    /// platform. False if the pixels are unusable. (macOS has one icon per
    /// application, not per window: this sets the Dock's.)
    bool setIcon(const std::uint8_t* rgba, int width, int height);
    /// The same, from a canvas's pixels (all of it, at its backing size).
    bool setIcon(const Canvas& image);

    /// Replaces the flags (see WindowFlags). Resizable is the default.
    void setFlags(WindowFlags flags);
    /// Turns one flag (or several) on or off, leaving the rest.
    void setFlag(WindowFlags flag, bool on);
    /// The flags as they are now: Fullscreen, Maximized and Minimized are read
    /// back from the OS (or the page), since the user changes them too.
    WindowFlags flags() const;

    /// Swaps the system title bar for one the window draws (TitleBar::Custom),
    /// identical on Windows, macOS, Linux and in a browser.
    ///
    /// The window goes borderless and the bar is drawn by present() OVER the
    /// top titleBarHeight() design units of the frame -- an inset, like a
    /// phone's notch, not a smaller canvas. A caller lays its content out
    /// below that line (or draws a background under the bar, which is what
    /// the bar's own colour sits on when it is translucent). Dragging the bar
    /// moves the window, double-clicking it maximizes, and the window's edges
    /// still resize it when it is Resizable. Clicks on the bar are the bar's:
    /// they never reach mousePressed(). Hidden while Fullscreen.
    ///
    /// In a browser there is no window to move, minimize or close: the bar
    /// shows the title and one button, which toggles fullscreen.
    void setTitleBar(TitleBar bar);
    TitleBar titleBar() const;
    void setTitleBarStyle(const TitleBarStyle& style);
    const TitleBarStyle& titleBarStyle() const;
    /// How much of the top of the frame the custom title bar covers, in
    /// design units. Zero with the system bar, while fullscreen, and before
    /// open().
    double titleBarHeight() const;

    // -- filling the custom title bar ----------------------------------------
    //
    // The bar is the caller's to fill as much as the window's: tabs, a menu,
    // a search field. The window keeps only its buttons. So that it covers
    // nothing else, give the style a transparent background and showTitle =
    // false, then draw the bar in the frame like the rest of it, inside
    // titleBarArea(). Where the drawing is interactive, say so with
    // setTitleBarRegions(), or a press there drags the window instead of
    // reaching the caller.

    /// The part of the bar that is not the window's buttons, in design units:
    /// the whole bar height, between the buttons and the far edge. Empty
    /// (all zero) whenever titleBarHeight() is zero.
    WindowRect titleBarArea() const;

    /// Where this frame drew interactive things into the bar, in design units
    /// (the frame's own, before any viewLift). A press there is the caller's,
    /// reported through mousePressed() like any other, and does not move the
    /// window; the rest of the bar still drags it, and double-clicking that
    /// rest still maximizes. The window's buttons stay the window's even
    /// under a region. Published each frame, like setTouchScrollRegions: what
    /// was published last is what the next press is judged by.
    void setTitleBarRegions(std::vector<WindowRect> regions);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    bool open_ = false;
};
