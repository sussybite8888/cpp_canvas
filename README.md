# C++ Canvas

A drawing library shaped like the browser's Canvas 2D (`CanvasRenderingContext2D`
and `Path2D`), with one API and three backends:

| Backend | Build | What draws |
|---|---|---|
| **Native** | any C++17 compiler + SDL2 | A software rasterizer with exact-area antialiasing that draws a frame on every core |
| **Web** | emscripten | The page's own `CanvasRenderingContext2D`, fed through a batched op stream |
| **Skia** | emscripten + `-DCPP_CANVAS_SKIA=ON` | Skia's GPU renderer (Ganesh) in WebGL, from a prebuilt static Skia |

The native backend implements the whole HTML canvas drawing model, so the same
program looks the same natively and in a browser: CSS colours, gradients
(linear, radial, conic), patterns, all 26 `globalCompositeOperation` values,
shadows, CSS filters, image smoothing, layers, and kerned text with font
fallback.

## Building

```sh
cmake -S . -B build && cmake --build build
./build/canvas_demo            # writes canvas-demo.ppm
./build/canvas_demo --window   # the interactive demo and stress test
./build/canvas_demo --bench 300 --scene commands --kind circles --count 5000 --gpu 0
                               # frame times for one test, in a hidden window
./build/canvas_tests           # native tests
./build/canvas_bench           # rasterizer benchmark (--nocull to disable culling)
```

