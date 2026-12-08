# Qt Quick spike (`sumi-qt/`)

A spike for the roadmap item "Rewrite in Qt Quick with Material Expressive UI" (Hiki page
`01a250ac-e1b1-711e-981f-79becdf090d1`). The question it answers: can the existing C++ core keep
drawing and handling the pen inside a Qt Quick window, with QML chrome on top, so that a parallel Qt
frontend can grow to parity while the ugui app keeps shipping? Scope agreed with the user: canvas, pen
input and one M3E floating toolbar; no mobile build. Branch `qt-spike`.

**Result: yes.** On Linux (Qt 6.12, OpenGL RHI) the core renders the document into Qt's frame, mouse
strokes, highlighter, eraser (with Switch Back), undo/redo (toolbar and keyboard), wheel scroll and
Ctrl+wheel zoom all work, and the QML toolbar follows tool changes the core makes on its own.

## Build and run

```
cd syncscribble
../tools/build-gate.sh make QT_HOST=1 DEBUG=1 USE_SYSTEM_SDL=1 PDF_IMPORT=0 -j8 corelib   # -> QtHostDebug/libsumicore.a
cmake -S ../sumi-qt -B ../sumi-qt/build && cmake --build ../sumi-qt/build
AGENT_DISPLAY_APP=/path/to/wrapper.sh ../tools/agent-display.sh run -- --library=/some/scratch/lib
```

- `QT_HOST=1` builds every core object (ugui included) with `SUMI_QT_HOST=1` into
  `QtHost[Debug]/libsumicore.a`; `corelib` renames the Linux `main` (in `linuxtablet.c`) so Qt's wins.
  LTO and sanitizers are off for it.
- `AGENT_DISPLAY_APP` (new in `agent-display.sh`) runs any binary in the agent display; the wrapper
  should `exec` SumiQt so `stop` reaps it, and set `QT_FORCE_STDERR_LOGGING=1` - **Qt logs to journald
  otherwise**, and a QML load error then looks like a silent exit 1.
- **Run it as `QT_QPA_PLATFORM=xcb` in the agent display**: keys arrive through cage's Xwayland only
  (see agent-display.md), so a native Wayland Qt window never sees `key ctrl+z`. The first pointer
  press after an xcb launch was dropped once (window activation); click something harmless first.
- `scroll` must be given `X Y` (`scroll 640 400 3`): the virtual pointer from a separate `move` is gone
  by then.

## Architecture

```
Qt Quick window (OpenGL RHI, QSG_RENDER_LOOP=basic)
 ├─ SumiCanvas (QQuickItem, fills the window) ── beforeRenderPassRecording ─┐
 │     QTimer 8 ms ─ SumiHost::pumpEvents()  (SDL timers/user events → SvgGui)  │
 │     pointer/tablet/wheel → SumiHost::pointer()/wheel()                    │
 └─ QML: FloatingToolbar, Shortcuts                                         ▼
                         libsumicore.a: Application::hostRender() → ScribbleArea::doPaintEvent()
                         into nanovg's own FBO, blitted onto Qt's framebuffer, QML drawn on top
```

- **`syncscribble/qthost/qthost_api.h` is the only header the Qt side includes**, plain types only.
  The core is built with `-fno-rtti -fno-exceptions` and its own defines; Qt with neither, so no core
  header may cross. Add an API function rather than including `scribbleapp.h` in `sumi-qt/`.
- **Single-threaded render loop.** The core is not thread safe; `QSG_RENDER_LOOP=basic` keeps the
  render callback on the GUI thread, where input and timers also run.
- **No SDL window.** SDL is initialized for EVENTS|TIMER only, because `SvgGui` timers post SDL user
  events. Anything that asks SDL about a window or display gets nothing - see the traps below.
- **Input becomes the SDL finger events ScribbleInput already parses** (`Application::hostPointer`):
  `touchId` = `PenPointerPen`/`PenPointerEraser`/`SDL_TOUCH_MOUSEID`, `fingerId` = button mask, then
  `scribbleInput->sdlEvent()` and `doRefresh()`. It bypasses `SvgGui` and `ScribbleWidget` entirely.
- **Tablet events need a window event filter**: Qt Quick items receive only synthesized mouse events
  (no pressure). The filter forwards a tablet event to the core only if the canvas is the topmost item
  with accepted buttons at that point (`topmostInputItem()`), so the pen still works the toolbar.
- **Scale**: `setupUIScale()` has a host branch with `paintScale = devicePixelRatio`, `inputScale = 1`;
  the canvas works in Qt's logical px.
- **Wheel units**: the core's wheel math expects SvgGui's 120 per notch (`svggui.cpp` rescales SDL's);
  `hostWheel()` takes notches and multiplies. Getting this wrong makes scroll and zoom look dead
  (one notch moved the view a third of a px).
- **Tool state flows back**: the core changes tool by itself (Switch Back after an erase, pen buttons),
  so `SumiCanvas::syncFromCore()` reads tool and colour back after every input and pump.
- **Modal ugui dialogs are skipped** in host builds: `ScribbleApp::messageBox()` returns `""` and
  `Application::execDialog()` returns `CANCELLED`, each logged as `Qt host: ... skipped`. The startup
  page-size prompt therefore falls back to the locale default. That log line is the to-do list of
  dialogs needing a QML version.
- `SvgGui::headless` (ugui, **not yet in the `sumi` fork**) lets the first window be shown without an
  SDL window.

## Toolbar (`sumi-qt/qml/`): Hiki's floating toolbar

The look is **Hiki's formatting bar** (user decision; Hiki repo `hiki/docs/ui-formatting-bar.md`,
`editor/FormattingBar.kt`), not a connected button group inside one container:

- **Connected (segmented) surfaces**, the user's term for separate surfaces joined like segmented
  buttons or segmented lists - never one container with tiles or dividers inside. Here: M3 Expressive
  floating toolbars (`ToolbarSegment.qml`): tools and
  history side by side, 2 px apart; where two meet the corners are 8 (12 while that toolbar is hovered),
  elsewhere full. 48 high (M3 says 64, Hiki's deliberate deviation), 8 leading/trailing, 4 between buttons,
  elevation shadow. Whether tools and history should be split at all is still open (the user: debatable).
- **The segmentation runs vertically too**: tapping the selected pen or highlighter again opens the quick
  settings as a toolbar stacked on top of both, as wide as the bar, its bottom corners and the bar's top
  corners inner. Any non-draw tool closes it. It holds the pen toolbar's swatch row
  (`SumiHost::penSwatches`, `PenToolbar::hostSwatch` - in the marker's variants while the marker is in hand).
- **Buttons** (`BarButton.qml`): 40, no container, round fill in the selected colors when selected, flat
  state layer (8 % hover, 10 % press); a press springs 12 wider (corners 20 -> 14), held at least 120 ms.

**Colors are Material 3 roles from the start** (user decision 2026-12-08): `MaterialColors`
(`materialcolors.h/.cpp`, a C++ QML singleton) generates every role of a `DynamicScheme` with Google's
material-color-utilities (submodule `material-color-utilities/`, C++ port, **2021 color spec** - the C++
port has no 2025 spec; that port is the separate low-priority roadmap item, and it changes values, not
role names). Inputs: seed (Sumi's accent `#2EA3CF` until the seed is decided), dark (true; not yet tied
to the core's uiTheme), variant (TonalSpot), contrast (0). `Tokens.qml` holds every size and maps each
component color onto a role, Hiki's way: vibrant (default) = `tertiaryContainer` bar with `tertiary`
selected, standard = `surfaceContainerLow` with `tertiaryContainer` selected. No hex value in QML.

- The library builds as the `materialcolor` static target: cam, contrast, dislike, dynamiccolor,
  palettes, scheme, temperature, plus `quantize/lab.cc` (LabFromInt). `utils.cc` includes **abseil** for one
  call (`HexFromArgb`); `sumi-qt/absl-shim/` provides exactly that, on the target's include path only, so
  no platform needs abseil. Arch has abseil headers in `/usr/include` - the shim wins because `-I` comes
  first; `g++ -H` on `utils.cc` shows which one is used. `temperature_cache.h` lacks
  `#include <optional>` upstream, so the target force-includes it instead of patching the submodule.
- The "on" roles keep their Material names on the C++ side: QML **reads** a C++ property called `onX`
  fine; only a property **declared** in QML with that name is taken for a signal handler (and fails to
  load), which is why QML-side tokens are named `iconX`.

Icons are the app's own SVGs from `scribbleres/icons`, recoloured by `iconprovider.cpp`
(`image://icon/<name>?<rrggbb>`).

## Traps found

- **Uninitialized `SDL_Rect` in `getScreenPageDims()`** with no video subsystem gave a garbage page
  height and an endless loop in `Page::generateRuleLayer()`. Zeroed now, and the host passes the
  screen size. Any other `SDL_GetDisplay*`/`SDL_GetWindow*` caller is a candidate for the same bug
  (`svggui.cpp` touch path calls `SDL_GetWindowSize`).
- A QML `Shortcut` listing `StandardKey.Redo` plus `"Ctrl+Shift+Z"` fires nothing: on Linux the
  standard key already contains it, and a duplicate is ambiguous.
- A debug core crashes on purpose on a failed `ASSERT`; ptrace attach is blocked here, so launch under
  gdb inside the display to get a stack.

## Not done / limits

- Pen pressure is wired (`QTabletEvent` → `SOURCE_PEN` with pressure) but **untested**: the agent
  display has no tablet. Touch and multitouch are not forwarded at all.
- The whole canvas is redrawn on every Qt frame; the ugui app only redraws dirty areas.
- The canvas must fill the window (`screenOrigin` is 0); modifiers from `SDL_GetModState()` are 0.
- No MuPDF (`PDF_IMPORT=0`), light theme not wired, icons read from the source tree, no mobile build.

## Migration path, if Qt is chosen

1. Put `SvgGui::headless` in the ugui fork; make `QT_HOST` a real build (release, LTO, MuPDF).
2. Grow `qthost_api.h` one feature at a time; replace each skipped dialog with QML as the log shows.
3. Move core state the UI needs (pen list, page count, document list) behind the API, not into QML.
4. Android/iOS: Qt for Android/iOS with the same RHI path, then the pen/touch mapping per platform.
5. Drop ugui from the core library only at parity; until then both frontends link the same core.