SDL2 is the native window and input layer (`brew install sdl2`,
`apt install libsdl2-dev`, or vcpkg's `sdl2`).

Browser build:

```sh
emcmake cmake -S . -B build-web && cmake --build build-web
python3 -m http.server -d build-web 8080   # then open /canvas_demo.html
```

The demo has four scenes: a showcase of the API; *canvas commands*, which
draws N moving items of one kind (rects, circles, lines, paths, text, images,
gradients or a mix); *animated SVG*, which draws N SMIL documents; and the
*playground*, an editor whose text is drawn as you type it. Its panel
switches the scene, the kind, the count (type a number, or use the
presets), the GPU (OpenGL or software natively, WebGL2 or Canvas 2D in a
browser) and culling, live. It shows fps, frame time and the ops each frame
recorded. In a browser the settings stay in the URL
(`?scene=commands&kind=text&count=10000&canvas-gpu=0`). Natively they are
flags (`--scene`, `--kind`, `--count`, `--svg`, `--svgs`, `--gpu`, `--cull`,
`--mode`).

The playground takes either of two things (`?scene=playground&mode=canvas`
or `mode=svg`):

- **Canvas script**: canvas commands in JavaScript, by the browser's names
  (`ctx.fillStyle = "red"; ctx.arc(...)`, gradients, `new Path2D(d)`, text),
  run every frame on a 640 x 480 canvas with `t` as the time in seconds and
  `mouseX`/`mouseY` as the pointer. The language is a small JavaScript subset
  (variables, functions and arrow functions, loops, template strings,
  arrays, objects, `Math`, `console.log`), interpreted by
  [demo/script.h](demo/script.h). Errors show with their line.
- **SVG**: a document compiled by `SvgDocument`, animations running.

Each has examples to start from. In a browser the text is kept in
localStorage. Click the code to edit it; while the editor has the keyboard
the demo's hotkeys type instead, and Escape gives them back.

Skia build: `emcmake cmake -S . -B build-skia -DCPP_CANVAS_SKIA=ON
-DCPP_CANVAS_SKIA_DIR=<rust-skia wasm32-unknown-emscripten 0.153.3 binaries>`.
The configure step downloads the matching Skia headers once.

The library is the `cpp_canvas` CMake target. Its sources are `canvas.cpp`
(or `canvas_skia.cpp`), `font.cpp`, `svg.cpp`, `window.cpp` and
`touch_gesture.cpp`. Everything under `detail/` is private and is included by
those files, so a project that compiles the library from its sources
directly does not need to list it.

## Deferred drawing and culling

On the native and web backends, draw calls are **recorded**, not executed when
they are made. When a canvas is flushed, its recording is **culled** and then
executed. A canvas is flushed by `Window::present()`, `flush()`,
`getImageData()`, `savePPM()`, or by a canvas that draws from it. In the
browser, anything still buffered is also flushed automatically before the next
paint.

In the browser, every canvas records into one shared buffer, as florr.io_clone's
backend did. It holds one canvas's calls at a time: when another canvas starts
drawing, the one holding the buffer is flushed first. A canvas therefore costs
no buffer memory of its own, however many small canvases an app bakes.

Culling walks the recording backwards and keeps a one-bit-per-pixel map of
what later draws are certain to overwrite. A draw whose whole bounding box is
already covered is dropped before it costs anything. Its state changes still
apply, and so does the path it built if a later draw uses that path. These
draws count as overwriting their pixels:

- `clear()`, `reset()` and `putImageData()` replace pixels whatever was there.
- `clearRect()` clears its rectangle.
- An opaque fill of a rectangle, a rounded rectangle or a full circle counts
  for its interior. It must be drawn with `source-over`, global alpha 1, no
  filter and an axis-aligned transform. The paint can be a solid colour, an
  opaque gradient or an opaque repeating pattern.
- An opaque image counts for its destination rectangle.

Every draw's box includes its shadow, its filter's spread, and its stroke's
reach, and is cut to the clip. Composite operations that reach outside the
shape, such as `copy` or `source-in`, cover the whole clip. **Culling never
changes a pixel**: the tests render every conformance scene with culling on
and off and require identical output on both backends.

```cpp
canvas.setCulling(false);                        // per canvas, e.g. for profiling
CanvasFrameStats s = canvasTakeFrameStats();     // ops recorded, culled, flush time
```

On the native backend, the surviving draws are executed **in parallel**. The
canvas is cut into horizontal bands, and each core takes a band at a time and
runs every draw that reaches it, in order. A draw's rows do not depend on one
another, so this gives exactly the pixels that running the draws one after
another would. A frame of hundreds of small draws keeps every core busy
without handing work out once per draw. Some draws run on their own, between
the banded runs, with their rows split across the cores instead:

- draws with a shadow, a filter or a composite operation other than
  `source-over`, which are rendered into a layer first;
- draws that read the canvas they are drawn on;
- text drawn from outlines (rotated, skewed, stroked, or larger than 192 px);
- long paths that cross many bands, which are cheaper to flatten and stroke
  once than once per band.

The tests compare a frame flushed at once with the same frame flushed after
every draw.

A draw that reads another canvas, such as `drawCanvas()` or
`createPattern()`, sees that canvas as it was when the call was made. On the
native backend the library tracks this dependency: a source canvas with
nothing pending does not flush the canvases drawing from it, so drawing one
sprite canvas hundreds of times stays a single batch, and a source that is
about to change hands each canvas still waiting to draw it a copy of its
pixels (up to 1M pixels a source, 64 MB a batch; past that it flushes them)
rather than flushing them, so a scratch canvas redrawn for every sprite does
not split the frame into hundreds of flushes. In the browser the shared buffer keeps every call in order by itself,
and a canvas is never destroyed while a buffered call still reads it; its
browser surface is then kept (up to 64 surfaces, 4M pixels) and resized for
the next canvas made, since apps that make and drop scratch canvases every
frame otherwise pay for a new surface and context each time. `drawImage()` with
raw pixels copies them, or keeps one copy per `cacheKey`, so the caller's
buffer can be reused straight away.

## Drawing with the GPU (native)

A native `Window` draws its canvas with the GPU when the machine has OpenGL
3.3. It is on by default. `CPP_CANVAS_GPU=0`, or `setAccelerated(false)`
before `open()`, turns it off, and `accelerated()` says whether the open
window got it. Without OpenGL the window falls back to the software path.
The approach is florrcustom's cp6 renderer: every shape is one instanced
quad, and a fragment shader works out how much of each pixel it covers. The
geometry is still this library's: paths are flattened, and strokes outlined
(joins, caps, dashes), by the code the rasterizer uses.

- **What the GPU draws:**
  - Fills and strokes in solid colours and linear, radial and conic
    gradients.
  - Images, sprites, tinted sprites, `blitDevice`, `putImageData`,
    `multiplyDevice`/`darkenDevice` and `clearRect`.
  - Text from glyph masks.
  - Rectangle and path clips.
- **Coverage:**
  - Fills use the rasterizer's exact area coverage. They are cut into
    16-pixel tiles, each listing only the edges that cross it. A tile where
    pieces of a path overlap is sampled on 8 lines instead.
  - Small convex and simple polygons, and whole circles, are covered by
    distance from their outline in one quad each.
  - Strokes that keep circles circular are covered by distance from their
    centre line, as cp6 does. Miter joins and square caps add small wedges.
- **Order:** fully covered opaque pieces are drawn first, with depth, so the
  GPU skips whatever a later opaque piece hides.
- **What it does not draw:**
  - Patterns, shadows and filters.
  - Composite operations other than source-over.
  - Text drawn from outlines.
  - Layers.

  Those draws run in the software rasterizer on a copy of the region they
  touch. A batch with many of them, or covering more than half the canvas,
  runs wholly in software.
- **Reading back:** the window canvas's pixels live in a texture. Anything
  that reads them (`getImageData()`, `pixelData()`, drawing this canvas onto
  another) reads them back first.
- **Accuracy:** `tools/gpu_check/run.sh` draws `tests/scenes.cpp` both ways.
  The GPU matches the software renderer
  to within 1/255 mean in every scene.
  - Distance coverage differs from area coverage at a few edge pixels: up
    to 30 levels on round caps and joins, more at sharp miter tips and the
    corners of 1-pixel rectangle strokes (a handful of pixels per scene).
  - A whole florr.io_clone frame differs by 0.06/255 mean.
- **Speed (Apple M2):**
  - 300 florr mobs: 14–17 ms a frame on one core, against 23–28 ms in
    software on eight.
  - 8,000 rotated sprites: 39 ms against 270 ms.
- Apps that keep their own GL context can call `canvasAttachGpu()` on any
  canvas.

## Drawing with the GPU (web)

In the browser, a canvas on a page element draws with WebGL2 when the
browser has it. It is on by default. `?canvas-gpu=0` in the page URL, or
`Module.cppCanvasGpu = false` before the module starts, turns it off.
It needs the program linked with `-sMAX_WEBGL_VERSION=2` (cpp_canvas's
CMake target adds it). A program built from the sources without that flag
draws with the browser's 2D canvas.

Virtual canvases still use the browser's 2D canvas. A virtual canvas read
back with `getImageData` a third time moves to a surface the browser keeps
for reading (`willReadFrequently`). Its pixels are kept, and a read no
longer waits for the GPU.

- **How it draws:** as cp6 does, and with its approximations.
  - The current path is built in device space as it is made. Arcs and curves
    are flattened then.
  - A fill, its stroke, or both are one quad. The shader finds the winding
    and the distance to the outline at each pixel. Joins are round.
  - A path drawn as one whole circle is a circle primitive.
  - A Path2D is flattened once and found again by its identity and
    revision. Its stroke straight after its fill joins the fill's quad.
  - From its second frame on, a Path2D is kept on the GPU in its own
    coordinates, already cut into bands. Each draw under translation,
    rotation and uniform scale is then one instance carrying the transform,
    with no work per point. Under other transforms its points are
    transformed into the GPU's buffer at each draw.
  - Paths taller than 32 pixels are cut into 16-row bands, each with only the
    segments near it. A big current path built the same way each frame
    (`beginPath`, arcs, `fill` under a transform) is recognised by its shape
    and drawn from kept bands too.
  - Kept paths use at most 16 MB. When that fills, they are dropped and
    re-kept as they are drawn again.
  - Up to four clips are tested per pixel (paths, exact circles). Beyond
    four, the clips become a mask.
  - Large rects and circles use a small shader of their own, other rects,
    circles and paths a second one, and images and text a third. Where
    small shapes of different kinds take turns (fewer than 8 of a kind in a
    row), they share one draw call through the general shader.
  - Gradients are drawn on the GPU. A gradient's colour ramp is built once
    per distinct set of stops and shared, so a gradient made anew for each
    draw costs about what a colour does. The page's own `CanvasGradient` is
    made only if a call that needs it reaches the 2D canvas.
  - Text, filled or stroked, is drawn once per run into an atlas, at the
    scale of its transform, and placed through that transform. A run
    already in the atlas is found without a call into JavaScript. New runs
    are drawn into a 2D canvas that mirrors the rows being filled, and
    reach the GPU in one upload per batch. The atlas is one channel and
    2048 pixels wide, and 2048 tall. If it overflows in two frames running,
    it doubles in height, up to 8192 (16 MB).
  - Images are kept premultiplied and filtered by the GPU's sampler.
  - The shapes recorded in a frame go to the GPU in a texture the vertex
    shader reads. Each draw call sets only where its run starts: setting
    up vertex attributes per draw costs the browser far more.
- **What it hands to the browser's 2D canvas:** patterns, shadows, filters,
  composite operations other than source-over, dashed `strokeText`, remote
  images and layers. These are replayed on a hidden 2D canvas. The whole canvas is
  copied there and back for each one, so a frame that has any of them is
  slower than without the GPU.
- **Accuracy:** the conformance scenes match Chrome's 2D canvas to within
  3/255 mean. Miter joins drawn round are the largest difference.
- **Speed (Apple M2, Chrome, main-thread time per frame):** each row's
  columns were measured in alternating runs on a machine with other work
  running, so the times are higher than on an idle one. Compare within a row.

  | Scene | GPU | cp6 | Browser 2D canvas |
  |---|---|---|---|
  | 400 each of circles, stars, polylines | 1.36 ms | 1.09 ms | — |
  | 1,500 of each | 2.93 ms | 2.54 ms | — |
  | 300 florr mobs | 2.2–2.6 ms | — | 3.7–3.8 ms |

  On an idle machine the first row was 0.44 ms on the GPU against 1.7 ms
  on the browser's 2D canvas. The florr crowd holds 60 fps both ways. Its
  large translucent glows keep the GPU close to its frame budget.

  Most of the gap to cp6 is circles. cp6's bench draws one with a single
  `circle()` call; a canvas takes three setters, `beginPath`, `arc`, `fill`
  and `stroke`. Stars cost about the same in both, and polylines are faster
  here.

## Rendering errors

A rendering error is shown in the application's own frame, not only logged. These are the errors:

- a drawing call the page threw on (it is skipped, and the calls after it run)
- a GPU shader that would not compile or link (the canvas then draws without the GPU)
- a lost WebGL context on a GPU element canvas (`Window` rebuilds the canvas on a fresh element)
- a canvas the page could give no 2D context

`Window::present()` paints them in a red banner at the top left of every frame it shows, natively and in a browser alike. The banner is drawn with the canvas itself, so it appears even when the page's DOM is not the app's to change. Each distinct message is listed once, with a count of its repeats, and is logged the first time it happens (stderr natively, `console.error` on the web).

The page falls back to a `<div>` over the canvas only when the canvas can show nothing: it has no 2D context, or there is no context at all under Skia.

- `canvasReportError(message)` adds an app's own errors.
- `canvasErrors()` lists the errors, and `canvasClearErrors()` empties the list.
- `canvasDrawErrors(canvas, scale)` paints the banner, for an app that presents a canvas without `Window`.
- `canvasShowErrors(false)` keeps errors in the log only.

## The window: title, icon, flags and title bar

```cpp
Window window;
window.setIcon(iconCanvas);                       // or setIcon(rgba, w, h)
window.setFlags(WindowFlags::Resizable | WindowFlags::AlwaysOnTop);
window.setTitleBar(TitleBar::Custom);             // the same bar everywhere
window.open(1280, 720, "My app", error);
window.setTitle("My app - untitled");             // any time
window.setFlag(WindowFlags::Fullscreen, true);    // any time
```

Each of these can be called before `open()`, which then makes the window
that way, or on an open window, which changes at once. They all survive
`setAccelerated()` making the window again.

- `setTitle()` sets the title bar's text natively, and the document's
  `<title>` in a browser.
- `setIcon()` sets the taskbar, Dock and alt-tab icon natively (on macOS the
  Dock icon is the app's). In a browser it sets the page's favicon, as a PNG
  data URL on its `<link rel="icon">`.
- `WindowFlags` are `Resizable` (the default), `Borderless`, `AlwaysOnTop`,
  `Fullscreen` (natively a desktop-sized borderless window, with no mode
  change), `Maximized` and `Minimized`. `flags()` reads the last three back
  from the OS, because the user changes them too. In a browser only
  `Fullscreen` does anything: the whole page goes fullscreen, and the browser
  allows that only shortly after a click or a key press.
- `TitleBar::Custom` replaces the system title bar with one the window draws
  itself: the icon, the title, and minimize, maximize and close buttons. By
  default it imitates the host's own bar: traffic lights on macOS, Windows 11
  on Windows, Breeze under KDE Plasma and Adwaita on other Linux desktops
  (from `XDG_CURRENT_DESKTOP`), and Windows 1.01's in a browser, whose
  tiled windows suit a page that fills its tab: a black-ruled blue bar, the title
  white on black, the system box at the left and the zoom box (fullscreen)
  at the right. A `TitleBarStyle` made from a `TitleBarLook` (`Host`,
  `Windows1`, `Windows10`, `Windows11`, `MacOS`, `Gnome`, `Kde`, dark or
  light) starts from that
  look's height, colours, font and layout, and the program changes any of
  them: whether the title is centred, which side the buttons are on, and so
  on. The window goes borderless.
  Dragging the bar moves the window and double-clicking it maximizes. The
  edges still resize a `Resizable` window, because the OS handles both
  through SDL's hit test. The bar is drawn by `present()` *over* the top of
  the frame, so it covers `titleBarHeight()` design units there; lay
  content out below that. Clicks on the bar never reach `mousePressed()`. It
  is hidden while fullscreen. In a browser there is no window to move,
  minimize or close, so the bar's one button toggles fullscreen.

The custom bar can be the app's to fill, for tabs, a menu or a search
field. The window then keeps only its buttons:

```cpp
TitleBarStyle style;                    // or TitleBarStyle(TitleBarLook::MacOS)
style.height = 38;
style.background = Color{0, 0, 0, 0};   // transparent: the frame paints the bar
style.showTitle = false;
window.setTitleBarStyle(style);

// each frame, after drawing the strip and the tabs in window.titleBarArea():
window.setTitleBarRegions(tabRects);    // presses there are the app's
```

`titleBarArea()` is the part of the bar the buttons leave, in design units.
`setTitleBarRegions()` publishes, each frame, where the app drew something
interactive. A press there reaches `mousePressed()` and does not move the
window. The rest of the bar still drags the window and double-click
maximizes, and the window's buttons stay the window's.

The demo takes these as flags (`--titlebar custom`, `--look
windows1|windows10|windows11|macos|gnome|kde`, `--light`, `--tabs`,
`--buttons-left`, `--buttons-right`, `--title-left`, `--borderless`, `--on-top`,
`--fullscreen`, `--maximized`, `--fixed`) or as query parameters in a
browser (`?titlebar=custom&tabs=1`). `--tabs` turns the demo's scenes into
tabs in the bar.

## API beyond the original

- **Styles**
  - `setFillStyle` and `setStrokeStyle` accept any CSS Color 4 string, a
    `CanvasGradient` from `createLinearGradient`, `createRadialGradient` or
    `createConicGradient`, or a `CanvasPattern` from `createPattern(canvas |
    rgba, repetition)`.
  - Shadows: `setShadow(color, blur, dx, dy)`.
  - Filters: `setFilter("blur(2px) drop-shadow(...) grayscale(1)")`.
  - Composite operations: `setGlobalCompositeOperation(...)` takes all 26
    values.
- **Paths**
  - `roundRect(x, y, w, h, {radii...})` takes per-corner, elliptical radii.
  - `Path2D("M0 0 L10 10 Z")` parses SVG path data.
  - `addPath(path, transform)` appends a transformed copy.
  - `arcTo` now draws the true tangent arc.
  - Hit testing: `isPointInPath(path, …)` and `isPointInStroke(…)`.
- **Text**
  - `setFont` takes the full CSS font shorthand: style, weight, stretch, size
    in any unit, and a family list. Faces are TrueType or CFF.
  - Text is kerned the way Chrome kerns it. Characters a face lacks fall back
    to the next family, then to system faces.
  - `measureTextMetrics()` returns a full `TextMetrics`.
  - `setLetterSpacing()`, `setWordSpacing()` and `setFontKerning()`.
  - `strokeText` draws outlines.
  - `canvasRegisterFont()` makes a font file usable on every backend.
- **Images**
  - `drawImage` works under any transform, with bilinear smoothing ("low"),
    area-averaged minification ("medium" or "high"), or nearest-neighbour
    sampling. With a source rectangle, filtering may read neighbouring pixels
    of the source image, as the spec says.
  - `drawCanvas` works under any transform too. Natively, a canvas drawn
    scaled takes the nearest texel under each pixel, as florr.io_clone's copy
    does, whatever `imageSmoothingEnabled` says. In the browser it is smoothed
    as the context says.
  - `drawImage` also has a nine-argument (source-rectangle) form.
  - Image pyramids are supported.
  - `putImageData` takes a dirty rectangle and replaces pixels.
- **Layers:** `beginLayer()` and `endLayer()` draw a group that is
  composited once with the alpha, composite operation, filter and shadow that
  were current when the layer began.
- **Other:** `getTransform()`, `setTransform(matrix)`, `getLineDash()`,
  `parseCssColor()`, and `pixelData()` (native: the pixels without a copy).
- **Window:** a window with HiDPI support, a design-size coordinate space,
  touch with list-scroll gestures, the on-screen keyboard (web), clipboard,
  cursor shapes, an input guard, and its title, icon, flags and a
  cross-platform custom title bar (see above). The same class works natively (SDL) and
  in the browser.
- **Web:** GPU-context loss recovery (`canvasCheckContexts()`) and remote
  images (`canvasRequestRemoteImage()`).

## Behaviour changes from the previous version

These changes bring the native backend in line with the HTML spec and Chrome:

- `putImageData` replaces pixels; it used to blend them.
- `reset()` clears the pixels and the path.
- `clearRect` is not antialiased (edges round half up), as in Chrome.
- Setters ignore invalid values instead of clamping them. This covers
  `globalAlpha` outside [0, 1], a line width ≤ 0, a negative or non-finite
  dash, and a bad colour, font or filter string.
- Text baselines snap to whole device pixels, and text is kerned (except
  across spaces, as Chrome does).
- `lineTo` after `closePath()` starts at the closed subpath's start. A lone
  `moveTo` is not stroked.
- The web backend's `clear(Color)` replaces pixels, as the native one always
  did.

## Accuracy and speed

`tools/conformance/run.sh` draws 23 scenes twice. One copy is drawn by the
native backend; the other is built for the web and drawn by headless
Chrome's own canvas. The script then compares each pair and checks that
culling on and off give identical pixels on both backends.

Measured with that script:

- **Shapes, strokes, images and effects:** within 1/255 mean difference of
  Chrome in every scene. Colour filters and composite operations agree to
  within 1–2 levels.
- **Text:** within 4/255. The glyph outlines and layout are the same; text
  widths match Chrome to 1/64 px. The remaining difference is the
  antialiasing of glyph edges. Glyph coverage follows a ramp that depends on
  the text's luminance, calibrated so that the ink of dark text on light and
  light text on dark is within a few percent of Chrome's.

Antialiasing is exact area coverage. Measured against 64×64 supersampled
ground truth, the error is within 0.006. Rows dense enough to be cheaper to
sample use 8 samples per pixel, and the error there stays under 0.05. The
previous scan converter's error was up to 0.27.

`canvas_bench` covers 12 scenes at 1280×720. The times below are native, in
ms, measured on an Apple M2 (4 performance and 4 efficiency cores). The four
configurations were run interleaved, best of three each:

| scene | previous version | florr.io_clone's copy | this, culling off | this, culling on |
|---|---|---|---|---|
| full-screen opaque rects ×20 | 93.3 | 4.96 | 0.29 | 0.07 |
| 1000 small rects | 6.42 | 3.54 | 0.38 | 0.42 |
| 500 circles | 14.0 | 7.84 | 1.53 | 1.52 |
| 300 stroked circles | 30.3 | 18.6 | 1.90 | 1.90 |
| 2000-point jagged polyline | 10.7 | 2.01 | 1.40 | 1.39 |
| 200 Bézier shapes, filled and stroked | 25.3 | 19.7 | 3.49 | 3.49 |
| 40 lines of text | 12.8 | 4.94 | 0.41 | 0.42 |
| 200 sprites at 1:1 | 15.5 | 4.55 | 0.53 | 0.52 |
| 200 scaled sprites | 5.94 | 1.69 | 1.10 | 1.10 |
| clipped full-screen fills | 65.7 | 8.40 | 0.77 | 0.33 |
| translucent full-screen fills | 46.7 | 7.90 | 1.81 | 1.81 |
| game frame under an opaque menu | 33.1 | 9.68 | 1.26 | 0.15 |
| **total** | **360** | **93.8** | **14.8** | **13.1** |

Every scene is faster than in florr.io_clone's copy, with culling on or off.
Scaled sprites are sampled the way florr's copy samples them, one texel per
pixel. Rows of the jagged polyline that are too busy for exact coverage take 8
samples per pixel here, where florr's copy takes 5.

Where the time went:

- A flush runs its draws in parallel bands (see
  [Deferred drawing and culling](#deferred-drawing-and-culling)). A single
  large draw has its rows split across the cores.
- Rows are emitted as constant-coverage runs, so a shape's interior costs one
  call per row.
- Rows too busy for exact coverage keep their edges in order from one sample
  line to the next instead of sorting every line.
- Culling checks a draw against the largest rectangle known to be covered
  before it walks the bitmap.
- A scaled sprite is sampled and blended in one pass: a transparent texel is
  skipped and an opaque one copied. A filtered image is one pass too: four
  opaque texels are filtered two channels per multiply, and four transparent
  ones are skipped.
- Blending uses integer arithmetic. When a fractional global alpha is
  involved it uses 16 bits, so stacked translucent layers do not drift.
- Pixel-aligned rectangle clips need no mask.
- Glyphs are rasterized once per size and subpixel phase, then blended from a
  cache.
- Opaque image texels are copied in runs.
- Smooth stretches of a stroke become one ribbon contour; a stroked circle is
  two rings rather than hundreds of overlapping pieces.
- `Window::present()` uploads the canvas without copying it (software
  path), or shows the GPU canvas's texture with nothing to upload.

## SVG

`SvgDocument::fromString()` and `fromFile()` parse a document once into
retained `Path2D` geometry. `render()` and `renderFitted()` evaluate its SMIL
animations at the given time and draw it with ordinary `Canvas` calls. Both
backends draw it the same way.

The compiler supports:

- **Shapes and paths:** basic shapes, every path command, `use`, `clipPath`,
  `transform` and `transform-origin`.
- **Styling:** presentation attributes, inline style, and `<style>` rules for
  element, class and id selectors.
- **Images:** embedded PNG images.
- **SMIL:** `animate`, `animateTransform` and `set`.

`svgPathData(d)` parses a single path string; `Path2D(d)` does the same.

## Files

- **`canvas.h`, `canvas.cpp`:** the API, and the native and web backends.
  - `detail/soft*.h` holds the native internals: the drawing model,
    shaders, the display list and culling.
  - `detail/gpu.h` holds the GPU path, native and WebGL2: the OpenGL calls,
    shaders, tiling and the hand-over to the rasterizer for what it does
    not draw.
  - `detail/webgpu.h` holds the browser's GPU canvas: the path built in
    device space, clips, text and images, and the replays onto a hidden 2D
    canvas.
  - `detail/raster.h` holds the scan converter and thread pool.
  - `detail/web*.h` holds the browser backend: the op stream, culling and
    page-side JavaScript.
  - `detail/geometry.h` holds flattening, stroking and hit testing.
  - `detail/css.h` holds the CSS colour, font and filter parsers.
  - `detail/effects.h` holds blur, colour filters and compositing.
- **`canvas_skia.cpp`:** the Skia backend.
- **`font.h`, `font.cpp`:** a TrueType/CFF reader. It provides kerning (GPOS,
  `kern`, `kerx`), metrics that match Chrome, TTC faces, and style matching.
- **`svg.h`, `svg.cpp`:** the SVG compiler.
- **`window.h`, `window.cpp`, `touch_gesture.*`, `input_guard.h`:** the
  window and input layer.
- **`tests/`:** native tests, the conformance scenes and the benchmark.
- **`tools/conformance/`:** the comparison against Chrome.
- **`tools/gpu_check/`:** the comparison of the GPU path against the
  software renderer.

Painting is single-threaded per process. Draw from one thread, as in a
browser; the library spreads each flush across the cores itself.
