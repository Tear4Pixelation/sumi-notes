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
make mupdf-submodules     # once: mupdf and the five of its submodules that are built
make QT_HOST=1 DEBUG=1 USE_SYSTEM_SDL=1 -j8 corelib   # -> QtHostDebug/libsumicore.a (agents: through Hashiru's run_job)
cmake -S ../sumi-qt -B ../sumi-qt/build && cmake --build ../sumi-qt/build
AGENT_DISPLAY_APP=/path/to/wrapper.sh ../tools/agent-display.sh run -- --library=/some/scratch/lib
```

- `QT_HOST=1` builds every core object (ugui included) with `SUMI_QT_HOST=1` into
  `QtHost[Debug]/libsumicore.a`; `corelib` renames the Linux `main` (in `linuxtablet.c`) so Qt's wins.
  LTO and sanitizers are off for it.
- **MuPDF is in by default** (`PDF_IMPORT=1`, as in the ugui build): its objects are part of `$(OBJ)`, so they go
  into the same `libsumicore.a` - no second library. `PDF_IMPORT=0` still builds a core without it (Import PDF
  dimmed, Insert PDF reports no PDF support), in the same build dir: `pdfimport.o`, the one object whose body
  depends on the setting, is rebuilt through a `pdfimport-<0|1>.stamp`, and the archive is rewritten from
  `$(OBJ)` each time, so switching does not recompile MuPDF. See "PDF import" below for the link options.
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
 ├─ SumiCanvas (QQuickItem, below the top bar) ── beforeRenderPassRecording ─┐
 │   │ SDL event watch → wake → SumiHost::pumpEvents() (timers/user events)   │
 │   └─ SplitPanes.qml: SumiPane 0 [, SumiPane 1]  (one per ScribbleArea)     │
 │         mouse/hover/wheel → SumiHost::pointer(pane, ...)/wheel(pane, ...)  │
 │      (tablet: SumiCanvas's window event filter, to the pane under the pen) │
 │      (touch screen: the same filter, a whole gesture to one pane → touch)  │
 └─ QML: TopBar, toolbars, menus, SelectionBar, Shortcuts                     ▼
                     libsumicore.a: Application::hostRender(pane rects) → each ScribbleArea's
                     doPaintEvent() into its own FBO, blitted into its pane item's rect, QML on top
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
  (no pressure). The filter forwards a tablet event to the core only if a `SumiPane` of this canvas is the
  topmost item with accepted buttons at that point (`topmostInputItem()`, `SumiCanvas::paneAt`), so the pen
  still works the toolbar; the press's pane keeps the stroke (`m_penPane`). Touch screens go through the
  same filter - see "Touch".
- **Scale**: `setupUIScale()` has a host branch with `paintScale = devicePixelRatio`, `inputScale = 1`;
  the canvas works in Qt's logical px.
  **The save-time image scale is not `paintScale`**: `savePicScaled` (on by default) downsamples images on save,
  for good, to `max(1, scale)` px per unit, and the scale was `gui->paintScale` - in ugui that comes from the
  screen (desktop: device pixels across / 11.2 in; 2560 px gives 1.53), in the host it was the pixel ratio
  (1 on the same monitor), so the Qt build wrote Noteful page backgrounds a third coarser than ugui
  (2481 px originals came out 1241 px). The host branch now also computes `Application::imageSaveScale` with
  ugui's formula from the screen size it is given (`screen->size() * dpr`, device px), and `loadConfig()` uses
  that; ugui sets it to its `paintScale`, so nothing changes there. `screenDPI`, when set, is used by both as
  before; iOS is `pxRatio * 150` in both; Android ugui asks SDL for the panel dpi, which the host does not have
  (it uses `pxRatio * 150`). Verified in the 1280x720 agent display: ugui and the host at `QT_SCALE_FACTOR=2`
  both saved Chemie's backgrounds at 1241 px (the old host rule, scale = ratio = 2, would have kept 2481).
  The canvas zoom is unchanged.
- **Saves are atomic** (temp file, fsync, rename; document-library.md, "Atomic save"), in the core, so both
  apps have it. A SIGKILL of the host mid-save leaves the old file intact.
- **Wheel units**: the core's wheel math expects SvgGui's 120 per notch (`svggui.cpp` rescales SDL's);
  `hostWheel()` takes notches and multiplies. Getting this wrong makes scroll and zoom look dead
  (one notch moved the view a third of a px).
- **Tool state flows back**: the core changes tool by itself (Switch Back after an erase, pen buttons),
  so `SumiCanvas::syncFromCore()` reads tool and colour back after every input and pump.
- **ugui dialogs are skipped** in host builds: `Application::execDialog()` returns `CANCELLED` and
  `asyncDialog()` calls its callback with `CANCELLED`, each logged as `Qt host: ... skipped` and posted as a
  notice (`SumiHost::postNotice`) that QML shows in a snackbar ("Page Setup isn't in the Qt UI yet", named
  from the last command's title). **`asyncDialog` must stay in the skip**: unskipped it opened an invisible
  ugui modal that swallowed the canvas' input. The log line is the to-do list of dialogs needing a QML
  version. `execWindow()` (the ugui library, the document list) is skipped too, without a notice - see
  "Message boxes" for why. Message boxes are real QML dialogs: next section. A ported dialog does not go
  through the skip at all: its `ScribbleApp` entry point asks the host for it instead (see "Page Setup,
  margin and theme dialogs").
- **Panes in item rects**: `hostRender(rects, paneCount, fbHeight)` draws each shown `ScribbleArea` in a
  nanovg frame of its own and blits it to its `SumiPane`'s scene rect (GL y flipped); pointer positions
  are pane-local, every area's `screenOrigin` stays 0. `SumiCanvas` itself draws nothing and takes no
  input: it is the core's owner and the coordinate space of the QML over the canvas. See "Split view".
- `SvgGui::headless` (ugui, **not yet in the `sumi` fork**) lets the first window be shown without an
  SDL window.

## Pan and zoom performance, idle frames (2026-12-09)

Pan and zoom were reported very laggy on the iPad (build c676660) while writing felt fine. Measured on desktop
with the user's Noteful notebook (Chemie, 132 pages, a page-size background image each), via
`SUMI_FRAME_STATS` (below), in the agent display, on the RTX 3070 and on Mesa **llvmpipe** - a stand-in for a
weak GPU, since its time grows with the pixels drawn (the desktop GPU draws any of these frames in < 1 ms).
Numbers and the method are in [performance.md](performance.md#qt-host-pan-zoom-and-idle).

**Root causes**

1. **Every Qt frame redrew every pane in full**, whatever had changed. A pan step itself already went
   through the canvas layer (shift + strip, canvas-layer.md: 60 of 63 touch-pan frames composited it), but
   every *other* frame - a frame Qt draws because QML changed (the scroller moving and fading out after each
   pan, a tooltip, the readout), an input event that moved nothing, each pen frame - drew the whole page
   directly: ~20 ms a frame on llvmpipe against ~5 ms for a frame that only copies the pane. During and after
   a pan those frames sat between the pan frames.
2. **A pinch re-read the whole UI on every step**: the zoom percent was in `uiStateHash`, so each step emitted
   `uiChanged` and re-evaluated every binding on the 38 properties behind it - 1.1-1.2 ms per touch event on
   the desktop CPU (0.15 ms for a pan event).
3. **Idle wakeups**: the core's SDL queue was polled by an 8 ms QTimer (125 wakeups/s forever), and every
   pump that found an event asked for a frame - the external modification check every 5 s cost a full redraw.

**Fixes**

- **Retained pane framebuffers** (`Application::hostRender`): each pane's FBO keeps its content between frames,
  as SvgGui keeps the window's. A frame collects the current page's dirt (`ScribbleDoc::dirtyPage`, as
  `doRefresh()` does - a change made from the Qt side may not have refreshed), asks the view what it must
  repaint (`ScribbleView::pendingRepaint()`: `ScribbleWidget::dirtyRect()`'s rule - the whole view after a pan,
  else `dirtyRectScreen` + overlay dirt - plus unmapped `dirtyRectDim`), and draws only that, scissored and
  padded exactly as SvgGui does, or nothing. The pane is then copied to Qt's framebuffer (Qt clears it every
  frame, so the copy stays). `prepareLayers()` runs only for a frame that draws. Full redraw when the FBO is
  new or resized, the pane shows another area or another document (a tab switch), the night-mode map (pointer
  or `imageKey()`) changed, or `SumiHost::invalidateCanvas()` was called (nothing calls it now). A first
  version also redrew in full whenever `uiStateHash` changed, as a safety net - see the iPad run below for why
  that went. `SUMI_HOST_FULL_REDRAW=1` restores drawing everything every frame (A/B).
- **Zoom out of `uiStateHash`**: `SumiCanvas.zoom` has its own `zoomChanged` (whole percent, as the
  readout shows). Pinch event 1.2 -> 0.29 ms.
- **No polling, no idle frames**: `SumiHost::setWakeHandler` installs an SDL event watch; every push to the
  core's queue (SvgGui's timer thread, background threads, the core itself) posts one pump to Qt's event loop.
  The QTimer only retries a pump the core could not take (a message box waiting, 50 ms). After a pump a frame is
  requested only if `SumiHost::canvasNeedsRender()` (pending dirt, same collection as `hostRender`); QML that
  changed asks Qt for its own frame. Idle with a document open: 0 frames/s and 0.2 wakeups/s (the 5 s external
  modification check), was 0.2 frames/s and 125 wakeups/s.
- **Pinch preview** (`Application::hostPinchPreview`): ugui redraws the page in full on every zoom step. The
  host instead copies the pane framebuffer at the first zoom step of a two-finger pinch
  (`ScribbleView::pinchZooming`, set by `panZoomMove`'s zoom and cleared when a finger lifts, on finish and
  on cancel) into a snapshot framebuffer (one pane's size, ~22 MB at the 12.9" iPad's 2x). Each later
  frame draws the copy scaled about the current pan with linear filtering, no page drawing. Zooming out
  uncovers what the copy never held; the first build showed desk grey there, and the user found that looked
  wrong. So when the copy does not cover the pane, the frame first draws the pages there at the new zoom
  without their strokes: `ScribbleArea::drawImage` with `SvgPainter::skipNode` skipping the `write-content`
  layer, images deferred. That draws paper, ruling and background textures that are already cached, and
  decodes or uploads nothing. The copy goes on top, and the strokes outside it come with the sharp frame.
  Verified on Chemie p. 91, zoomed out from 200% and held: everything lines up, and the ink outside the old
  view appears at release. The sharp frame follows when a finger lifts or the zoom stays for 150 ms
  (`PINCH_SETTLE_MS`; `SumiHost::canvasFrameDelay()` makes the canvas ask for that frame). Then the snapshot is
  freed. A selection or region frame scales with the copy meanwhile (accepted). `SUMI_PINCH_PREVIEW=0`
  turns it off (A/B); `SUMI_PINCH_SETTLE_MS` lengthens the settle to look at a held preview. Checked against
  a sharp frame at the same held zoom: aligned to the pixel (best offset 0,0 over a +-4 px search). The pen
  never takes this path. Desktop timing tells little: on the RTX 3070 both are ~1 ms a frame, on llvmpipe
  both ~16-17 ms (it is fill-bound either way). The gain is meant for the iPad, where a full redraw was 40+ ms.

**First iPad run (13b5d05/5281c85, iPad Pro 2018, A12X)**: pan frames with the layer took 1-4 ms, but the
user scrolled by dragging the **scroller thumb**, which jumps the view by a page or more each step. The current
page and its time range were in `uiStateHash`, so every step re-read the whole UI (`ui` 7-13/s in the readout)
and - through the safety net above - redrew the page in full: canvas 40-140 ms, worst 375 ms, 7-18 fps. Fix:
`SumiHost::pageStateHash()` (current page, time range) is apart from `uiStateHash`; it drives `pageChanged`
(the navigation bar's `currentPage`/`timeRange`), and the whole UI is re-read once the page has stayed for
250 ms (`m_pageSettleTimer`). Desktop scroller drags: 0-2 `uiChanged` per drag (was one per step). The safety
net is gone (a tab switch is caught by the document pointer).
**Second iPad run (aac8edc)**: still a slow scroller drag, and the toolbar's pen width previews visibly
followed every page. Two more whole-UI re-reads per page, found on the desktop with `QTSIG`/`QTUI` lines:
- the **outline entries** were in `uiStateHash`, and `outline(false)` lists the pages loaded so far - every page
  the drag loaded changed it (14 `uiChanged` in one drag through Chemie). Out of the hash: an edited entry
  changes its page's `revision` (still hashed); one found by loading shows at the settle re-read.
- the **pen state** (`penState`) was hashed whole, and with relative widths its previews follow the current
  page's line spacing. Out of the hash; `refreshPen()` compares it alone (`penChanged`) and waits while the
  page settle timer runs, so a drag updates the previews once, when the page stays. Now 2 `uiChanged` a drag.

**Page images drawn without waiting** (ulib `Painter::deferImageDecode`, `ScribbleView::deferImages`): the first
frame showing an unseen page decoded its 2481x3508 background JPEG on the spot (`Image::bytesOnce`) and
uploaded ~35 MB of texture - 60-125 ms on the desktop, 100-375 ms on the A12X. Now the canvas (only
`ScribbleView` drawing on screen, only the caching painter) leaves a big undecoded image out - the page's paper
shows - and hands it to the decode-ahead worker; `Image::decodedHook` posts `ScribbleView::imagesDecoded()`,
which repaints the views that left one out. In the Qt host the texture is then created empty and filled 6 MB
of rows a frame (`Painter::uploadBytesPerFrame`, `continueUploads()` at the start of `hostRender`; the canvas
asks for frames while `SumiHost::imagesUploading()`), and the image stays out until complete (on the RTX
3070 a whole upload was 20-45 ms in one frame; ugui keeps the one-frame upload). **Never in an export,
print or thumbnail**: those use other painters or never set the flag, and a draw that does not defer finishes
a pending upload on the spot (`finishUpload`). Off for tests (`runTest`) and `SUMI_HOST_VERIFY`. Desktop
scroller drag through Chemie (200 steps, RTX 3070): 116 frames, core mean 5.5 ms, p95 12 ms, max 34 ms;
without deferring (`SUMI_HOST_VERIFY=1`) 46 frames, mean 30 ms, p95 61 ms, max 112 ms. The frame where an
upload completes still costs up to ~50 ms on NVIDIA in `endFrame`/GPU (the driver's work on first use of the
texture, not the upload calls); not known for the A12X.

Wakeups: `SvgGui::pushUserEvent` (postDeferred, the worker threads) adds events with `SDL_PeepEvents`, which
runs no event watch, so `PLATFORM_WakeEventLoop()` calls `SumiHost::wakeHost()` in the Qt host - without it a
background thread's event waited for the next unrelated pump.

**Background**: iOS refuses GL in the background and can kill an app that tries (`OpenGL ES calls are not allowed
while an application is backgrounded` in the e353f9c log, as the scene was torn down). So `hostRender`
returns at once while `Application::isSuspended`. That covers drawing, uploads in parts and the pinch
preview. `SumiCanvas::requestFrame` asks for nothing while suspended, and the settle timer stops.
`hostShutdown` leaves the GL objects to the ending process when it quits from the background. The `QRhiGles2:
Failed to make context current` line is Qt's own, at scene invalidation. The many `createExt`/`setExt`
assertion lines when a Noteful notebook opens are older: the same 1287 lines appear in the 5281c85 capture.

**Verifying**: `SUMI_HOST_VERIFY=1` (desktop) draws each partly redrawn pane again in full, directly
(`testDirectPaint`), into a scratch FBO and logs `HOSTVERIFY` lines for pixels differing by more than 8 levels.
A scripted session (strokes, undo/redo, marker, eraser, lasso move, deselect, pans, pen after a pan, undo):
~1400 partial frames, 0 differing. Checked to fail: halving the dirty rect gave 1453 bad frames.

**Frame statistics on a device**: with Settings > Advanced > Input diagnostics on, the readout's first line is
`fps (longest gap) | frame ms (max) | canvas ms (max) | touch ms | ui N` once a second (`QtFrameStats`,
sumicanvas.cpp; CPU times, no `glFinish`, so a low fps with short times means the GPU or vsync holds it; `ui` counts
whole-UI re-reads, `uiChanged`). The same goes to the system log as `perf:` lines (every frame, each summary, each
`uiChanged`, each state signal as `perf: sig <name>`, each wakeup of the core's queue): `idevicesyslog -u <udid> -p Sumi | grep perf:`. Desktop, counted
with these: a pan step emits no `uiChanged` (one per gesture, from the press) and one `scrollChanged` (the
scroller only); a pinch none (was one per zoom percent before the zoom left the hash). On desktop
`SUMI_FRAME_STATS=1` logs the same with `glFinish` (GPU included) plus the core's own `FRAMESTATS`;
`=2` logs every frame (`FRAME`, `QTFRAME`, `QTINPUT`, `QTPUMP`, `QTSIG` lines). The ugui app logs `FRAME`/`FRAMESTATS`
too (`layoutAndDrawGL`).

**Not verified on the iPad**: whether these were the causes there. The desktop host was already no slower than
ugui per pan frame on llvmpipe (10-12 ms vs ugui's 22 ms), so if the iPad still lags, read the readout's first
line while panning and pinching: frame/canvas ms near or above 8 ms means drawing cost (GPU fill at 2x), low fps
with short times means pacing (vsync, Qt's display link) - both worth a next step.

## Message boxes (`MessageDialog.qml`, `SumiCanvas::askMessageBox`)

`ScribbleApp::messageBox()` (Save changes?, the save conflict, every save/export/import error, Disconnect
Whiteboard, library migration and relocation, the update notice, the start-up page size question) is a QML
dialog. It used to answer `""` with a snackbar, which for `maybeSave` meant a close or switch silently did
nothing and for `checkExtModified` "Keep Both" every time.
- **Every caller needs the answer before it goes on** (`maybeSave()` returns whether to proceed, the
  conflict picks a branch, `askDefaultPageSize` sets config), so the bridge is synchronous:
  `SumiHost::setMessageBoxHandler` registers a C callback (plain types: type, title, message, button
  labels) and `askMessageBox` returns the button's index, `MESSAGE_DISMISSED` (-1, Escape) or
  `MESSAGE_NOT_SHOWN` (-2). Dismissed is `""` to the caller, which every caller takes as its safe answer
  (Cancel, Keep Both, Skip). Making the ~60 callers async was not worth it for a spike.
- **One button: nothing waits.** Its answer is known, so the handler returns 0 at once and the dialog is
  only shown. Errors and notices therefore never hold the core, and work even from inside a frame.
- **Two or more: a nested `QEventLoop`**, as the ugui `execDialog()` ran its own loop. While it waits the core
  is *inside* that call (closeTab -> maybeSave), so `SumiCanvas::coreAvailable()` (false while
  `m_messageBoxLoop` is set) turns away everything but rendering: `pumpCore` (a timer would run a second
  core call inside the first - the 5 s external change check, say), mouse/tablet/hover/wheel, `trigger`,
  undo/redo, tabs, region and selection setters, `setPref`. Rendering goes on (ugui's loop drew too), so
  the canvas shows under the scrim. A stroke drawn while the box is up reaches nothing (verified).
- **Not shown**, only when the loop is impossible: inside `renderCanvas` (`m_rendering`; the core starts in
  the first frame), with no visible window, or while another box waits. The core then logs `Qt host:
  message box not shown` and posts its title as a notice ("Message not shown: ..."). Quitting while a box
  waits ends the loop (Qt exits every loop): dismissed.
- **Requests are queued** (`messageBoxRequested`, `Qt::QueuedConnection`), so boxes reach QML in the order
  asked and never from inside a frame. `MessageDialog` keeps a queue and shows one at a time; id 0 marks a
  box nothing waits for, whose answer is not sent back.
- **Start-up questions** (library migration, page size) ran in `ScribbleApp`'s constructor, i.e. inside the
  first frame, where nothing can wait: in host builds the constructor only sets `hostStartupPromptsDue`, and
  `SumiCanvas::runStartup` (queued after ready) calls `SumiHost::runStartupPrompts()`. The page size
  question is now asked on first start instead of falling back to the locale default. A document named
  on the command line that is not in the library asks there too (`hostOutsideLibraryDoc`, deferred by the
  constructor, asked after the page size question): "Copy to Library" / "Edit Original", as ugui.
- **External changes**: the host has no SDL window, so `SDL_WINDOWEVENT_FOCUS_GAINED` never started the
  5 s `checkExtModified` timer and only Save or a tab switch noticed a changed file. `QWindow::activeChanged`
  now calls `SumiHost::windowActivated` -> `ScribbleApp::hostWindowActivated` (check at once, timer on;
  off when inactive), queued so the loop never runs inside the activation event.
- **Dialog**: M3 basic dialog in the style of `ConfirmDialog` (`dialogContainer`, title font, `dialogText`,
  `DialogButton`s). The core lists its default first and cancel last; M3 puts the confirming action at the
  end, so the row is laid out right to left (Save rightmost, Cancel leftmost). The dialog is
  `dialogWidth` wide and widens to fit its row up to `messageDialogMaxWidth` (560, M3's maximum); a row
  wider still stacks, default on top. The message scrolls when the window is short
  (`dialogWindowMargin`). Enter is the default button, Escape dismisses; a tap beside it dismisses only a
  one-button box, so a stray tap never answers Save/Discard. `z: 1000`: a box can come from a command run
  inside another popup. No icon: the cut-down symbol font has no warning/error glyph.
- **Closing the last tab hung the app** (found here: a Discard made it reachable). `closeTab()` then runs
  `openOrCreateDoc()` -> `execTagDocList()` -> `execWindow()`, whose loop waits on SDL's queue, which nothing
  fills in the host. Now `execWindow()` returns at once in host builds, `execTagDocList()` asks the host
  for its home screen instead (`DIALOG_LIBRARY`, see "Quit, Discard Changes, library, recent") and never makes the
  ugui library (made but never shown it stayed "visible", and the next `openDocument()` called
  `finish()` -> `closeWindow()` through a null `SvgGui`: a crash), `execDocumentList()` returns "" with a
  notice (no longer reached by Save As: the core's `FilePicker` asks Qt first, see "File pickers"), and `Main.qml` shows the home screen when the
  tab count drops to 0.
- Verified in the agent display (scratch library, `--savePrompt=1` so a named document asks): the page size
  question on first start (answer and Escape); closing a modified tab - Cancel keeps the tab and the file,
  Discard closes it and leaves the file, Save writes it; the save conflict from Ctrl+S after touching the
  file (Discard Other overwrote it) and from the 5 s timer (Discard Current reloaded the disk version);
  "Document reloaded" from the timer for an unmodified document; "Error opening document" for a corrupt
  file, dismissed by a tap beside it; quit afterwards exits normally. Disconnect Whiteboard was verified later
  ("Whiteboard dialogs"). Not verified: migration, update notice (no server/old library in the scratch setup), a box asked from inside a QML
  menu.

## Toolbar (`sumi-qt/qml/`): Hiki's floating toolbar

The look is **Hiki's formatting bar** (user decision; Hiki repo `hiki/docs/ui-formatting-bar.md`,
`editor/FormattingBar.kt`), not a connected button group inside one container:

- **Connected (segmented) surfaces**, the user's term for separate surfaces joined like segmented
  buttons or segmented lists - never one container with tiles or dividers inside. Here: M3 Expressive
  floating toolbars (`ToolbarSegment.qml`): tools and
  history side by side, 2 px apart; where two meet the corners are 8 (12 while that toolbar is hovered),
  elsewhere full. 48 high (M3 says 64, Hiki's deliberate deviation), 4 padding on every side (the user's:
  leading/trailing equal to above/below, where M3 says 8), 4 between buttons,
  elevation shadow. Whether tools and history should be split at all is still open (the user: debatable).
- **The segmentation runs vertically too**: tapping the selected pen or highlighter again opens the quick
  settings as a toolbar stacked on top of both, as wide as the bar, its bottom corners and the bar's top
  corners inner. Any non-draw tool closes it. It holds the pen toolbar's swatch row
  (`SumiHost::penSwatches`, `PenToolbar::hostSwatch` - in the marker's variants while the marker is in hand).
- **One width for the stack** (user 2026-12-09: the tool row did not adapt to the options row): the tool row and the
  row below are always the wider of the two. `FloatingToolbar.stackWidth` follows `stackTargetWidth` =
  max(`barNaturalWidth`, the quick settings' `naturalWidth` while they show) with the spatial spring (a tool change
  never jumps); the History panel is the bar's natural width, so the bar shrinks back while it replaces the options.
  The extra `stackExtra` goes half to `extraLeft` of the tools segment and half to `extraRight` of the history
  segment (`ToolbarSegment`), so the buttons and their gaps stay put, centred, only the outer ends grow. The options
  row's `width` is `stackWidth` itself (not its content), so both rows spring together. Quick settings hidden: the
  tool row alone at its natural width, full outer corners (`joinBottom` off).
- **Buttons** (`BarButton.qml`): 40, no container, round fill in the selected colors when selected, flat
  state layer (8 % hover, 10 % press); a press springs 12 wider (corners 20 -> 14), held at least 120 ms.

**Colors are Material 3 roles from the start** (user decision 2026-12-08): `MaterialColors`
(`materialcolors.h/.cpp`, a C++ QML singleton) generates every role of a `DynamicScheme` with Google's
material-color-utilities (submodule `material-color-utilities/`, C++ port) and, since 2026-12-22, Sumi's
port of its **2025 color spec** - see [material-colors.md](material-colors.md). Inputs: seed (Sumi's accent `#2EA3CF` until the seed is decided), dark (the
app's theme, `Main.qml`), variant (TonalSpot), contrast (0). `Tokens.qml` holds every size and maps each
component color onto a role, Hiki's way: vibrant = `tertiaryContainer` bar with `tertiary` selected,
standard (default since 2026-12-08, user: the toolbars a plain surface like the tab row) =
`surfaceContainerHighest`, the tabs' color, with `primary` selected (user: the active item stays primary). One accent family (user 2026-12-08, purple tab beside a blue tool
read as two schemes): `primary` for the active tool, `currentContainer` = `primaryContainer` for where you
are (active tab, home while home shows, the current sidebar row and settings category), `secondaryContainer`
only for neutral tonal parts, tertiary only for search hits. The toolbars sit `toolbarTopMargin` 8 below
the top bar. No hex value in QML. Which role each component takes, and where that differs from Compose:
[material-colors.md](material-colors.md#component-mapping).

- The library builds as the `materialcolor` static target: cam, contrast, dislike, dynamiccolor,
  palettes, scheme, temperature, plus `quantize/lab.cc` (LabFromInt) and Sumi's `materialroles.cpp` and
  `colorspec2025.cpp`. `utils.cc` includes **abseil** for one
  call (`HexFromArgb`); `sumi-qt/absl-shim/` provides exactly that, on the target's include path only, so
  no platform needs abseil. Arch has abseil headers in `/usr/include` - the shim wins because `-I` comes
  first; `g++ -H` on `utils.cc` shows which one is used. `temperature_cache.h` lacks
  `#include <optional>` upstream, so the target force-includes it instead of patching the submodule.
- The "on" roles keep their Material names on the C++ side: QML **reads** a C++ property called `onX`
  fine; only a property **declared** in QML with that name is taken for a signal handler (and fails to
  load), which is why QML-side tokens are named `iconX`.

Icons are the app's own SVGs from `scribbleres/icons`, recoloured by `iconprovider.cpp`
(`image://icon/<name>?<rrggbb>`).

## Editing screen (`Main.qml`)

Top to bottom: `TopBar` (in the canvas' color, no dark band; home, document tabs as joined surfaces
sharing the width equally - the active one a full pill in the toolbar's color with a close button -,
View and overflow menus; the tabs show when `topTabBar` is 2, the default, via `SumiHost::editorTabBar()` -
with it off only the strip goes, the bar stays), then the canvas with QML over it: left segment (sidebar, paste), the
`FloatingToolbar` centred 12 below the bar (top is the default position), right segment (tag, Add Page
menu, Insert menu, save), `SelectionBar`, the navigation bar bottom left (next section), snackbar bottom
centre.

- **Every command goes through the core by name**: `SumiHost::triggerAction("actionUndo")` runs the ugui
  `Action` found by `MainWindow::findAction`; options-row toggles are `toggle:<name>` (`findToggle()`
  table in `qthost.cpp`). `actionState()` gives exists/enabled/checked/once.
- **State reaches QML through `CoreAction`** (a QML element: `canvas`, `name` → `enabled`, `checked`,
  `title`, `shortcut`, ...), notified on `SumiCanvas::uiChanged`, which fires only when
  `SumiHost::uiStateHash()` changes. Do **not** write `(canvas.revision, canvas.isEnabled(x))` in a
  binding: the QML compiler does not see the comma's left side as a dependency and the binding never
  re-ran (Undo stayed disabled after strokes).
- **Shortcuts come from `MainWindow::shortcuts`** (the user's `shortcutKeys` included), registered by an
  `Instantiator` in `Main.qml`; `Action::shortcut` is empty for most actions. Fullscreen and Exit are
  overridden to act on the Qt window.
- **Menus** (`MenuPopup`/`MenuGroup`/`MenuItemDelegate`, contents in `EditorMenus.qml`) are Hiki's menu:
  connected group surfaces (outer corner 16, inner 8), 48 items, trailing shortcut, `chevron_right`
  submenu opened beside its item inside the same popup, danger items in
  `error`. A right-aligned menu opens submenus to the left first, others to the right first, and the submenu
  slides up to stay in the window: the menu itself must never move. `openSubmenu()` lays the submenu out
  *before* picking the side - measured too narrow it seemed to fit on the right, the popup's margins then shoved the
  menu left, and a click on Export landed on Export PDF. For the same reason `MenuItemDelegate`'s
  `implicitWidth` must not read a child's `visible` (false while the menu is closed), and a submenu that opens
  over its menu (phone width) opens on a click only, never on hover. Entries whose action the core lacks are dropped when the menu opens. The popup is modal with
  `dim: false` so the closing press does not reach the canvas; Escape is a window `Shortcut` while open.
- **Selection popup**: QML draws `SelectionBar` where `SumiHost::selectionPopup` says, flipped and clamped
  into the canvas. **Visibility is derived, not opened and closed (2026-12-11, the user's rule): the bar shows
  whenever a selection exists (strokes, or pages under Select Pages) and nothing is manipulating it, with
  `popupToolbar` on.** `ScribbleArea::hostSelBarPlace` decides: hidden while `scribbleInput->scribbling ==
  SCRIBBLING_DRAW` (drawn, dragged, scaled, rotated, Resize Handwriting's handle, a new selection gesture - by
  pen, mouse or a drawing finger), shown again when it ends; a pan, pinch, palm or wheel scroll
  (`SCRIBBLING_PAN` or no gesture) leaves it up and it follows the selection. A Paper Patch selection never
  had it (`RegionPanel.qml`). Every path that clears the selection (a tap, Escape, undo - `doUndoRedo` always
  clears it, so after an undo the bar is gone - a tool switch out of Select Pages, Delete) hides it, because
  nothing else keeps it up. Select All, Select Similar, Invert and Select Pages from the keyboard now show it
  too (ugui opened no popup for them).
  **An empty area has the bar as well** (user, Dec 2026): a selection gesture that caught nothing leaves its area
  dashed (`emptyAreaMarked()`), and the bar stands at its bottom right with what makes sense there: Screenshot, and
  Paste when there is something to paste (`SelectionState.pasteIntoArea`; lands in the middle of the area, which is
  then cleared). A tap beside it only dismisses it, without offering the tap's Paste popup.
  - **Place**: `showSelToolbar` no longer opens anything for a selection; `hostSelBarAnchor` keeps its point as
    an offset from the selection's bottom right corner (screen px, for that `Selection*`), so the bar keeps the
    release-point placement but rides along with a pan, zoom or move. A selection made without it (Select All,
    a new `Selection` object) starts at the corner. A page selection keeps the tap point in document
    coordinates (else the view's centre). Off-screen selections keep the bar at the nearest edge.
  - **No per-frame UI re-read**: `uiStateHash` mixes only whether it shows and paste-only, not the place.
    `SumiCanvas` reads the place every poll while it is up and emits `selectionPopupPosChanged` (the
    `selectionPopupPos` NOTIFY) only when it moved, so a pan moves the bar without `uiChanged`.
  - The **tap-paste** popup (paste only, no selection) keeps the old bookkeeping: `hostSelPopupOpen` set by
    `showSelToolbar`, closed by the first canvas press (hostTouch / hostPointer) or `closeSelectionPopup`.
    The tap that closes it does not offer Paste again (`hostPressClosedPaste`; ugui consumes that press, here it
    still pans or double taps).
    `closeSelectionPopup` (the bar's buttons after a command) no longer hides a selection's bar: after Copy
    it stays while the selection does. The empty-gesture popup (Screenshot of an area, nothing selected) is
    still closed at once in the host, as before.
  - `updatePenToolbar` keeps the pen toolbar on the selection whenever `popupToolbar` is on and there is one
    (was: while `hostSelPopupOpen`).
  - Verified (agent display, `touchtest`): tablet rectangle selection -> bar; a two-finger palm (held, second
    contact, tiny move) -> bar stays (the old code closed it on the first finger); two-finger scroll 150 px ->
    the bar followed the selection; pen drag of the selection -> no bar mid-drag (screenshot during a 3 s
    hold), back at the new place after release; Select All button -> bar at the corner; recolour from the
    bar's row, then undo -> selection and bar gone (undo clears); finger tap on empty paper -> selection and
    bar gone; Ruled select + Select touching -> bar; Select Pages tap -> page tinted, bar with Screenshot.
  Segments: clipboard; Resize Handwriting (+ Skip Lines while on), Create Link, Screenshot, Edit
  Image (one image selected); colour, width, Move to Layer and More. Colour and width open a row joined under
  the bar (swatches; thickness presets + solid/dashed/dotted). What it offers comes from
  `SumiHost::selectionState`, re-read every poll while the popup is open (a recolor changes no ui hash).
  - **The rest of ugui's popup** (`createSingleSwatch` / `createSingleWidth` with `selectionOnly`,
    pentoolbar.cpp; audit 2026-12-09: the rows offered only the pen swatches and presets): the colour row ends
    in a palette button opening `ColorMenu` in mode `"selection"` (the theme's colours and Custom colour, a pick
    is `setSelectionColor` with the colour as shown, as ugui's `pickSingleSwatch(toolColor(c))`), the width row
    in an edit button opening `PenWidthMenu` in mode `"selection"` (presets, the typed / stepped width, line
    style). The width goes through new `setSelectionWidthText` / `stepSelectionWidth`, which do nothing unless
    the toolbar is in SELECTION_MODE - ugui's `setSingleWidth` guard, so a commit arriving after the selection
    went never becomes the pen's width. The swatch row stayed (one tap for the usual colours). Checked: red from
    the palette, + six times (1.6 -> 3.6), typed 8 + Enter, dashed, each its own undo step; the pen stayed black.
  - **More** (`ic_menu_overflow`, right-aligned menu): Select All, Select Similar, Invert, Ungroup - ugui's
    Selection menu (`selMenu2`, a toolbar-config item there) minus what the bar already has, plus Select
    Similar (commented out of ugui's menu, but its command works). Ungroup is dimmed without a group. The select
    tool's options row also got Select All and Select Pages (keyboard-only in ugui: Ctrl+A, Ctrl+Shift+P);
    while Select Pages is on (MODE_PAGESEL, no tool checked) `FloatingToolbar.readMode` keeps the select row
    up with it shown on, so a tap there leaves it. Checked: Select All from the row and the menu, Invert (empty
    -> cleared), Select Pages on (page tinted), off (back to the pen).
  - Colour, width and line style edit the selection through the pen toolbar, as ugui's popup does:
    `refreshSelPopup` puts it in SELECTION_MODE, and `updatePenToolbar` keeps it there only while the popup
    is open - which in the host means `hostSelPopupOpen`, since ugui's popup is never visible. Without
    that the toolbar fell back to the pen on the next refresh and colour/width vanished from the popup.
  - A colour goes through `PenToolbar::hostSetColor` (picker + `updateColor()`): `ColorEditBox::setColor`
    alone only displays it.
  - Resize Handwriting's checked state is bound to the selection state: its action's checked flag is only
    set by ugui's `refreshSelPopup`.
  - Not verified here: Move to Layer with several layers. Screenshot and Edit Image: "Crop dialog" below.
  - Testing: select with `agent-display.sh drag` (a rectangle). The select tool ignored `stroke` and taps.
  - **Never shown on the iPad (fixed 2026-12-10).** `Application::hostTouch` closed the popup on *every*
    finger down. SvgGui closes ugui's popup only on a press (`OUTSIDE_MODAL`), and `sdlTouchEvent` makes a
    finger a press only when it is the first one down, with the pen up and no multitouch going on: every
    other finger goes out as MULTITOUCH and closes nothing. On the iPad a palm is fingers (Qt gives no contact
    size there, so `palmThreshold` cannot drop it), so a palm contact landing beside one already resting, after
    the Pencil lifted, took the popup away before it was seen. The desktop never has a second finger then, so it
    looked fine. Now the popup closes only when `touchPoints` is empty and neither `multiTouchActive` nor
    `penDown` is set. Reproduced with `touchtest` (a finger held, a tablet rectangle selection, a second
    finger landing after the pen-up): before, the selection stayed but the bar was gone; now it stays, and a
    lone finger tap still closes it (and clears the selection, as in ugui). **Still open, iPad only:** a palm
    landing *alone* after the pen-up is a plain tap to the core (no size), so it still closes the bar and
    clears the selection. If the bar still never shows on the device, turn on Input diagnostics: the list now
    has a `selection bar open at (x,y) in WxH` / `selection bar closed` line, and a close caused by a pointer
    event is listed just before that event's own line.
  - `touchtest` has a third device, `device tablet` (Stylus/Pen with pressure and hover, sent through
    `QWindowSystemInterface::handleTabletEvent`, as the Apple Pencil arrives on iOS): `down|move|up|hover 0 x y`.
    A tablet rectangle selection shows the bar on the desktop, so the Pencil path itself opens it.
- **Paper Patch panel** (`RegionPanel.qml`): patches were made and selected all along (Insert menu's Patch,
  the "..." chip with the select tool), but the ugui region panel is never visible in the host, so a
  selected patch looked like nothing happened. The QML panel shows while `canvas.regionSelected`:
  connected toolbars, the kind as a drop-down (Lined, Squared, Dotted, Music, Coordinate
  System; like Hiki's block-type button: the current kind's icon, label and a chevron that turns while open,
  opening a `MenuPopup` of the five kinds with icon + label, the current one marked; `KindButton` in
  `RegionPanel.qml`, sizes are `Tokens.regionKind*`; picking the current kind does nothing) beside Background, Outline, Level (enabled only when
  `regionAngled`) and Delete, with the spacing slider stacked under both. The frame and handles stay
  core-drawn.
  - **Same code as ugui**: the kind pick, the slider step and the end of a drag were moved out of
    `buildRegionPanel()`'s lambdas into `MainWindow::setSelRegionKind`, `slideSelRegionSpacing` and
    `endSelRegionSlide`, which both panels call; toggles, Level and Delete use `editSelRegion` / `ID_DELSEL`
    as the ugui buttons do. So undo is the same: one step per tap, one per slider drag (the drag previews,
    and `endRegionSlide` on release puts the start back and records the result - see ruling-regions.md).
    The keyboard's slider steps are each a drag of their own.
  - **State**: `SumiHost::selectedRegion` (outline bounds and view in canvas px, kind, spacing, slider
    position, toggles, angled, sliding). It is mixed into `uiStateHash`, rect included, so the panel follows
    pan, zoom, rotate and resize. The slider's value is a `Binding` with `when: !pressed`, so the core's
    value (undo, kind change) never fights a drag.
  - **Placement** as ugui's `RegionPanel::calcOffset`: below the patch, else above, right, left, else over
    it at its bottom left (the "..." chip and the size handle are bottom right), clamped into the canvas.
    The gap is `Tokens.regionPanelGap` 32, not the selection bar's 12: at 12 the panel sat on the size
    handle (about 16 past the corner, hit radius ~13) and the rotate grip (24 above).
  - Verified in agent-display: create, every kind, spacing drag, Background/Outline, rotate then Level,
    Delete, undo of each as one step, the over-the-patch placement. Not checked: a
    patch on a locked layer, the Coordinate System's "+" menu entry with the panel.
- **Theme**: `MaterialColors.dark` follows the core's `uiTheme` (`SumiHost::lightTheme()`).

## Navigation bar (`NavigationBar.qml`): the ugui status bar

![page 1 (back, forward, previous disabled); typing a page; the last page (append icon, Last Page disabled); typing a zoom](images/qt-navigation-bar.png)

The ugui status bar (`MainWindow::createScribbleAreaWidget`, bottom left) brought back as three connected
`ToolbarSegment`s, 2 apart, `toolbarMargin` from the canvas' left edge (centred on a phone), the same split
as ugui's separators. Below it the gap is minimal, `navigationBarBottomMargin` (8; user decision 2026-12-18):
edge to edge the home indicator's safe area counts toward it instead of adding to it (an iPhone's 34 is the
whole gap, the bar sits right on the indicator's inset), with a pinned sidebar it is measured inside the pane
(more where the indicator needs it, `inset - paneMargin`).
It used to be `toolbarEdge` (24, 8 on a phone) on top of the safe area, 44-52 on an iPad. It replaced the read-only page indicator chip (bottom right, `PageIndicator.qml`, deleted with
its `chip*` tokens): one control, as ugui had.

| segment | contents | core |
|---|---|---|
| history | Back, Forward | `actionPrevious_View` / `actionNext_View` (ID_PREVVIEW/NEXTVIEW; a jump = two or more pages, jumphistory.h) |
| pages | Previous Page, readout "3 / 12", Next Page, Last Page | `action_Previous_Page`, `SumiCanvas::jumpToPage`, `action_Next_Page` (ID_NEXTPAGENEW), `SumiHost::goToLastPage` (ID_LASTPAGE) |
| zoom | zoom button, readout "125%" | tap `actionReset_Zoom`; drag and typed: `SumiHost::setZoom` (`ScribbleArea::zoomCenter`) |

- **Same actions as ugui**, so behaviour matches: enabled states are the actions' own, set in
  `MainWindow::refreshCommonUI` (Back/Forward by the jump history, Previous off on page 1). Next Page on the
  last page *appends* one, shown with `ic_menu_append_page`, enabled only when that page has ink (ugui's
  rule); Last Page is disabled on the last page, as ugui's button. Last Page and the zoom had no Action, hence
  the new API: `goToLastPage()`, `zoomLevel()` (mixed into `uiStateHash` in whole percent, so a wheel tick
  re-reads only when the readout changes), `minZoom()`/`maxZoom()` (cfg MIN_ZOOM/MAX_ZOOM), `setZoom(zoom, snap)`
  (clamped). `SumiCanvas`: `zoom`, `minZoom`, `maxZoom`, `goToLastPage()`, `setZoom()`.
- **Readouts** (`Readout`, inline component): text in the toolbar's content colour (`navReadoutText`), tabular
  figures, a state layer like a button's; **tapped they become a field** holding the bare number, selected
  (M3 focused outline, `navFieldOutline`, a stadium). Enter applies, Escape or a press anywhere else over the
  canvas drops it (a reparented `MouseArea`, the floating sidebar's pattern: the press still reaches the
  canvas). Digits only; out of range is clamped, not refused (page 1..count; zoom to the cfg range, never
  snapped - ugui's typed zoom). Their width is fixed to the widest text ("88 / 88" for a two-digit count,
  "8888%"), so the buttons never slide (ui-floating-bar.md).
- **Fit hint**: while a pinch, Ctrl+wheel or the zoom button's drag would snap to fit width on release, a "Fit" pill shows
  in the middle of the pane (`FitHint.qml` in `SplitPanes`; the readout alone was not noticed, user 2026-12-27)
  and the zoom readout reads "Fit" (ugui's toast,
  `ScribbleArea::nearFitWidth()` -> `ScribbleView::showFitHint()`, which now also stores `fitHintShown`;
  `SumiHost::fitHint()`). It rides `zoomChanged` (`SumiCanvas::fitHint`, announced when the percent or the hint
  changes) - nothing per pinch step in `uiStateHash`.
- **Zoom button**: tap = Fit (`SumiCanvas::zoomFitWidth` -> `ScribbleArea::zoomFitWidth()`: fit width of the
  page at the view middle, what the snap and the Ctrl+wheel finish do, even with `continuousZoom`; the Reset
  Zoom action stays in the menus); a sideways drag zooms by `zoomDragBase ^ (zoomDragRate * dx)`
  (ugui's 1.25 and 0.05) about the view centre (`dragZoom`, which updates the fit hint), snapping on release (fit width when close: a drag from 100%
  landed on 167%, the 1280 px window's fit); right click or long press opens the zoom readout's field (ugui:
  a popup with a percent field). `BarButton` grew `hasDrag` + `dragStarted`/`dragged(dx)`/`dragEnded`: past the
  drag threshold the press is a drag, and neither a click nor a long press (`preventStealing` keeps it when
  the pointer leaves the button).
- **Keys while typing**: Backspace and Left/Right are the shortcuts for Previous View and Previous Page, but a
  focused `TextField` takes them first (ShortcutOverride) - verified: Backspace in the field edited it, the view
  did not move.
- Hidden without a document (`pageCount` 0). The floating sidebar ends `sidebarFloatingGap` above it wherever the
  two would overlap (`floatingSidebar.overNavigation` in `Main.qml`: on the left, or in a narrow window); a
  pinned one moves the canvas and the bar with it. **Differs from ugui on purpose** (user decision 2026-12-27):
  ugui's floating panel still covers its status bar.
- **Time range**, the fourth segment (ugui's clock button and label): the first and last stroke times of the
  selection, else of the page (`ScribbleArea::updateUIState`), while `displayTimeRange` is on; 2 adds page size
  and stroke counts. Same code as ugui: the label's formatting moved into `MainWindow::timeRangeText(UIState*)`
  and the toggle into `MainWindow::toggleTimeRange(detailed)`, which ugui's `refreshScribbleWidget` and clock
  lambda now call; `SumiHost::timeRangeText`/`toggleTimeRange` wrap them (`SumiCanvas.timeRange`,
  `timeRangeMode`, `toggleTimeRange()`), and the text is mixed into `uiStateHash`. Tap toggles; ugui's
  Shift+click for detailed ("should do right click/long press") is a right click or long press here. The
  button is `selected` while on. **Trap**: ugui read `w->node->bounds()` only while the range is on (the `&&`
  short-circuit); calling it on every refresh asserted "Cached bounds are wrong" at start-up - keep it guarded.
- `showStatusBar` does **not** map: it is the OS status bar strip (top-tab-bar.md "Status bar"), not this bar,
  which ugui always shows.
- Verified in the agent display (scratch library, a 6-page notebook, `QT_QPA_PLATFORM=xcb`): page 1 with
  Back/Forward/Previous disabled; Next twice (3 / 6), Previous (2 / 6); typed 5 + Enter (5 / 6, Back enabled);
  Back (2 / 6, Forward enabled), Forward (5 / 6); Last Page (6 / 6, append icon, Last Page disabled); zoom drag
  (167%, no reset click); typed 150 (150%); right click -> field, Backspace, Escape (still 150%, page 6);
  tap (100%); a canvas press while typing dropped the field. `agent-display.sh type 5` did not reach the field,
  `key 5` did. Not verified: long press (no touch here), the Pages select bar's lift over the bar, a document
  with 10+ pages (readout widening by a digit), the light theme.

## Tooltips and help tips (`Tooltips.qml`, `PlainTooltip.qml`, `RichTooltip.qml`, `HelpPopup.qml`)

- **Plain tooltip** on every `BarButton` / `IconButton` (and `MenuCheckRow`, `StepperField` where ugui had a
  tooltip): M3 plain tooltip with the androidx Compose material3 values (`Tooltip.kt`,
  `tokens/PlainTooltipTokens.kt`): `inverseSurface` / `inverseOnSurface`, 4 corners, 8 x 4 padding, min 40 x 24,
  max 200 wide, bodySmall 12/16, 4 from the anchor. All `tooltip*` tokens. Compose shows a hover tooltip on Enter
  with no delay; here `tooltipDelayMs` 500 (asked for a short delay), skipped when moving straight to the next
  button. Below the anchor in the window's top half, above it in the bottom half, clamped.
- **One shared tooltip** (ugui's `Tooltips::inst`): buttons report to the `Tooltips` singleton through
  `TooltipHover` (a `HoverHandler`), the single `PlainTooltip` in `Main.qml` reparents itself into
  `Overlay.overlay` at `tooltipZ`, so buttons inside menus and dialogs get one too, and it takes no input.
- **Hover only**: `HoverHandler.acceptedDevices` Mouse | TouchPad | Stylus - touch has no hover, so a finger
  never shows one (long press already means something on some buttons). A press hides it until the pointer
  leaves and comes back. A button disabled under the pointer drops it.
- **Text is the core's**, so translations match ugui: `CoreAction.tooltip` (new `SumiHost::actionTooltip`: the
  action's `tooltip`, else its title - ugui's `Menubar::addAction`) plus `CoreAction.shortcut` in parentheses;
  buttons with no action use ugui's own `setupTooltip` words through `SumiCanvas.translate()` (keyed by the
  English). A second line after `\n` is ugui's `altTooltip` (right click / long press: "Edit", "Enter Zoom").
- **Help tips**: ugui's `oneTimeTip`/`setupHelpTips` set (ghostpage, scalesel, rotatesel, movesel, imagesel,
  rectsel; `flags1`) is compiled out (`ONE_TIME_TIPS` is never defined: "disabled for now awaiting further
  consideration"), so not ported. The one live tip is the **History tip**: shown the moment there is something
  to undo, once per session, only while `historyHintDone` is 0, hidden when the History panel opens; the panel's
  first landed step sets `historyHintDone` (unchanged). Here an M3 rich tooltip (`RichTooltip.qml`: Compose
  `RichTooltipTokens`, `surfaceContainer`, 12 corners, 16 padding, titleSmall subhead, bodyMedium text, max 320)
  under Undo - below the quick settings when they show - with ugui's text; a tap on it dismisses it, and so
  does **the next press on the page** (`canvasPressed`; an M3 persistent tooltip goes on a tap outside). ugui's
  arrow popup stayed until the panel was used, which here left the card over the writing for the whole session
  (audit 2026-12-09, seen live). The press that drew the first stroke enables Undo itself and is reported right
  after (`syncFromCore` then `canvasPressed`), so presses only count from the next event (`historyTipArmed`, set
  by `Qt.callLater`) - without that the tip never showed. Checked: shown after the first stroke, gone with the
  second. It sits under popups (`richTooltipZ` -1 in the overlay) and is suppressed while the row's Help is open.
- **Options rows' Help** (user request: the quick settings lost ugui's help, and the Qt icons differ): ugui
  ends each options row with a Help button (`createHelpButton`) whose popup lists every item - icon, name,
  description. `OptionsRow` now ends every row with Help opening `HelpPopup` (a rich tooltip card under the row,
  closed by a tap anywhere or Escape) listing the row's items **with the Qt row's own icons** (a swatch dot and
  a preset bar for the pen row), ugui's names and descriptions translated through the core. Reworded only where
  the Qt row differs: the pen row's Color entry is new (ugui had none), Center on Line says "Marker and tape",
  More Options lists what the Qt menu holds (tip, pressure, snap, draw lines, settings), and ugui's Close entry
  is dropped (no Close button; tapping the tool again hides the row). Toggles without an action carry ugui's
  `setupTooltip` text in the entries' `tip`.
- Verified in the agent display (fresh scratch HOME, no `--library`): tooltips on the home Select and Settings
  buttons (below / above), Erase "(3)", a preset "Pen width: 6.0 / Edit", Time Range, Erase along ruling; History
  tip after the first stroke, under the quick settings, hidden under Help, gone after a History drag; Ctrl+Q
  saved `historyHintDone` 1 and after a relaunch a stroke showed no tip; pen and eraser Help popups; the Help
  button toggles closed. Hover needs a held pointer (`agent-pointer hold`, agent-display.md). Not verified: a
  pen hovering, touch (no tooltip expected), the light theme, translations other than English.

## History panel (`HistoryPanel.qml`; ugui: [history-panel.md](history-panel.md))

![four steps undone mid-drag: the Undo / Redo lane armed, -4, the first-run hint under the lanes](images/qt-history-panel.png)

ugui's `ButtonDragTimeline` (the History button's drag ruler) on the Qt toolbar's Undo and Redo buttons. Same
behaviour: two lanes (Undo / Redo, Select recent), ticks one per step sliding under a fixed mark, **drag right
undoes, left redoes**, steps only once the pointer is inside the lanes, the first landed step locks the lane,
one tick of drag (`historyTickSpacing` 20 logical px) is one step, holding within `historyEdgeSize` of the
window edge keeps stepping (`historyEdgeRepeatMs`), refused steps pin the true end, the Select lane's range is
`undoSteps` back and 0 forward, the hint is retired by the first step that lands (`historyHintDone`, shared
with ugui) at the end of that gesture.
- **Same code as ugui**: the panel's three lambdas (`getRange`, `onStep`, `onAltStep`) moved into
  `MainWindow::historyRange`, `historyStep` and `recentSelectStep`, which ugui's lambdas now call and
  `SumiHost::historyRange/historyStep/recentSelectStep` wrap (`SumiCanvas.historyStepsBack/Forward`,
  `historyStep`, `recentSelectStep`, each step `afterCore`). So every step is a real `ID_UNDO`/`ID_REDO`
  through `ScribbleApp::doCommand`, the canvas follows live, and **a release leaves the document where the drag
  put it** - there is nothing to commit. `recentSelectStep(0)` on release after a select scrub shows the
  selection bar, as ugui.
- **Entry differs from ugui on purpose.** ugui has one History button whose *press* opens the panel (a tap that
  never moved is still an undo). The Qt bar keeps separate Undo and Redo buttons, so a panel flashing on every
  tap would be noise: a tap is one undo / redo, a **drag past the drag threshold** (any direction - the way
  down into the lanes) or a **long press** opens the panel for the rest of that press, and a **right press**
  opens it locked to Select recent (ugui's right click). ugui's long press locks Select recent; here a long press
  is how touch opens the panel at all, so it opens unlocked and the lane is chosen by position. Either button
  opens the same panel; each is enabled by its own action, so with nothing to undo the panel is reached from
  Redo.
- `BarButton` grew `tracksPress` (+ `pressStarted(secondary, scenePos)`, `pressMoved`, `pressHeld`,
  `pressEnded`, `pressDragging`): the whole press in scene px, `preventStealing` on, right button accepted; a
  press that dragged or was held is not a click. `hasDrag` (the zoom button's sideways drag) is unchanged.
- **Lane padding**: the ruler (name, count, ticks) is inset `historyLanePaddingH` (20) from each rounded end of
  its lane, on top of the toolbar padding; the ticks are clipped at that inset, not at the lane's edge.
- **Look**: connected toolbars stacked under the bar where the quick settings were (they fade out while it is
  open; the bar's bottom corners go inner), as wide as the bar. Each lane is a `ToolbarSegment`; the armed one
  takes `historyLaneArmed` = `currentContainer` (where you are) with its name bold, the other keeps
  the toolbar's content color with `outline` ticks (`historyLaneTick`). The mark is `historyMark` = `selectedContainer` (primary); ticks and the history's
  ends (heavier, taller - not brighter, as ugui) in one colour. The step count ("-4", or the
  number of strokes selected) sits centred over the mark once the lane has moved. The hint is a third, shorter
  segment (`historyHintHeight`). `ToolbarSegment` grew `containerColor` and `barHeight` for these. All sizes and
  colours are `history*` tokens.
- The ruler is the bar's width, not ugui's `2*max(back, fwd) + 1` ticks: a stacked toolbar is as wide as the one
  it sits on, and the ticks simply stop at the history's ends, so lopsided histories still show both ends while
  they fit (about 12 ticks either side at the bar's width).
- Verified in the agent display (scratch library, a new notebook, six strokes): a drag from Undo into the Undo /
  Redo lane, four ticks right - four strokes gone during the drag, still gone after release, Redo enabled; a
  drag from Redo two ticks left - two back; the hint gone from the second gesture on; a plain tap on Undo -
  one stroke; a drag into Select recent - the last three strokes selected live, the refused fourth step pinned
  the end, release showed the selection bar; a long press with no movement opened the panel and its release
  undid nothing. Not verified: the right press (agent-display drives the left button only), the edge
  auto-repeat, touch, the light theme. Not ported: translation of the lane labels and hint. ugui's
  unprompted arrow tip on the button is now ported: "Tooltips and help tips" above.

## Tab management (`TopBar.qml`, `TabChip.qml`, `TabsView.qml`; core: [editor-tabs.md](editor-tabs.md))

Parity with the ugui tab bar. Host calls `SumiHost::moveTab(from, to)` and `renameTab(idx, name)` (`SumiCanvas::moveTab`,
`renameTab`); the core got `ScribbleApp::renameTabToName` / `renameTabTo` (`renameTab` is now the prompt plus that,
so ugui behaves as before).

- **Reorder along the top bar.** A `TabChip` drag past the drag distance goes to `TopBar.dragTab`: while the pointer
  is inside the bar vertically it is a reorder (the chip follows the pointer, clamped to the row, the chips it
  passes slide one slot aside on the spatial spring, `dragIndex/dragTarget/dragShift`); leaving the bar downwards
  is the split drop as before (`tabDragMoved`/`tabDropped` to `SplitPanes`), and coming back calls
  `splitPanes.cancelTabDrop()` (`tabDragInBar`). Release inside the bar = `canvas.moveTab`. The active tab follows its document.
- **Order persists** as the core's `openTabs`: `ScribbleApp::moveTab` now also calls `saveConfig()` +
  `writeConfigFile()`, so a kill -9 right after a move keeps the order (ugui wrote it only on quit).
  Trap met while testing: `--library DIR` disables config saving, so persistence can only be tried without it
  (the scratch HOME run uses `build/write.xml`, debug builds read it beside the binary).
- **Tab menu** (`tabMenu` in `Main.qml`, `MenuPopup`): the ugui `onTab` menu - tap the active tab again (or right
  click it) for Rename (`TextDialog`, `canvas.renameTab`: saves under the new name, old file removed, undo history
  kept) and Manage Tags... (a `TagMenu` on the open notebook, ticks go to `setNotebookTags`). ugui has nothing else
  (close is the x on the active tab), so Close Others and the like were not invented.
- **Sidebar Tabs view** (`TabsView.qml`, `SidebarRow` rows): shown only while `topTabBar` is off, as in ugui
  (the bar replaces it); with it the view switcher has four segments, the inactive ones icon-only. Row = switch,
  x = close, + = the library, drag a row up/down to reorder (`DragHandler`, a `pageDropBar` shows the landing
  place). Dragging a row onto the canvas to split is not wired (use the top bar).

Verified in the agent display (3 notebooks made through the UI): Alpha dragged to the end of the bar and back
(order kept, active tab followed), tab menu, Rename Charlie -> Delta (file renamed, no old file), a tag created
and ticked (shown on its library card after a restart), Bravo dragged down-right onto the canvas still splits, Ctrl+T unsplit,
order restored after relaunch and after kill -9, sidebar Tabs view with `topTabBar` 0 (row drag, row click).
Not checked: touch/pen drags; a mid-drag screenshot (the stroke tool cannot capture during a drag).

## Split view (`SplitPanes.qml`, `sumipane.*`; core: [editor-tabs.md](editor-tabs.md))

Two document views side by side, the ugui app's `scribbleAreas[0..1]`. The core part is unchanged: the
second `ScribbleArea` is still made, shown and closed by `MainWindow::toggleSplitView`, `openSplit`,
`closeSplit` and `setActiveArea`; tabs, saving and `closeTab` all already handled two panes.

**Design: one `SumiPane` item per `ScribbleArea` (option a), not one canvas drawing both with the core's
divider (option b).** The host was one item for one area, but the area count was never the hard part:
`hostRender` already drew an area into an item rect at origin 0, and input already went to an area. So
`SumiCanvas` keeps everything it owned (core start-up, pump, state, the QML overlays' coordinate space)
and stops being the pane; `SumiPane { canvas; pane }` items, children of it in `SplitPanes.qml`, are. Why
not (b): the ugui divider, focus ring and placeholder are widgets that are never laid out in the host, so
(b) would have meant hit testing and drawing ugui chrome inside one blit, and QML could not have put the
connected-surface gap, the drag handle and the pane chips between the halves. With (a) the split is
ordinary QML layout and the core sees two plain areas.

- **Render**: `SumiCanvas::renderCanvas` gives `SumiHost::render` the rect of every visible pane;
  `Application::hostRender` resizes each area to its rect, runs `ScribbleView::prepareLayers` **once**
  (it walks every view; a call per pane prepared both twice), then draws each pane in its own frame into
  **its own FBO** (`nvglFB` and `hostPaneFB[1]`: one shared FBO would be reallocated twice a frame once the
  divider makes the panes differ) and blits it. Each FBO is retained: a pane that did not change is only
  copied, not drawn (see "Pan and zoom performance").
- **Input**: `SumiPane` forwards mouse, hover and wheel to `SumiCanvas::paneMouse/paneHover/paneWheel`,
  which call `SumiHost::pointer(pane, ...)` / `wheel(pane, ...)`. A press in the inactive half makes it
  active (`setActiveArea`) and still draws, as the ugui pane's FOCUS_GAINED did. The wheel scrolls or zooms
  the pane under the pointer without activating it, as in ugui. `Application::hostPaneArea` is the one gate:
  pane 1 counts only while `win->splitState > 0` (the area outlives an unsplit).
- **Positions from the core are the active pane's** (selection popup, Paper Patch panel):
  `syncFromCore` adds `activePaneOffset()`, so `SelectionBar` and `RegionPanel` keep working in canvas
  coordinates. A pane moving or resizing (divider, layout) sets `m_panesMoved`; the next frame re-reads them.
- **Opening**: the core's actions (`actionSplitView`, Ctrl+T, checked while split; `actionSplitV12/V21/H12/H21`
  in the View menu's "Split Layout") and a **tab dragged off the top bar onto the canvas** (`TabChip`
  drag signals → `TopBar.tabDragMoved/tabDropped` → `SplitPanes.previewTabDrop/dropTab`). The drop works as
  ugui's: unsplit, the second pane opens at the nearest edge of the pane (`SumiHost::tabDropEdge` =
  `nearestDropEdge`) showing the tab; split, the tab replaces what the pane under the pointer shows. The
  preview is that half (or the whole pane) in `splitDropPreview`. `ScribbleApp::dropTabOnCanvas` was split:
  `dropTabOnArea(idx, area, edge)` is the drop once pane and edge are known, called by ugui (from widget
  bounds) and the host (from pane items). Reordering along the bar: see Tab management.
- **The fresh second pane** shows ugui's placeholder choice (`splitPlaceholderShown`): "Open Document…"
  dismisses it and opens the library; a document picked there opens into the active pane, which is the new
  one. "This Document" keeps the active document in both.
- **Closing**: each half's chip has an X (`SumiHost::closePane`). Pane 1 closes through the toggle (ugui's
  `closeSplit`); closing pane 0 is new (`ScribbleApp::closePane(0)`): pane 1's tab and view move into pane 0
  (`switchToTab(idx, first)`, a save point), then the toggle closes pane 1 and the view is restored. An
  untitled document in pane 1 is no tab, so then pane 1 closes instead. Ctrl+T and the View menu unsplit too.
- **Look** (tokens `split*` in `Tokens.qml`): the halves are connected surfaces - `splitGap` (8, the
  pane margin) of `windowFrame` between them, the facing corners rounded `splitInnerCorner` by
  `PaneCorners` (now with per-corner flags), outer corners the pane's own. The M3 pane drag handle (4 x 48,
  12 wide while dragged, `outline`) sits in the gap; its band is `splitDividerHitSize` 24, each half at
  least `splitMinPaneSize`. The active half has a `splitMarkerWidth` ring and its chip (bottom left, title +
  close) in `currentContainer` ("where you are"); the other chip in `chipContainer`. A tap on a chip
  activates that half. The divider position is QML state (`fraction`), reset to half on each split, as ugui.
- **Toolbars stay one set**: tools, colour and width are app-wide in the core; actions, undo, page
  indicator, tabs, sidebar lists all read `activeArea()`, so they follow the active half with no change.
  The active half's document is the active tab (`activeTabIndex()` is the active document's).
- **Trap: "Cached bounds are wrong"**. `ScribbleWidget::bounds()` is the area's `screenRect`; the ugui tree
  caches node bounds, and the host resizes areas behind its back. Once the divider had resized a pane, the
  next `toggleSplitView` (it asks the layout container for bounds) hit the debug core's assertion and
  aborted. `hostRender` now `invalidateBounds()` the area widget's node on every resize.

Verified in agent-display (two new notebooks, Alpha and Bravo): Ctrl+T (top/bottom) with the placeholder,
"This Document", the Alpha tab dropped on the bottom pane; a stroke in each half and Ctrl+S in each - both
`.svgz` files grew; the active ring, chip and tab follow a press in the other half; Ctrl+Z undid only the
active half's stroke; the highlighter picked while the bottom was active drew in the top on the next press;
Ctrl+= twice zoomed the top half only and the wheel scrolled the inactive bottom half alone; divider dragged;
pane 0 closed by its chip after a divider drag (Alpha stayed); View → Split Layout → Split L/R; "Open
Document…" put Alpha into the new right half; closing the Alpha tab shown on the right moved that half to
Bravo, no crash; Ctrl+T unsplit; the Bravo tab dragged to the right edge (the preview showed the top half
mid-drag, then the right half) split left/right; a rectangle selection in the right half put the selection bar
under it. Not checked: a pen (no tablet here), a selection or patch dragged across the divider, Paper Patch
panel in the second pane, a split with the sidebar pinned (outer corners).

## Touch (`SumiCanvas::touchInput`, `Application::hostTouch`; core: [touch-input.md](touch-input.md))

Fingers reach `ScribbleInput` exactly as SDL fingers do in the ugui app, so everything finger related is
the core's and none is written again in QML: pan or draw (`singleTouchMode`, which switches to pan by itself
when a pen is first seen), pinch zoom (`multiTouchMode`), the two finger tap (undo), click / double tap /
the tap-to-paste popup, the pen cancel and `isTouchAccepted()`. There is **no three finger gesture**: the
core has none (`doTwoFingerTap` is the only one), so none was added. `palmThreshold` is only compiled in on
iOS/Android (`#if` in `doInputEvent`), so on Linux palms are rejected only by the "pen is down" rule below,
as in the ugui app on Linux.

- **`SumiHost::touch(pane, event, fingerId, x, y, pressure, diameter)` → `Application::hostTouch`** is
  `SvgGui::sdlTouchEvent`'s bookkeeping, using SvgGui's own `touchPoints` / `multiTouchActive` / `penDown`:
  one finger goes out as a plain `SDL_FINGER*` event with `fingerId = SDL_BUTTON_LMASK` and a touch id that is
  neither the mouse nor a pen; a second finger, any finger while the pen is down, or a cancel turns on
  multitouch, and until the last finger lifts every finger event is one `SvgGui::MULTITOUCH` carrying all of
  them (a released finger is erased only after that event is sent). `sdlTouchEvent` itself cannot be called:
  it hit tests the never laid out ugui window. Left out: its long press timer (`doLongPressAction` is empty in
  `ScribbleView`) and `pressedWidget` (the Qt side keeps a gesture on one pane instead).
- **The pen sets `gui->penDown`** in `hostPointer` (down/up), so fingers during a stroke are multitouch and
  `isTouchAccepted()` refuses them - a resting palm neither pans nor draws. A pen cancel (`POINTER_CANCEL`,
  from a stylus touch point's `TouchCancel`) is sent the way SvgGui sends it: as `MULTITOUCH` whose points
  are the fingers, which is where `ScribbleInput` recognises it.
- **Taken in the window event filter, not as `SumiPane` touch events.** A gesture belongs to the pane its
  first finger landed on (the pen's pane while the pen is down), and every later finger joins it wherever it
  lands - over the other pane or a toolbar - because SvgGui sends every finger to the canvas once multitouch
  has begun. Qt Quick would hand each point to the item under it. Positions are mapped into the gesture
  pane's coordinates even outside it (as ugui's are relative to the pressed widget). Note the core then
  ignores a two finger gesture whose **centroid** starts outside the view (`touchacceptrect` in
  `panZoomMove`), so a pinch with one finger in each half zooms only if the centre is in the first finger's
  half - same in ugui.
- **A gesture whose first finger lands on a QML control is Qt's** (`paneAt` is not a pane): the filter
  passes all of it through, so buttons work by touch (Qt synthesizes their mouse press). `SumiPane` ignores
  mouse events whose device is a touch screen, so such a gesture's later fingers over the canvas never draw
  through the mouse path.
- **A stylus reported as a touch point** (device pointer type Pen/Eraser on a touch screen) takes the pen
  path (`penInput`, shared with `QTabletEvent`), whatever the finger setting. Touchpad touches stay Qt's.
- `TouchBegin` with fingers still held by the core (their end never arrived - a message box held the input)
  cancels them first; `TouchCancel` cancels every finger (the core reverts a pan or zoom in progress and
  drops a finger stroke). Pressure is 1 unless the screen reports it; the contact diameter is passed when the
  device has `Capability::Area`.

**The overlay trap (fixed 2026-12-09; it broke every finger and pen, desktop and iPad).** Qt Quick Controls'
overlay (`Overlay.overlay`) is visible, full window and accepts every button whenever it has *any* child item
(qquickoverlay.cpp, constructor and `itemChange`), and a visible overlay installs itself as an event filter on the
window and returns true for every touch event and left mouse press, delivering them to Qt Quick itself
(`QQuickOverlay::eventFilter`). `PlainTooltip.qml` lives in the overlay for good, so: (1) the window filter,
installed earlier and so run later, never saw a finger - Qt Quick turned it into a mouse press that `SumiPane`
drops (`fromTouch`), so a finger did nothing on the canvas while QML controls worked; (2) `topmostInputItem` hit
the overlay, so `paneAt` was always null and every tablet press was left to Qt, which synthesized a mouse press
with no pressure - the Pencil drew as a mouse (or panned: a config with `penType` detected has `mouseMode` pan).
Now the filter is on the **application** (`qApp->installEventFilter`, run before any object's filters;
`eventFilter` still looks only at the window's events), and `topmostInputItem` counts the overlay only while a
popup is open (a visible `QQuickPopupItem` child) - then the press is Qt's, as a popup needs.

**Touch positions are `QEventPoint::position()`**, not `scenePosition()`: at the window filter Qt has set the scene
position to the *global* one (qguiapplication.cpp `processTouchEvent`: "make the *scene* position the same as the
*global* position"); Qt Quick fixes it only later (`translateTouchEvent`). Same in cage (window at 0,0), off by the
window's position anywhere else.

**What Qt 6.12 on iOS delivers** (qtbase `src/plugins/platforms/ios`, tag v6.12.0): fingers as `QTouchEvent` from
one device, `"touchscreen"` (`DeviceType::TouchScreen`, `PointerType::Finger`, `Capability::Position`, plus
`Pressure` only on 3D Touch screens - never on an iPad), point ids counting up, no contact size
(`area` is a zero size rect, so `palmThreshold` cannot work; the pen-down rule still rejects a palm during a
stroke) (qiosintegration.mm 82-89, quiview.mm `handleTouches`). The Pencil (`UITouchTypePencil`) is kept out of the
touch points and sent as `QTabletEvent` (Press/Move/Release from its coalesced touches, hover as TabletMove with no
button) on device `"Apple Pencil"` (`DeviceType::Stylus`, `PointerType::Pen`, pressure, tilt, rotation, hover)
(quiview.mm `touchesBegan`, `handleTouches`, `handleTabletEvent`), pressure `force / maximumPossibleForce` (0 on the
first touch); the iOS plugin turns off platform mouse synthesis for it, so Qt makes a mouse event only from an
*unaccepted* tablet event (qiosintegration.mm 91, qguiapplication.cpp `processTabletEvent`). The host scales the
pressure to the ugui app's `force / 2` (`tabletPressure`), and on iOS only a `SumiPane` mouse event from a Stylus
device is drawn as the pen (`paneStylusMouse`, with the last tablet event's pressure) in case a tablet press is
ever left to Qt again. A touch point from a Stylus device or with a Pen/Eraser pointer type takes the pen path.

**A pen tap outside a popup (fixed 2026-12-10; the Pencil opened menus but never closed them).** With a popup open
`paneAt` is null (the overlay counts), so the `QTabletEvent` went on to Qt - where the overlay's window filter
handles a tablet event by `QQuickOverlayPrivate::eatEventIfBlockedByModal`, which asks each popup's
`overlayEvent`, and a **modal** popup (every menu here: `MenuPopup`, `MenuPanel`, `TagMenu`, `PickerPopup`, the
dialogs) simply *accepts* a TabletPress/Move/Release outside it (qquickpopup.cpp `overlayEvent`). Accepted, Qt
makes no mouse press from it, and `closePolicy` (CloseOnPressOutside) only ever looks at mouse and touch: the menu
stayed open and nothing drew. A finger is a touch event the overlay handles itself; a mouse press reaches the
overlay item, which closes the popup and takes the press. Every platform the Qt build runs on (iOS, xcb, Wayland)
turns platform mouse synthesis for tablets off, so desktop tablets had the same bug. Now `tabletInput`, when a
pen *press* misses every pane while `popupOpen()` (the overlay, a child of the content item, has a visible
`QQuickPopupItem`), returns true from the application filter (so Qt Quick never sees the tablet event) and
leaves the event *unaccepted* (`tabletToQtMouse`) - QGuiApplication then makes its usual mouse event from it
(`processTabletEvent`, `AA_SynthesizeMouseForUnhandledTabletEvents`, source `MouseEventSynthesizedByQt`, the
pen's device), which goes through the overlay exactly like a mouse press: the popup closes per its policy, a
modal popup's overlay keeps the press off the canvas, and a pen tap *inside* a popup works as before (Qt
synthesized the mouse there already). `m_penToQtMouse` sends the stroke's moves and release the same way until
the release. Nothing is added to a stroke on the canvas: the check runs only after `penInput` refused a press.
Verified (agent display, xcb) with `SUMI_TOUCHTEST` `tablet` lines (a Stylus/Pen `QTabletEvent` via
`handleTabletEvent`; `tablet nosynth` sets what the iOS plugin sets): with the editor's overflow menu open, a pen
stroke on the canvas closes it and draws nothing (log: `TabletPress -> Qt mouse (popup open)`, then Qt's
`MouseButtonPress ... hit QQuickOverlay`), the same as a mouse drag there; a pen tap on Theme... opens the Theme
dialog; a pen stroke with no popup still draws (`-> pen`). With the new branch disabled the menu stayed open
(`-> Qt (not over a pane)`, no mouse event after it) - the reported bug. Not tried on a real iPad or tablet.
**touchtest trap**: xcb deletes every registered input device it does not find on an XI2 hierarchy change
(`xi2SetupDevices`), and each agent-display click adds a virtual pointer, so a device made at start-up dangles by
the first `tablet` line (SIGSEGV in `processTabletEvent`); the tablet device is a `QPointer`, remade when gone.
The touch screen devices made at start-up have the same exposure and were left as they are.

**Input diagnostics** (Settings > Advanced > Expert > Input diagnostics; config `inputDiagnostics`; env
`SUMI_INPUT_DIAGNOSTICS=1`): `InputDiagnostics.qml` over everything shows the last 16 pointer events the window
filter saw - type, `DeviceType/PointerType 'name' #systemId`, point count, pressure, window and global position, the
path (`pen`, `touch`, or `Qt (reason)`: not a touch screen, gesture began on a control, not over a pane, core busy)
and for a press the item `paneAt` found; a pane adds `pane N press -> mouse | pen (from Qt's mouse) | ignored (...)`.
Moves of one gesture are one line counted up; every line also goes to the log (`input: ...`, the device console on
iOS).

**Verified only with synthetic touch** (no touch screen in the agent display; cage's headless output has no
touch seat, and a uinput device would land on the user's real session, not cage). `touchtest.{h,cpp}`
(debug builds with Qt GuiPrivate; env `SUMI_TOUCHTEST=<command file>`) feeds
`QWindowSystemInterface::handleTouchEvent`, the entry point xcb uses for XI2 touch, so Qt's delivery and the
filter run as for a real screen. Checked that way (screenshots): one finger draws with a fresh config; two
finger tap undoes it; three fingers do nothing; pinch 200 → 500 px gave 250% and back to 100%; two finger
pan; a held finger stroke dropped by `TouchCancel`; a stylus-type touch point draws and flips one finger to
pan; a finger pressed and moved during that stylus stroke is ignored (stroke continuous, no pan); QML buttons
(page size, New Notebook, Create, "This Document") tapped by touch; split: a pinch with the second finger in
the other half zooms only the first half, a finger in the other half makes it active. Not checked: a real
touch screen or real stylus, palm size (`palmThreshold` is off on Linux anyway), tap-to-paste. The floating
sidebar's close-on-press now works by touch and pen as in ugui (closes *and* the stroke draws) - see
"Sidebar", "Press-through areas".

## Crop dialog (`CropDialog.qml`, `cropprovider.*`; [screenshot.md](screenshot.md))

The selection bar's Screenshot (Copy, Share, Add to page) and Edit Image (Apply) open a QML port of the
ugui `ImageCropDialog`. The core still does everything but the interaction, so the result, the kept
original (`__crop`/`__croporig`) and the single undo step are ImageCropDialog's.
- **Split around the dialog**: `captureScreenshot` and `editSelectedImage` became
  `prepareScreenshot`/`finishScreenshot` and `prepareImageEdit` (+ the existing `applyImageEdit`). The ugui
  build runs prepare, the modal dialog, then finish, as before. The host build calls
  `SumiHost::openScreenshotCrop`/`openImageEditCrop` (`qthost/qthost_core.h`, the core-only half of the
  boundary), which keep a `CropSession` (area, capture or edit request, the pixels, the layers). The start
  and accept rules (`screenshotStartShape`, `editStartShape`, `cropStartRect`, `acceptedCropShape`) moved out
  of the ugui classes into `screenshot.cpp` functions both dialogs call.
- **Opening is polled**: the session's kind and revision are in `uiStateHash`; `SumiCanvas.cropKind` /
  `cropRevision` follow it and the dialog opens itself when `cropKind` turns non-zero (no signal from the core).
  `finishCrop` re-checks what ugui re-checks after its modal loop: the area is still active, the screenshot's
  page is still at its number (`screenshotSourcePage`), the image is still the selection. A screenshot of an
  area with nothing selected clears the dashed area when the dialog closes, either way (ugui did it in
  `screenshotSelection` after the blocking dialog).
- **Image**: `image://crop/<revision>` (`CropProvider`, the `PaperProvider` pattern) is the session's RGBA at
  full size; QML scales it. A layer toggle is `setCropLayers`, which renders again at the same size and bumps
  the revision, so the crop (in image pixels) stays.
- **Interaction in QML**, the `ImageCropWidget` rules: four corner handles that may not cross the opposite
  edges (`minCropPx` from the core's `CROP_MIN_PX`); polygon presses add a point, or insert into an edge
  within `cropEdgeTouchRadius`, and the new point is dragged; handles hit within `cropTouchRadius`. The
  rounded outline comes from the core (`cropOutline` = `roundedOutline`), so the preview is the cut. The
  shade is a `Shape` with two `PathPolyline` subpaths, odd-even (a `PathMultiline` reported a binding loop).
- **Look**: header (close, title, text-button choices), the image on its own surface (`Tokens.cropBackdrop`:
  dark `surfaceContainer`, a step below the dialog's `surfaceContainerHigh` - `surfaceContainerLowest` was near-black;
  light keeps `surfaceContainerLowest`, white; a transparent capture shows on white paper, there is no checker), then the shape bar as three connected `ToolbarSegment`s (hint + Rectangle/Polygon, rounded icon +
  radius slider, Remove last point) and the layer toggles as a connected button group (Settings' choice
  look, a check while on). `ToolbarSlider.qml` is the Paper Patch panel's slider, now shared. Enter =
  Add to page / Apply, Escape and X cancel.
- Verified in the agent display: rectangle widened past the selection, Ruling toggle re-render, Add to page
  (image at the view's centre, selected), undo and redo of it as one step each, Cancel (selection kept),
  Copy (Paste enabled), Edit Image reopening the kept original with its crop, a rounded polygon applied
  (pixels kept in place), reopened with its polygon and radius, uncropped back to the whole capture, and
  undo of that. Screenshots of a convex and a concave rounded polygon.
- Not verified: Share (no portal in the agent display), Keep white (needs a PDF background; built since "PDF import"),
  a pen on the handles, the mouse wheel. The ugui build's dialog was only compile-checked after the split.

## Document scanning (`ScanDialog.qml`, `CameraDialog.qml`, `scanprovider.*`; core: [document-scanning.md](document-scanning.md))

Scan Document (the "+" menu) and Scan Document as Page (the Add Page menu) run the core's own capture and
imaging; QML shows the steps. The pages that reach the document are the ugui dialog's: same detection, warp,
enhance, output size, insert path and single undo step. **The steps are not the ugui dialog's** (Dec 2026, as the
user specified; document-scanning.md "The Qt host's flow"): capture -> **review** (the corners, Retake / Done) ->
**pages grid** (every page so far plus a "+" page that captures the next one) -> Done inserts the set.

![pages grid: 8 pages, scrolled to the "+" page](images/scan-qt-grid.png)

- **One model, two frontends.** The ugui `ScanDialog`'s state and logic moved into `ScanModel` (`scandialog.h`,
  no widgets): the photo, quad, filter, quarter turns, the pending set (`PendingScan`, photo kept as JPEG),
  `render()`, `commitCurrent()`, `editPending()`, `discard()`, `takeResults()`. The ugui dialog now drives a
  `ScanModel` (its `ScanCornerWidget` edits the model's quad in place); the host keeps one in a `ScanSession`.
- **Entry**: `ScribbleApp::finishScan()` in host builds calls `SumiHost::receiveScanPhoto(photo, asPage)`
  (`qthost_core.h`) instead of the modal dialog: the first photo opens the session, a photo arriving while one
  is open ("+" or Retake) joins it as a new review step. The step (`SCAN_CORNERS` review / `SCAN_GRID`) lives in the
  session, not in QML, because the camera's Capture (and on iOS the camera sheet) delivers a photo later, from
  outside the dialog. `scanState()`'s
  revision is in `uiStateHash`; `SumiCanvas.scanStep`/`scanRevision` follow it, and the dialog opens on a
  non-zero step and closes on zero.
- **The steps**, in `qthost.cpp`: the review's Done commits the page (`commitCurrent()`) and always shows the
  grid, a lone page too; the grid's Done inserts the set (`insertScanPages()` as pages,
  `ScribbleArea::insertImages()` as images, one undo step either way). Retake (`scanRetake`, `ScanModel::retake()`)
  and the grid's "+" (`scanAddMore`) both show the grid and call `captureScan()`: the file picker waits inside
  that call (nested loop, as every host picker), the camera dialog and the iOS sheet return at once and the photo
  comes back later through `finishScan()`. So while a capture is out the grid is behind it, and a cancelled
  capture leaves the grid (with only "+" when the set is empty). A Retake of a page reopened with Edit Corners
  replaces that page (`replaceIndex`; the review's title names it, "Page N"). Back from the review drops the photo
  (to the grid, shown only when there are pages); Cancel / Escape drop the whole set and close any camera.
- **Grid edits**: Edit Corners (one picked), **Rotate** (`scanRotate(indices)`, any picked) and Discard; the
  **filter** is the set's, a connected choice group under the grid (`scanSetFilter` redoes every page whose filter
  differs, and later photos take it). Rotate and filter use `ScanModel::restyle()`, a full render per page from its
  stored photo, on the GUI thread: over 3 s for 8 pages of 1600x1200 in the Debug (-O0) build. A busy indicator
  or a lazy render (thumbnails now, results at insert) would be the next step if it is slow on the iPad.
- **Images**: `image://scan/photo|thumb/<i>|camera/<revision>` (`ScanProvider`, the `CropProvider`
  pattern). The photo is served full size and cached (`cache: true`, unique revision per photo) so the
  magnifier shares the texture. There is no preview any more (the filter step is gone): the grid's thumbnails
  are the result.
- **Corner editor, ugui's rules in QML**: a press anywhere grabs the nearest corner (no hit radius), the
  corner moves `scanDragRatio` (0.4) of the pointer's travel, a move that would fold the quad is refused
  (`scanQuadValid` = the core's `isConvexQuad`), clamped to the photo. The quad is local while dragging and sent
  on release (`scanSetQuad`). The magnifier (150 px, 3 logical px per photo px, crosshair) sits on the side away
  from the corner, as ugui's loupe.
- **Review controls and source** (Dec 2026): the review has the same filter row as the grid and a floating **Rotate**
  bar over the photo's corner (`ToolbarSegment` + `BarButton`, as the grid's). Rotate (`scanRotate`, which on the
  review step ignores its indices) only bumps `ScanModel::quarterTurns` of the photo in hand; QML shows it by
  turning a `stage` item holding photo, curved outline, corner and side handles, reset chips and magnifier (odd turns swap its sides), so Qt maps a corner
  drag into photo space and nothing is rendered until Done renders that one page. The **filter is the set's**, as on
  the grid: the photo in hand takes it at once (and later photos), the other pages are redone by `applySetFilter()`
  when the review is left (Done, Back, Retake) - not per click, since they are not on screen. Each page remembers
  its source (`PendingScan::fromCamera`, `ScanModel::fromCamera`, passed `finishScan(photo, fromCamera)` ->
  `receiveScanPhoto`): desktop `cameraCapture()` and the iOS Take Photo sheet (`iosLastPickWasCamera()`, set in
  `presentImagePicker`) are camera; the file picker and the Photo Library are imports; Android's chooser cannot say
  and counts as camera. The review's left button is **Retake** for a camera photo, **Back** for an import (back to
  the grid, or a cancel of the scan when the set is empty; it never reopens the camera); the header's Back arrow
  shows only beside Retake. `SUMI_SCAN_SOURCE=camera` is a test hook making picker photos count as camera.

  ![review of an import, Detected badly on](images/scan-qt-review-import.png)
  ![review of a camera photo: Retake](images/scan-qt-review-camera.png)
  ![rotated a quarter turn, filter Greyscale, report saved](images/scan-qt-review-rotated.png)
- **Scan feedback** (Settings > Advanced > Expert, `SumiCanvas.scanFeedback`, config `scanFeedback`, default off): the
  review shows **Detected badly** for a fresh capture (not a page reopened with Edit Corners); see
  document-scanning.md "Scan feedback" for what it saves and where.
- **Curved pages**: a handle per side bends it and slides along it to move the peak, a reset chip (undo arrow) straightens and recentres it; the flattening is a
  Coons patch in the homography's rectified space, so straight sides are unchanged (document-scanning.md
  "Curved pages").
- **Look**: header with Back (when the core allows it) / title ("Page N" on the review, "Scan Document [as
  Page]" on the grid) / close; the photo or grid on its own `scanBackdrop` surface; the bottom row is Retake left
  (review only) and Done right with space between (the ugui rule). The grid is the Pages view's selection look
  (badge on every page, ring when picked, page bottom aligned in a fixed 132x176 slot, number under it); its
  delegate is a `Loader` choosing `ScanCell` or `AddCell`, the "+" page: a `scanAddPage` well filling the slot
  with the `ic_menu_plus` symbol and "Scan page" where the number would be. The grid calls `positionViewAtEnd()`
  (after `forceLayout()`, via `Qt.callLater`) whenever it is entered or its count changes, so "+" is always in
  view; a Rotate or filter change does not move it. The floating bar is connected `ToolbarSegment`s: fixed-width
  count ("2 pages" / "1 selected"), Edit Corners, Rotate (`rotate_right`) and Discard (danger), disabled rather
  than hidden. The filters are a connected choice group (Settings' look, the picked one a pill with a check),
  disabled while the set is empty. Tokens under `scan*` / `camera*`.
- **Camera: the core's backend, not Qt Multimedia.** `captureScan()` in host builds calls
  `SumiHost::openCamera(cameras)` where ugui opens `CameraDialog`; the session holds `Camera::open()`'s
  stream, `CameraDialog.qml` polls `cameraPoll()` every `cameraPollMs` (30, CameraDialog's timer) and shows
  `image://scan/camera/<frameRevision>`. So V4L2's device filtering, the largest frame size and the MJPEG
  Huffman-table fix stay in one place, and Windows/macOS get their backends for free. Capture closes the camera
  first, then `finishScan()`; Choose File... closes it and runs `pickImage()`; several cameras show as buttons.
- **Test hooks**: `SUMI_SCAN_SOURCE=camera` (see above), `SUMI_CAMERA=none` skips the camera (as before); new `SUMI_CAMERA=fail` offers one camera at
  a path that does not exist, so the failure path shows without touching a real webcam. The host picker now
  honours `SUMI_FILE_PICKER=fixed:/a.jpg,/b.jpg` too, round robin (the ugui build already took one path).
- Verified in the agent display with PIL photos (a rotated, perspective-skewed ruled page on a dark wood
  texture, 1600x1200): corners auto-detected on both photos; a corner drag with the magnifier showing (0.4 of
  the travel); the filter step with Black and white and Rotate; Done on a lone page inserted it as an image
  (selected), undo removed it; as pages: Add More twice (3 pending), the grid, Discard of page 3, Edit Corners
  on page 2 (reopened from its photo with its quad), rotated, Done back to the grid with page 2 redone in
  place, Done inserted 2 pages after page 1 (2/3), **one** undo removed both; Escape and the cross cancel and
  a new scan opens afterwards; Back from a new photo's corners returns to the grid without it. Camera with
  `SUMI_CAMERA=fail`: "The camera could not be opened", Capture disabled, Choose File... opened the scan;
  Add More opened the camera over the scan dialog and closing it left the grid. **No real camera frame was
  shown**: the agent display has no camera and the machine's own webcam was deliberately not opened.
- Not verified: a live camera (frames, Capture, switching cameras), the ugui `ScanDialog` at run time after the
  `ScanModel` split (compile-checked only), a pen or touch on the corners.
- **Review + pages grid flow** verified in the agent display (scratch HOME and library, three PIL photos round
  robin through `SUMI_FILE_PICKER=fixed:`, as pages): review with detected corners; Retake swapped the photo;
  Done -> grid with page 1 and "+"; "+" -> review "Page 2" with Back; eight pages, the grid scrolled to the "+"
  on the third row; Rotate on pages 5 and 8 (picks kept); Black and white redid all eight; Edit Corners on page 6
  -> Retake -> Done kept 8 pages with page 6 replaced; Discard of 7 and 8; Done inserted 6 pages after page 1
  (2/7) and **one** Ctrl+Z removed them (1/1). With `SUMI_CAMERA=fail`: the camera dialog opened first, Choose
  File... -> review; Retake reopened the camera over an empty grid and closing it left the grid with only "+"
  (filters and Done disabled); "+" -> camera -> file -> Done; Edit Corners -> Retake -> file showed "Page 1" and
  replaced page 1 (count stayed 1); the cross closed it with nothing inserted. **Not verified: the iOS sheet and
  camera** (no device here). The flow uses the same `captureScan()` -> `showScanImagePicker()` -> `INSERT_IMAGE`
  -> `finishScan()` path the old Add More did, with the grid behind the sheet; on the iPad, check Retake and "+"
  each bring up Take Photo / Photo Library, that Cancel on the sheet or the camera leaves the grid, and how long
  Rotate / a filter change take on 12 MP photos.

## Sidebar (`Sidebar.qml`, `SidebarRow.qml`)

Floating, it closes on a press anywhere over the canvas, except on the sidebar button: that press used to
close it and then reach the button, whose click opened it again.

**State kept across restarts.** Open, pinned, side and view use ugui's config keys (`sidebarVisible`,
`sidebarPinned`, `sidebarLeft`, `sidebarView`; `Main.qml` `loadSidebarState`). There is no width key: the
sidebar is a fixed `Tokens.sidebarWidth` in both UIs, nothing to keep. **Folded outline entries** are new
(ugui forgot them): config string `sidebarFolds` (registered in `scribbleconfig.cpp`; ugui ignores it), JSON
`[{p: document path, k: [entry keys]}]`, at most 200 documents (the least recently changed drop).
`SumiCanvas::outlineFolds()` / `setOutlineFolds()` / `activeDocumentPath()` (host: `SumiHost::tabPath`).
- **Identity.** At run time folds are keyed by the page's `uid` (`collapsedUids`), so moves, nesting and
  deletes no longer clear them (only the new parent of a drop opens); `collapsedPages` is derived for the rows.
  `Page::uid` is per process, so the stored key is the entry's **title + ordinal among equal titles**
  (`"Vektoren\u00011"`), never a row or page number. The core has no persistent page id without writing one into
  the document (`anchorId` exists only once a link targets the page), so an entry renamed while the app is closed
  loses its fold; renamed while open it keeps it (`syncFolds` rewrites the keys at each listing).
- `syncFolds()` runs at each `listsChanged`: a different document loads its folds (waiting for a non-empty outline),
  the same one saves when the keys changed. The config is written at a clean exit, as every other key.
- Verified (agent display, scratch HOME, copy of Mathe): folded two parents, moved the sidebar to the right,
  Layers view, SIGTERM; after the restart the sidebar opened on the right in Layers, Outline showed both parents
  folded.

**Press-through areas** (the floating sidebar's dismiss area in `Main.qml`, the navigation readout's in
`NavigationBar.qml`): a full-canvas `MouseArea` that watches presses and passes them on
(`mouse.accepted = false`). That works for the mouse, which Qt delivers item by item, but the pen and fingers
are taken in `SumiCanvas`'s window event filter, which asks `paneAt()` for the *topmost* input item - and
while the area was enabled, that was the area, not the pane. So a pen or finger press on the canvas went to
Qt: the area closed the sidebar, and the stroke never reached the canvas (the reported bug; ugui closes and
draws). Now such an area declares `readonly property bool pressThrough: true`, `topmostInputItem()` skips
it, the press goes to the pane, and `SumiCanvas::canvasPressed()` (emitted for a mouse press on a pane, a pen
press on a pane, a gesture's first finger on a pane) tells QML instead (`Connections` beside each area). A
pen or finger on a QML control is still Qt's, so the area sees Qt's synthesized press there and closes the
sidebar as before. The area closes the sidebar with `Qt.callLater` rather than from inside the press: turning
it off while Qt is still handing that press on is not something to rely on. Verified (agent display, mouse;
`SUMI_TOUCHTEST` for finger and a stylus-type touch point, which takes the same `penInput()` path as a
`QTabletEvent`): open floating sidebar + mouse, finger and pen strokes on the canvas each close it and draw;
mouse and pen taps on a toolbar tool close it and pick the tool; the sidebar button still toggles; a typed
page readout drops on a canvas mouse press and the stroke draws. Not tried: a real tablet (the user saw the
mouse fail too - not reproduced here, where the mouse already worked; the deferred close is the one change
on that path). Menus from the floating toolbars open
under the toolbar (`EditorMenus.toggleBelowToolbar`, `Tokens.toolbarMenuGap`), not under the button, which
sits inside the toolbar's padding and left the menu touching the toolbar's edge. The gap is `segmentGap`,
like the quick settings row under the tools (user: segmented spacing, not 8 px). On the home screen the
top bar's View button is hidden and the tab strip runs to the overflow button.

The tool's quick settings are shown by default; tapping the tool in hand hides them, and that choice is
kept in the Qt-only config key `quickSettingsShown`. A toolbar button's press spring (`pressWidening` 6,
`pressedCorner` 16, `pressSpring`/`pressDamping`, `minSpringMs` 80) is smaller and faster than the shared
`spatialSpring`, which the sidebar, tabs and switches still use (user: the press was too big and slow).

Hiki's sidebar (`hiki/docs/ui-sidebar.md`) over the core's outline, layer table and pages (user decisions
2026-12-08: Hiki pane + floating; Outline and Layers first, Pages later - now there, "Pages view" below).

- **Pinned is Hiki's frame**: the window turns `surfaceContainer` (the bar shows it, having no
  container), the sidebar is a 288 column on it, and the canvas becomes a pane with `paneMargin` on the
  far sides and 28 corners. The core blits the canvas as a rectangle, which cannot be clipped, so
  `PaneCorners` paints the window colour back over the four corners. **Floating** is the same panel,
  elevated, below the toolbar row; a press elsewhere over the canvas closes it and still reaches the canvas.
  Open, pinned, side and view are the ugui sidebar's config keys (`sidebarVisible/Pinned/Left/View`).
- Top row: Outline/Layers/Pages as a connected button group across the whole width (the tabs' look). The bottom row has pin and side at the start and close (an x) at the end
  (user decisions). The side button is an arrow to the side it would move to (`ic_menu_forward`/`_back`), not ugui's
  docked-panel glyph (user decision 2026-12-27). A section header
  with "+" (outline: an entry for the current page, or rename it if it has one; layers: a new layer).
- **Rows are Hiki's tree rows**: split buttons, 40 high, 16 per level, the current entry/layer in
  `currentContainer`. Extras show on hover **and on the selected row** (Hiki's touch rule: a pen or
  finger has no hover). Outline extras: "…" (menu), chevron folds children. Layer extras: visibility and
  lock (kept visible while hidden/locked), "…". Right click or long press opens the same menu.
- Menus: outline Rename, Indent (nests under the previous entry on its level - the ugui drag without the
  drag), Outdent, Move to Top Level, Delete Entry (never the page); layer Rename, Lock, Hide, Move Up/Down,
  Delete Layer (its ink moves to the current layer; not on the last one). Names come from `TextDialog`.
- Lists come from `SumiCanvas.outline/layers`, rebuilt on a UI-state change while `listsWanted` (the
  outline loads every page once, so not while no sidebar shows it). The state hash takes
  `outline(false)`, the serialized layer table and the current layer.
- **Row drag** (`Sidebar.qml`, the Tabs view's pattern: a `DragHandler` moves the row inside a fixed slot, y only,
  and the row's own press is no click). *Layers*: the layer takes the place of the row it is dropped on
  (`moveLayer(fromZ, toZ)` with the rows' `zIndex`, as ugui's `layerDrag`: the table indices come from the rows'
  data, so a search that hides rows does not skew them); a `pageDropBar` shows where, on the target's edge towards
  where it came from. One undo step. *Outline*: the row under the dragged row's centre (`list.indexAt`) is the
  target and is tinted (`rowDropTarget` at `rowDropTargetOpacity`, ugui's `.drop-target`); drop = `nestOutline(page,
  target)`; dropping on the entry's own parent sends `-2` (OUTLINE_OUTDENT, takes it back out); dropping below the
  last row calls `outlineToTopLevel` (a bar at the list's end; `nestOutline` rejects -1 as a parent); itself and its own subtree are no target. Folds are
  cleared on a successful drop (keyed by page, and the pages moved). One undo step. The list is not interactive
  while a row drags; like ugui, a drag does not autoscroll. A touch drag on a row competes with the list's
  flick - only the mouse path was driven.
- **Search** (bottom row button, a stadium under the header, `sidebarSearchField`): filters outline entries
  (flattened: no chevrons, nothing folded, like ugui's search), layers (by their shown name) and the Tabs view
  (reorder off while filtered). Closing it or switching view clears it. Not on Pages.
- ugui has no merge-layers; nothing to port. Not yet: resizing the width.

**Opening must not load the document.** The outline of a page is known only once the page is loaded, and the first
open used to call `outline(true)`, whichever view was showing: 2.9 s frozen with 200 pages. Now `outline(false)`
lists what is loaded, and only while the Outline view is up (`outlineWanted`) `outlineLoadTick()` loads the rest,
8 ms per 16 ms timer tick and only while nothing is being drawn or scrolled (`restingForIdleWork()`); found entries
appear every 500 ms, "Reading the outline…" stands there until it is done. Page thumbnails wait
`Tokens.pageThumbnailDelayMs` for the opening animation, then come one at a time with a frame between. Measured
(debug build, 200 pages, `SUMI_FRAME_STATS=2` prints `QTSIDEBAR`): lists 2853 -> 3 ms.

## Pages view (`PagesView.qml`, `PageThumbnail.qml`, `PageSelectBar.qml`, `PagesController.qml`)

The ugui Pages view ([page-management.md](page-management.md)) as the sidebar's third view: a two-column
thumbnail grid, tap to go to a page, select mode with a bar, drag to move, delete, PDF/SVGZ/PNG export.
`sidebarView` 2 is Pages, as in ugui.
- **Same core calls as ugui**, through `SumiHost`: `movePages` (`ScribbleDoc::movePages` + `gotoPage`, as
  `Sidebar::dropPages`), `deletePages` (`deletePageList`), `exportPages` (`writePDF(path, pages)`,
  `ScribbleApp::savePagesDocument`, `writePagesPNG`), `pagesExportName`. The last two were split out of
  `sharePagesDocument`/`exportPagesPNG`'s save-dialog lambdas, which call them now, and `writePDF` /
  `pagesExportName` became public. So undo is the same: a move or a delete is one step. Like
  `addPageWithLayout`, the host's move and delete end with `uiChanged` + `doRefresh` (no ugui event loop).
- **Thumbnails**: `image://page/<uid>?<revision>` (`PageProvider`, `pageprovider.cpp`) draws
  `ScribbleDoc::renderPageThumbnail` at the Image's `sourceSize` width (device px). `Page::uid`/`revision`
  are in the URL, so a stroke (new revision) or a move (clones, new uids) asks again; the page list
  (`SumiCanvas.pages`: uid, revision, aspect, paper colour) is built with the other sidebar lists while
  `listsWanted`, and `uiStateHash` mixes every page's uid and revision. **Lazy**: the grid's model is the
  page *count* (a stroke changes the list but not its length, so the cells stay and only one thumbnail
  reloads) and 0 while the view is not shown (the hidden pinned/floating twin makes no cells); a GridView
  makes only the cells on screen and its cache buffer, and those get their URL one per event loop turn
  (`requestThumbnail`, a 1 ms timer) unless `pageThumbnailCached` says the provider has it. **Cached** in
  the provider by uid + revision + width, one version per page, LRU past 48 MB of pixels; the Images have
  `cache: false` so Qt does not hold a second copy. Synchronous on the GUI thread (the core is single
  threaded): never `asynchronous: true`, which would call the core from Qt's loader thread.
- **Cells**: the page fitted into a 1:√2 frame, bottom aligned, its paper colour as the placeholder; the
  page you are on has its cell in `currentContainer` (where you are). Select mode: a check badge on each page
  (`primary` with an `onPrimary` check when ticked), a `primary` ring on the selected ones.
- **Select mode** lives in `PagesController` in `Main.qml`, not in a `Sidebar`: the pinned and floating
  sidebars are two instances, and select mode survives pin, side and close (verified across unpinning).
  Leaving the Pages view, switching documents or Escape ends it. The section header's "+" becomes Select
  (`ic_menu_multiselect`, filled while on), the ugui "Select in Add's place". Selection is by uid, in
  document order for the actions; after a move it follows the clones by position; a page that disappears
  leaves it (so undoing a move, which brings back the original pages, empties the selection).
- **Select bar** (`PageSelectBar`): Hiki's connected toolbars (the floating bar's contents as segments):
  the count at a fixed `pageSelectLabelWidth`, then Delete (`danger`: `BarButton` grew it, icon in `error`),
  Export PDF, Export Notebook (svgz), Export PNG - disabled with nothing selected - then Done. It floats
  over the canvas at the bottom beside the panel (it is wider than the sidebar), above the navigation bar
  wherever the two would overlap (`overNavigation`), and the snackbar moves up over it while it shows.
- **Drag**: a press that moves sideways first picks the page up (the ugui rule; vertical drags scroll the
  grid, `preventStealing` is set only then). A selected page carries the whole selection; a ghost with the
  count follows the pointer, the carried cells dim, and a `primary` bar marks the landing edge: the target's
  trailing edge, or page 1's leading edge over its left half (the front). A drop onto a carried page is
  refused. Near the grid's top or bottom it autoscrolls (ugui does not).
- **Row menu** (right click / long press, not in select mode): Export PDF, Export Notebook, Export PNG,
  Delete Page for that page.
- **Following**: centered when the view is shown or the document changes; on a page change the current cell
  is centered if not fully visible, but not within `pageFollowPauseMs` of a user scroll.
- **Exports** pick the file with QtQuick.Dialogs `FileDialog` (SaveFile, `defaultSuffix`), then run the
  core writer; the snackbar says what was written or that it failed. The suggested name is set as
  `selectedFile`, but **Qt's own fallback dialog (no portal, the agent display) leaves the name field empty**;
  a portal dialog should show it.
- Verified in the agent display (a generated 8-page notebook, each page its number in big ink): thumbnails, a stroke updating page
  1's thumbnail, tap to page 6 (indicator and centering), select 3 and 5 and drag them after 6
  (1 2 4 6 3 5 7 8, canvas on the moved block, selection on the clones), one Ctrl+Z back to 1..8, Delete of
  page 4 and its undo, Export PDF of pages 2-3 (`pdfinfo`: 2 pages, blue then green), Export PNG from the
  row menu (768x1024), Export Notebook of pages 1 and 3 (2 `write-page`s, red and green ink), Escape,
  floating mode.
- **Agent display trap**: Xwayland segfaulted (inside Xwayland, the app only saw the X connection break)
  a few seconds after a file dialog closed, three times out of four; restarting the session was the only way
  on. The first key after an xcb launch is also dropped (a typed file name lost its first letter).
- **Thumbnails show no ruling - same as ugui** (checked side by side 2026-12-09, a fresh lined page: both pure
  white, the red margin line included). Not a host bug: both draw `ScribbleDoc::renderPageThumbnail`, and the
  rule group carries `write-scale-down`, whose opacity `Element::applyStyle` multiplies by the scale squared
  below 1 - at a ~130 px wide thumbnail (scale ~0.16) the 62% rule lines end up under 2% (254,254,255). If
  ruled thumbnails are wanted, that is a core change for both apps (e.g. a floor on the factor while
  rendering thumbnails), not a port.
- Not done: touch drag (only the mouse path was driven), thumbnails in night mode (drawn unmapped, as ugui),
  keeping the grid's scroll position when the page count changes (the int model resets the view; the
  follow logic centers the current page again), Select All (ugui has none either), tooltips.

## Settings (`SettingsDialog.qml`, `SettingRow.qml`, `SettingsCatalog.js`)

Hiki's Settings dialog (`hiki/docs/ui-settings.md`) in place of ugui's Preferences: Ctrl+P and the overflow
menu's Preferences open it (`shortcutOverrides`, the menu entry's `onTriggered`).

- **Data.** The rows come from the same `prefInfoXML` (`res_ui.cpp`) the ugui dialog is built from, read
  through `SumiHost::prefInfoXml()` and parsed on the Qt side (`SumiCanvas::preferences()`, platform
  `exclude` applied). The raw string starts with a newline, so it is trimmed: `QXmlStreamReader` rejects an
  XML declaration that is not first, and the list came back empty.
- **Catalog.** `SettingsCatalog.js` (Hiki's `SettingsCatalog.kt`) places each pref on a page and section and
  gives it aliases (`keywords`). Pages (restructure 2026-12-11, below): General, Pen & Touch, Paper, Tools,
  Library & Saving (Settings); Advanced, About (App). A pref the catalog does not list still shows, on its `group`'s page under
  Other, found by its own texts. `showAdvPrefs` is hidden (everything shows). The ugui buttons became rows:
  Reset Prefs is Reset preferences and Clear document settings, Config Edit is "Edit a config value"
  (key, then value, via `configValueText`/`setConfigValue`), About Sumi is the About page, which also has
  Help (`openHelp`; CMake copies `Intro.svg` beside the executable, where `appDir` points).
- **Dependencies:** a catalog entry's `requires` lists prefs that must be non-zero; while one is off the
  row is at 38%, not interactive, and its supporting text says what it needs (`requireTitles` names a key by
  the row the person sees: `shapeSnapDelay` is "Hold to make a shape"). Listed: triangles, zigzags and
  Scratch out to erase under Hold to make a shape, Word gap under Wrap words to next line.
- **Translation:** pref titles, descriptions and choice labels go through the core's `_()`
  (`SumiHost::translate`), except `docFileExt`'s extensions. The catalog's own texts are English only.
- **Writing applies at once** (no OK, as the ugui tool popups): `setPrefInt/Float/String` write through
  the config's stored key (it keys on the name pointer) and call `ScribbleApp::hostPrefsChanged`, the
  Preferences OK path: `reloadConfig`, the ghost page for the page size, a changed `libraryPath` moving the
  library (`relocateLibrary`), then the config file. `prefsChanged` makes every row read its value again.
  Sliders write when let go, since each write reloads the config and rebuilds the document list. Reset
  Preferences keeps `libraryPath` (init() empties it, which is not a request to move the library).
- **Controls:** bool a switch (whole row), 2 to 4 choices a connected button group (tonal
  `secondaryContainer`, selected a `secondary` pill), more choices and the page size a menu field
  (`MenuPopup` with `minWidth` 200, `dropdownMinWidth`: at M3's 112 the page size menu looked lost under
  the field, user 2026-12-08), numbers a slider with value and Reset (default from a fresh `ScribbleConfig`),
  strings their value edited in `TextDialog`. A control goes below the texts when it would leave them under
  240, and a slider also below a description over 90 characters.
- **Search** over title, description, choice labels and aliases plus the page's label and aliases; every
  word must match, case and accents ignored, and at least one must be in the row's own texts (else a page
  alias such as About's "help" lit every row of the page). Matched letters are bold (Hiki's 600 is not a
  weight the UI font has). Categories filter, with up to 5 matching settings under each
  and "N more"; the open page stays if it has matches; matching rows are `tertiaryContainer`; a result
  scrolls its row to the middle and pulses it. Ctrl+F or `/` focuses the field, Enter takes the first result.
  Escape closes the text dialog or menu first, then Settings.
- Sizes are Hiki's (dialog = window less 80 up to 1120 x 840; full screen below 840 with a 280 sidebar;
  list and page take turns below 760, the page with a back arrow). The agent display is fixed at
  1280 x 720, so the narrow modes were checked by raising the two thresholds in a throwaway build.
- **No update check** (removed 2026-12-11, user decision): it asked Stylus Labs' Write feed
  (`styluslabs.com/write/versions.xml`), the wrong product. Gone in both apps: the `updateCheck` pref and
  defaults, `ScribbleApp::updateCheck` and its thread, the ugui Check for Update button and action,
  `SumiHost::checkForUpdate`. Old configs still carry `updateCheck`/`lastUpdateCheck`; unknown keys are
  skipped on load. Bring one back only with a Sumi feed.
  The About page's first row names the version as the ugui About box does (`ScribbleApp::versionText()`,
  "Sumi 3 · Build <rev>, <date>").
- **Reset preferences** and **Clear document settings** ask first (`ConfirmDialog`, destructive, Cancel):
  the ugui buttons acted on one tap and have no wording of their own, so the texts are new ("Every
  preference goes back to its default." / "... its theme, cover and tags included" - `resetDocPrefs`
  replaces the document's whole config, tags and cover with it). SettingsDialog takes `confirmDialog`.
- **Opening Settings while the config cannot be saved** (`disableConfigSave`, e.g. `--library=`) shows the
  ugui `openPreferences()` warning ("Preferences will not be saved because some were set from command
  line.") as a message box (`SumiHost::preferencesOpened`). It used to fail silently.
- Left out: translating the catalog's texts. The help document is still Write's.

### Settings restructure (2026-12-11)

From the survey proposal ("Settings Restructure and Sensible Defaults") with the user's decisions:

- **Layout.** General (Theme, Show tabs while writing, Pen cursor; Haptics, Keep screen on), Pen & Touch
  (One finger, Two fingers, Swipe from edge; Pen button; Palm rejection; Mouse; Smoothing, Curve fitting,
  Store fewer points), Paper (Page size; Pages grow as you write, Blank lines below writing; Scroll pages),
  Tools (shapes, scratch-out, eraser, highlighter, selection toolbar, insert space), Library & Saving
  (Library folder, Open where I left off, Cover shows first page; Choose a theme for new notebooks; Ask
  before saving; PDF import quality), then **Advanced as its own page** (user decision: not inline sections,
  not a switch - a switch would hide rows from search): exact numbers (palm size, hold seconds, line
  tolerance, word gap, line height on blank paper...), display experiments, file format, the autosave row
  (left as it was: another agent replaces autosave with a journal), whiteboard server, troubleshooting.
- **Renames** are in `prefInfoXML` itself (one line each, student words), so the ugui Preferences get them
  too; each renamed text that `strings.xml` had changed there under the same name (the zh-CN translation
  stays on the name), then `make res_strings.cpp`. Shared words (Pan, None, Custom) were not touched.
- **Stroke settings stay separate** (user decision): Smoothing (live averaging; max now 10, was 100),
  Curve fitting (live stair-step rounding), Store fewer points (finished-stroke thinning) each with one
  line saying what it does; the legacy live `inputSimplify` is on Advanced as "Drop points while drawing (old)".
- **Composite rows** (`kind: "composite"` in `SettingsCatalog.js`): one control over several config keys,
  `read(io)` / `write(value, io)` through `canvas.prefValue`/`setPref`. No key changed and nothing is
  migrated: an old config simply shows as the nearest choice (none selected if it matches none).
  `SettingsDialog.makeRow` gives a composite a pref of its own making (`bool` for `control: "switch"`, else
  `int` with its `choices`), so SettingRow picks the control exactly as for a pref. The keys they stand for
  are in `hidden`:
  - Pages grow as you write: Off = `growWithPen` 0 (the directions are kept, **insert space still grows
    down**: `growPage()` checks `growDown`/`growRight` for every caller, `growWithPen` only gates writing);
    Down = trigger on, down; Down and right = all three on.
  - Scratch out to erase: Off / When holding / On lift, careful / On lift. **`liftScratchOutLevel` 0 is new
    and means off, held or not** (`snapStroke()`'s Scribble case returns false, the lift check needs level > 0);
    the ugui enum gained Off too. When holding = `liftScratchOut` 0.
  - Palm rejection Off/Normal 140/Strict 100 (`palmThreshold`, mobile only via `needsPref`); Hold to make a
    shape Off/Quick 0.5/Normal 0.8/Slow 1.2 s; Straighten lines on/off (`shapeAngleSnap` 0 or its default);
    PDF import quality Sharp 300 PNG / Balanced 150 PNG / Small files 150 JPEG; Show tabs while writing
    (`topTabBar` 2 or 1); Open where I left off (`reopenLastDoc`, every platform - the pref is desktop only).
- **Open where I left off** = `reopenLastDoc` for both halves: in the Qt host `restoreTabs()` runs only when
  it is on (off: the app starts in the library with no tabs), and the ugui mobile code that sets the key
  behind the user's back (doc list shown / doc loaded) is `#if !SUMI_QT_HOST`. Default now on.
- **Theme follows the system** (user decision; chrome only, the new palette stays on hold): `uiTheme` 0 =
  System is the new default (1 dark, 2 light as before). `ScribbleApp::isLightTheme()` reads
  `ScribbleApp::systemLightTheme`, which the Qt host sets from `QStyleHints::colorScheme()` when the core
  starts and on `colorSchemeChanged` (`SumiHost::setSystemLightTheme`, which reloads the config so the canvas
  fill follows); an Unknown scheme (cage, many Linux desktops) counts as light. The ugui app never sets it,
  so System is dark there, as its old default.
- **Defaults changed:** `uiTheme` 0, `reopenLastDoc` 1, `thumbFirstPage` 1, `keepScreenOn` 1 on mobile in the
  Qt host only (SDL's screensaver call keeps it on for as long as the ugui app runs), `liftScratchOutLevel`
  meaning above. Autosave untouched.
- **iPad: one finger scrolls from the first launch** (`SumiHost::assumePenDevice`, called on `iosIsPad()` when
  the core is up): what ScribbleInput does when it first sees a pen (`penType` detected, `singleTouchMode`
  and `mouseMode` Pan), done up front; nothing once `penType` is set, so a user's later choice stays.
- **Keep screen on while writing** (`keepScreenOn`, mobile): `Main.qml` `keepAwake` (core ready, a document
  shown, the pref on) -> `SumiCanvas::setKeepAwake` -> `iosSetIdleTimerDisabled`. No Android Qt build yet.
- **Hidden as dead in the Qt host:** `useWintab`, `screenDPI`, `docListSiloed`, `sRGB` (no user reason),
  `backKeyEnabled`, `volButtonMode` (SDL Android paths; there is no Android Qt build to wire them into), plus
  the old `linuxWayland`, `glRender`, `undoCircleSteps`.
- **`themeAskOnNew`** got a `<pref>` (Library & Saving > New notebooks).
- **First-run page size prompt** says "Settings > Paper" in the Qt host.

### Per-tool quick settings (2026-12-11)

- **Eraser row:** a size button first (the size in use as a bar among the three, `MainWindow::ERASER_RADII` 3/7/12
  through `SumiHost::eraserWidth*`; `MainWindow::setEraserWidth` sets the radius and config `eraserWidth`) that
  opens the three in a small `MenuPanel` (a pick closes it), then the modes; phone: an "Eraser size" segment in
  QuickSettingsMenu. The three were on the row at first; see "Row widths" below.
- **Pen and marker:** Draw Lines moved from More onto the row. **Tape:** a Solid Tape toggle for new strips
  (new config `tapeSolid`, passed to `Element::createTape`; a tap on a strip still flips it) and its More
  shows only the line offset. **Laser:** no More (nothing there applies to a fading stroke). The tool comes
  from the new `PenState::drawTool`.
- **Eraser, Select, Shapes, Insert space** get a More button opening `ToolSettingsMenu.qml`: the catalog
  rows of that tool (Erase on pictures; Selection toolbar, Plain lasso; Hold to make a shape, Straighten
  lines, Keep new shape selected; Wrap words, Delete ink when closing space) and "All settings…" (Tools).
  It writes through the same catalog functions as Settings. `MenuChoiceButton.qml` is PenOptionsMenu's old
  inline ChoiceButton, shared.
- **View menu > Draw with Finger:** `singleTouchMode` Draw (2) / Pan (1), the one input setting people flip
  while working.
- Trap (again): `{ revision; return ... }` bindings never re-evaluate; write `revision >= 0 && ...`.
- **Row widths (user 2026-12-11, "quick settings was wayy too wide"):** no row may be wider than it was before
  3d1f2bf (the highlighter's: before the opacity slider, bcf0186). Buttons 40, gap 4, divider 9; the rows
  (B = button, D = divider, swatches and presets left out as they did not change):

  | row | before | now |
  |---|---|---|
  | pen | More, D, Help | Draw Lines, More |
  | marker / highlighter | Center, More, D, Help (+ D, slider 168 after aaea875) | Center, Draw Lines, More |
  | tape | Center, More, D, Help | Center, Solid Tape, More |
  | laser | More, D, Help | D, Help |
  | eraser | 2 modes, D, Switch Back, D, Help (4B 2D) | size, D, 2 modes, More (4B 1D) |
  | select | 4, D, 2 toggles, D, 2, D, Help (9B 3D) | 4, D, Touching, D, 2, More (8B 2D) |
  | shapes | 6, D, 3, D, colour, width, D, Help (12B 3D) | 6, D, 3, D, colour, width, More (12B 2D) |
  | insert space | 2, D, Skip Lines, Switch Back, D, Help (4B 2D) | 2, D, Skip Lines, More (4B 1D) |

  What moved: **Help** into every More menu (`PenOptionsMenu`, `ToolSettingsMenu`: a Help item, last but one;
  the laser, with no More, keeps its Help button), **Switch Back** (eraser, select, insert space: `inMore` in
  `entriesByMode`, shown by ToolSettingsMenu as check rows over their CoreAction, `actionEntries`), the
  **highlighter opacity** (below), the eraser's three sizes into one button. Draw Lines and Solid Tape stay on
  the row (they are switched while working). The phone menu follows: `rowEntries` (Switch Back left out), Help
  only where there is no More, the opacity segment gone (it is in More).

## Home screen (`HomeScreen.qml`, `DocumentCard.qml`)

Header: the title and the bare document count on one baseline. The top bar fills the strip after the last
tab with an empty tab surface joined to it (`TopBar.qml`, `tabFillerMinWidth`), so the row always ends at
the View button. Room narrower than the smallest tab is no filler: the tabs stretch past their cap to
take it (a stub after three tabs looked unfinished).

Hiki's main window with the library in it (user decision: "like hiki main screen but the content is the
grid of documents and the tree is the tags"). The rail on the window surface is the ugui library's sidebar,
and the rounded pane (Hiki's pane tone, `paneMargin`/`paneCorner` like the editor's canvas pane) holds the
documents.

- **Showing it.** The top bar's home button toggles it: it covers everything below the bar, home is drawn
  selected and no tab is active. A tab click goes back to the editor, and so does home again if a document
  is open. A start shows it when `reopenLastDoc` is 0 or no tab came back. While it shows, only the
  window's own shortcuts (`shortcutOverrides`) are live, not the core's.
- **Showing it is a save point** (`onHomeShownChanged` -> `SumiHost::saveShownDocuments()`), as going to
  the ugui library is (`openDocument()` -> `maybeSave()`): every shown, modified document with a file is
  saved; an untitled one waits for Save As or quit. Without it (until Dec 2026) the document stayed modified
  behind the home screen - a kill there lost the strokes, and renaming or deleting it from the library left
  it open (`closeDocs()` spares modified documents), to be saved back under the old name later.
- **Data.** `SumiCanvas::library()` rescans on every show and after every edit (`libraryChanged`). It
  calls `SumiHost::libraryScan()`, which walks the library root the way `TagDocList` does: recursive, dot
  files and `_page.svg` skipped, **only `docFileExt`, svgz and svg**. Html is left out deliberately
  (see `tagdoclist.cpp`), so a test library of `.html` files lists nothing. Tags come from the root's
  `.write-tags` cache (filled and saved when a file's mtime changed), the tag tree depth first.
- **Filter.** All Documents, a pinned tag or a tree tag; a tag matches itself and its subtags. The counts
  beside the rows use the same rule. The default tag (`defaultTag`) is the filter at start.
  The search field matches every word in the title. Cards are sorted newest first or by name: the header's
  Sort button (`sort` symbol, added to `symbols.json`) is the ugui document list's Sort menu (Name / Last
  Modified, config `docListSort`, ties and missing dates by name, case-insensitive), within each match group.
  `docListSort` now defaults to 1 (newest first), what the Qt grid always showed. The Pinned section
  (header without "+", like the Tags one) shows only while a tag is pinned.
  - **Tag search** (`tagQuery`, `railTags`; ugui's `tagSearchQuery`): a stadium field "Search tags" under the
    Tags header (the Sidebar's search look, shown once a tag exists). Typing replaces the tree by a flat list
    of every tag whose name contains the text, case-insensitive, depth 0, no folds; "No tags match" when
    none; Escape clears. Not a picker, so no Enter action. The other tag lists already had search
    (`TagMenu`: card Manage Tags, tab Manage Tags, Create Notebook, page tag button; Enter adds the top
    suggestion there). Verified in the agent display: "a" and "at" filter the scratch library's tags.
    `agent-display.sh type` does not reach the Qt window; use `wkey`, one key per call.
  - **Several tags** (`activeTags`, TagDocList's rules, [pinned-tags.md](pinned-tags.md)): single-select
    replaces the pick but keeps the default tag (default + one at most); the rail's filter button (bottom
    row, `ic_menu_filter`, filled while on) is Multi-select Tags, where picks accumulate; turning it off
    keeps the default plus one other. Setting a default also turns it on. All Documents clears everything.
  - **Matches all / some**: with two or more tags the grid splits into "Matches all selected tags", a rule,
    and "Matches some selected tags" (more exact matches first, then newest: `TagStore::matchFilter` /
    `partialMatchBefore` redone in `shownGroups`). The header title lists the tags. A GridView has no
    sections, so the grid is two `Grid`s in a `Flickable` now (no delegate recycling; fine at library sizes,
    the ugui grid builds every cell too). The content is moved in by the ring width so a picked card's ring
    is not clipped.
- **Cards.** A 1:√2 preview with 12 corners, outlined only when a page shows (white paper on a light
  pane needs an edge; the glyph placeholder is a tone of its own, user decision): the embedded thumbnail through `image://thumb/<path>?<mtime>`
  (the mtime in the id makes a saved document load a new one), or the cover colour with its band, or a
  document glyph. Then the title and "date · tags". **ulib `Image` decodes lazily**: `extractThumbnail()`
  gives an image whose `data` is null until `bytes()`. Reading `data` directly gave every card an empty
  preview.
- **Menus.** A card: Open, Select (select mode with this card picked); Manage Tags… (the ugui name; the
  tag menu, "Tag menu" below; each tick is saved at once - into the open copy too when the document is loaded
  in a tab, shown or in the background, so the tab cannot save its old tags back later: editor-tabs.md,
  "Library edits of an open document"), Change Cover…, Rename; Delete (asks first,
  `ConfirmDialog`). A tag: New Subtag, Rename; Pin/Unpin, Active by Default (pinned tags only; unpinning
  clears it); Delete. "+" on the Tags header adds a root tag.
- **Select mode** (TagDocList's select mode and bar, [ui-floating-bar.md](ui-floating-bar.md)): the header's
  `ic_menu_multiselect` button (filled while on) or a card's Select. **A mode swaps the controls**: the
  split FAB goes and the select bar stands in its corner, built like the Pages view's `PageSelectBar`
  (connected `ToolbarSegment`s): the count at a fixed width (`homeSelectLabelWidth`, "Select documents" /
  "3 selected"), Select All, Select None, Tag, Delete, then Done last. Buttons that would do nothing are
  disabled, not hidden. Escape leaves (a `Shortcut` disabled while any of the screen's popups is up, or two
  Escapes would be ambiguous and neither fire). Cards get the spec's marks (`cardRing*`, `cardBadge*`
  tokens: ring 3 just outside the preview, badge 24 eight in from the top and end, 16 check; colours as the
  Pages view's marks), no menu, and a click toggles. Documents the search or filter hides drop out of the
  selection, as in ugui; the selection is by path, so it survives the rescan after a tag edit.
  - **Delete** asks once for the lot ("Delete 3 documents?", the title when one) and calls
    `SumiCanvas::deleteDocuments` (one rescan), which reports the names it could not delete.
  - **Tag** is not in the ugui bar (asked for here): the tag menu above the button (`TagMenu.openAbove`,
    new: anchored by its bottom, so it follows the menu's height once the tree is read), ticked = the tags
    every selected document carries. A tick adds the tag to each, an untick takes it off each
    (`setDocumentsTags`, one rescan). A tag only some carry shows unticked.
- **Deleting a tag** asks what the ugui tag menu asks, in a `MessageDialog` instance of the screen's own
  (`choiceDialog`, three buttons, the core box's look): a tag with subtags, "Keep Subtags" (moved up to its
  parent) / "Delete All"; then, for a subtag whose documents would drop out of the parent
  (`libraryDocsWithTagCount` = `docsWithTag`), `Tag "<parent>"` / "Remove Tag". A root tag without subtags
  goes at once. The delete is `SumiHost::deleteLibraryTag`, the host's copy of `deleteTagWithUndo`
  (TagDocList is never built in the host): the documents' own lists keep the dead id (inert), the
  retagged ones get the parent, page tags of the deleted tags come off their pages through a file rewrite
  (not through an open tab, whose undo history would not know; the tab sees an external change), each
  file kept. **Undo** is the rail's `ic_menu_undo` button (enabled while a delete can be undone;
  `undoLibraryTagDelete` = `undoTagDelete`), one step for the session. As in ugui, a restored tag is
  appended to its siblings (`TagStore::restoreTag`), so it may come back lower in the list; pins of a
  deleted tag stay in the config, so undo brings them back.
- **Change Cover** (`TagDocList::changeCover`): the Create Notebook cover picker, now its own
  `CoverPicker.qml` (on `PickerPopup.qml`, both moved out of `CreateNotebookDialog`), opened at the card,
  with "No Cover" added (`allowNone`, as the ugui `ChangeCoverDialog` has); the current cover is ringed. A
  pick is applied at once (no Apply step: it is a menu-like picker) by `setLibraryDocumentCover`, the
  `coverColor` config written through the same rewrite as tags (`rewriteLibraryDocument`, shared now; an
  open tab is changed and saved instead). No Cover writes 0, and the card shows the first page again.
- **Adding: an M3 Expressive split button as the FAB** (`SplitFab.qml`, user decision), standing in for
  the ugui library's separate FABs: New Notebook is one tap, the chevron opens the rest in a menu. It
  replaced a FAB menu, which put a second tap in front of New Notebook, the action needed almost every time.
  Design in "Split FAB" below.
  - **New Notebook** (the leading button) opens Create Notebook (below); the notebook is created with the
    active tag pre-selected, opened and saved right away.
  - In the chevron's menu, **Import…** opens one Import menu (`ImportMenu.qml`, a `MenuPanel` opened above
    the FAB, growing upwards), as the ugui library's Import popup: the formats first, the options that shape
    an import under them. Formats and options used to be sibling items (Import Document / PDF / Noteful,
    then Import Options…); the user found the separate options entry wrong (2026-12-19), so they were
    joined, at the cost of one more tap for an import (rare next to New Notebook).
    - **Import: Document / PDF / Noteful** (the ugui popup's labels) close the menu and pick a file with
      QtQuick.Dialogs `FileDialog`, then run the core's own import: `openDocument` (which copies an outside
      file into the library), `importPdfToDocFile`, `importNoteful`. One resulting document opens; several
      just relist. PDF is dimmed in a `PDF_IMPORT=0` build; Import PDF is verified end to end ("PDF import"
      below). Without a desktop portal (the agent display) Qt falls back to its own unstyled dialog.
      Noteful not tested end to end.
    - **Options**: Folders as tags (`notefulFolderTags`), Limit memory (`importLimitMemory`) and, while on,
      the limit as five check rows in a segment of their own (128 MB - 2 GB, `importMemoryLimitMB`; the
      configured value snapped to the nearest choice at open, as ugui's combo does). Each tick is written at
      once and keeps the menu open, so the options can be set and then a format picked. Inline rather than
      behind a settings button: there are only two, and the ugui popup shows them inline too.
  - **Join Whiteboard** is the core's `openSharedDoc()`: the active document is saved if needed (or the
    join refused), then the QML join dialog opens - see "Whiteboard dialogs". No notebook needs to be open
    (`activeDoc()` always exists; the joined board takes its place, as from the ugui library). The old
    "Open a notebook first" notice was wrong: `requestWhiteboard` only fails while the core is inside a
    message box. Checked from a fresh start and after closing the last tab.
- **Writing tags** (`setLibraryDocumentTags`) is `TagDocList::setDocumentTags` again: load, every page
  loaded first, the old thumbnail carried over, saved, the cache entry updated. A document open in a tab
  is changed there and saved instead, so the tab and the file agree.
- Pins and the default tag go through `setConfigValue`. Like every config change, they reach disk only
  when the core saves its config at a clean exit. SIGTERM/SIGINT are a clean exit (main.cpp turns them
  into `QCoreApplication::exit(0)`, and the core asks SDL for no signal handlers, whose SDL_QUIT the host never read - the
  app used to ignore SIGTERM). A SIGKILL still loses them.
- Verified in the agent display (scratch library of copies of one Create Notebook notebook - hand-written
  plain `.svg` files list but do not load, so tagging them silently does nothing): select 3, tag them,
  deselect one, delete 2 (files gone, the third kept and tagged); delete a tag with subtags with Keep
  Subtags (moved to the root) and Delete All, each undone; delete a subtag with Tag "parent" (the document
  took the parent) and undo; Science + Literature in multi-select (all: 1, some: 3), and leaving
  multi-select keeps one; Change Cover to a preset and to No Cover; Create Notebook's Cover tile after the
  picker move. Not verified: Remove Tag (same path, retagDocs false), page tags coming off pages on a tag
  delete and their undo, a delete with a document open in a tab, light theme.
- Left out: page cards (tagged pages), moving tags (drag), drag to tag, folders other than the library
  root, the tags' search field and its Manage-Tags-style list in the rail (the tag menu has search).

## Paper previews (`image://paper/`, `paperprovider.cpp`)

The ugui chooser's tiles are SVG strings built by `AddPageMenu` (`rulingSVG` in `addpagemenu.cpp`), so the
Qt previews rasterize **those same strings**, not a QML imitation: `SumiHost::renderPaperPreview` wraps
`AddPageMenu::tilePreviewSVG` (the two halves: whole page, then a window at 1:1 at the canvas' zoom) or
`pagePreviewFragment` (the whole page fitted) in an `<svg>`, parses it with usvg and draws it with a
software `Painter` into RGBA (straight alpha), which `PaperProvider` copies into a `QImage`.
- URL: `image://paper/<tile|page>/<doc|app>/<w>x<h>/<layout>?<revision>`. The box is in logical px and
  the image is drawn at the Image's `sourceSize` (device px), so lines are as crisp as the canvas'.
  `<layout>` is the core's layout string (`AddPageMenu::layoutToString`, the `customPageLayouts` form),
  which is also how a layout crosses the API everywhere else (`pageLayoutList`, `addPageWithLayout`,
  `createNotebook`).
- **Colors**: `doc` takes the active document's `pageColor`/`ruleColor` (its theme), as the ugui tiles do,
  and draws through the canvas' night mode map (`ScribbleArea::nightColorMap`, the way `PenPreview` draws
  the pen). The ugui tiles do *not* map, so in Dark Mode they offered white pages for a black canvas; the
  Qt ones match the canvas. `app` takes the app config's colors and no map: Create Notebook's notebook
  does not exist yet.
- `SumiCanvas::paperRevision()` (`paperPreviewRevision`: colors, page size, zoom, night mode, document)
  goes in the URL so a change is not served from Qt's image cache. It is read when a chooser opens: zoom
  is not in `uiStateHash`, so a binding would miss it.
- The "1:1" mark is drawn by QML (`tilePreviewSVG` leaves the core's `<text>` out): the software painter
  draws no text without a font set up for it.
- Thin lines at 1:1 fall between pixels and come out as two light rows; the ugui tiles do the same.

## Add Page chooser (`PaperChooser.qml`, `PaperTile.qml`, `EditorMenus.qml`)

The Add Page menu's first group is the paper chooser (`MenuPopup.leadingContent`): the recent row
(Same as previous, Default when it differs, the last two layouts, then "More"), and behind More the full
grid with a back arrow, "Choose Layout" and the Margin line switch (`layoutMarginLine`). A tap is
`SumiHost::addPageWithLayout`, which is the ugui tile's own `addPage()` (a page after the current one,
one undo step, remembered in `recentPageLayouts`).
- The entries come from the core, not from QML: `AddPageMenu::recentChooserEntries()` and
  `gridChooserEntries()` were split out of the ugui popup's `populate()`/`buildLayoutGrid()`, which now
  use them too, so labels (the ruling dialog's preset names), order and the Margin line rule cannot drift.
- **The host has to refresh after the add**: `ScribbleDoc::newPage` alone left Undo disabled and the
  document unmodified in the UI, because the ugui event loop refreshes after a tap and the host's pump
  does not. `addPageWithLayout` (and `createNotebook`) end with `uiChanged(UIState::Command)` +
  `doRefresh()`, what `ScribbleDoc::doCommand` does after New Page After.
- `MenuPopup` grew `leadingContent` (its own group surface, exempt from the 280 width cap; a `reload()`
  on its item runs at every open), `leadingItem` and `groupsHidden`: the grid (about 560 x 580) hides
  the page actions while it shows and scrolls inside `leadingMaxHeight`. The group surface is now
  `MenuSurface.qml`, shared with Create Notebook's pickers.
- Editing a layout works: right click / press and hold on a tile (`PaperTile.secondaryClicked`), or the
  "New layout" tile at the end of the grid, opens the QML Page Setup dialog in layout mode (next section).
  Left out: tooltips with the layout description (the entries carry `description`).
- `recentPageLayouts` reaches disk only at a clean exit, like every config change, so a test run that is
  killed starts the next one without its recent layouts.
- **Convert to Subpage** (overflow menu; [ruling-regions.md](ruling-regions.md)) went through the ugui
  `AddPageMenu::chooseLayout` dialog, i.e. the skip. Now `ScribbleApp::convertToSubpage` asks for
  `DIALOG_CONVERT_SUBPAGE` (7) and `HostDialogs` opens `ConvertSubpageDialog.qml`: this `PaperChooser`
  (recent row, More for the grid, `doc` colours) in an M3 dialog with Cancel. A tap is
  `SumiHost::convertToSubpageWithLayout`: what the ugui pick does - `rememberLayout` (now exported from
  addpagemenu.cpp) and `ScribbleDoc::convertToSubpage` on the current page - plus the host's refresh.
  Checked: a lined page converted onto Squared Medium (old page on the bottom layer, stroke kept), one Ctrl+Z
  back to the original.

## Page Setup, margin and theme dialogs (`PageSetupDialog.qml`, `MarginDialog.qml`, `ThemeDialog.qml`)

The ugui `RulingDialog`, `MarginDialog` and `ThemeDialog` as QML, over the same core apply code.
- **Flow: prepare → QML → finish**, like the crop dialog. Under `SUMI_QT_HOST`, `ScribbleApp::showPageSetup`,
  `changeMargin`, `showThemePicker` and `askThemeForNewDoc` call `SumiHost::requestDialog(DIALOG_*)` and
  return instead of `asyncDialog`. The kind and a revision are mixed into `uiStateHash`; `SumiCanvas`
  exposes them as `dialogKind`/`dialogRevision`, and `HostDialogs.qml` (in `Main.qml`) opens the dialog with
  `Qt.callLater` and clears the request. The dialog reads its start state (`pageSetupState`,
  `layoutSetupState`, `marginState`, `themeState`) and on OK calls one apply function.
- **Same apply code as ugui, so undo and storage match**: the ugui `accept()`s were split into statics the
  host calls too - `RulingDialog::finishProps` (size clamp, staff rule via `staffApplies`),
  `MarginDialog::applyMargin`/`maxLines`, `ThemeDialog::applyTheme`/`previewSVG`, and
  `AddPageMenu::saveEditedLayout` (split out of the static `editLayout`). Each edit is one undo step, as in
  ugui (checked: Ctrl+Z after page size + ruling, margin, theme each restores in one step).
- **Page Setup**: a lens preview (`image://paper/lens/...`, sized to the page aspect, the magnifier at the
  on-screen scale), Size and Ruling preset menus (`pageSetupPresets`), number fields (`NumberField.qml`:
  commits on Enter or focus loss; `accept()` focuses the content item first so a value being typed is
  taken), the clip warning (`pageSetupClips`), the apply-to (selected pages / all) and save-as-default
  switches, and Advanced colours through a `ColorDialog`. In layout mode (`openLayout`) the title is "Edit
  Layout" / "New Layout" / "New Layout from %1", OK saves through `saveEditedLayout`, and a custom layout
  gets Delete.
- **Margin**: the snapping of the ugui `valueChanged` (to whole lines, then up and down by one) ported to
  QML; the preview uses the current page's colours (the 5th part of the paper URL).
- **Theme**: a 4 x 3 grid of tiles (`image://paper/theme/<i>/<dark>/<w>x<h>`, the ugui `previewSVG`), the
  current theme in `Tokens.currentContainer`, the picked one with a primary ring; dark, apply to pages,
  restyle and off-palette switches. Index -1 keeps the document's recipe. Checked: canvas, a stroke and
  the swatches follow, and after a relaunch the applied theme is marked current.
- Shared building blocks: `FormRow.qml` (connected-list row, outer corner 16, inner 4), `SwitchRow.qml`,
  `NumberField.qml`; tokens `formRow`, `formSubtle`, `formWarning`, `pageSetupPreview*`, `marginPreview*`,
  `themeTile*`.
- `MenuPopup.openBelow` now clamps y so a tall menu (the Ruling presets) stays in the window - a Popup
  squeezed by its margins does not move itself. Menus with `leadingContent` are left alone.
- Seen while testing, not caused by this: the canvas draws rule lines grey where the previews (and the
  ugui previews) show the theme's blue; the wheel does not scroll the popup grid (drag does).

## Create Notebook (`CreateNotebookDialog.qml`)

The split FAB's New Notebook opens the port of the ugui `CreateNotebookDialog` (it created the document
at once before): the Cover and Pages tiles as two connected surfaces, the name (TagDocList's suggestion,
`newDocTitleFmt`'s date, selected), the tags as input chips with "Add tags", and the Cover switch. The
ugui dialog has no page size, so neither has this one.
- Starts from the core: `newNotebookDefaults()` = `newNotebookName`, `newDocCover`, `newDocCoverColor`
  (or the dialog's default seed, now `defaultNewDocCover()`), `newDocLayout`, the cover presets
  (`Cover::presetSeeds`) with their bands. The active tag is pre-selected, as the old one-tap path did.
- **Create** is `SumiHost::createNotebook`: the file as TagDocList::newDoc makes it, then
  `ScribbleApp::applyNewDocChoices` (layout as document default and first page, cover, tags), saved at
  once, and `saveNewDocChoices` (the ugui dialog's `saveChoices`, split out) remembers them. A taken or
  impossible name shows an error under the field and keeps the dialog. The ugui flow's theme prompt after
  it (`askThemeForNewDoc`) is not run: the host would only skip it with a snackbar.
- Cover: a picker built like a menu (`CoverPicker.qml` on `PickerPopup.qml`, one `MenuSurface`; shared with
  the home screen's Change Cover) with the 12 preset swatches drawn
  as covers, the picked one ringed, and "Custom Color…" (QtQuick.Dialogs `ColorDialog`, made opaque).
  With the cover off the tile shows "No cover" and is disabled, keeping the color. Pages: the same
  `PaperChooser`, grid only, `app` colors, the current layout selected. Tags: the tag menu
  ("Tag menu" below; a typed name that no tag has is created and ticked). Popups opened from the
  dialog stack above it, and the text dialog above both.
- `DocumentCard` **never showed covers**: `library()` hands QML a `QColor`, and the card ran it through an
  ARGB-number decoder (`>>> 0`), which made it transparent. It uses the color directly now. Seen with the
  first notebook this dialog made.
- `DialogButton.qml` is the text button `TextDialog` and `ConfirmDialog` each had inline.

## Tag menu (`TagMenu.qml`, `MenuSearchField.qml`, `MenuCheckRow.qml`)

User: the tag list was "a very long list instead of a shorter one with scroll and search". The model is
**Hiki's search menu, the first menu of `/embed`** (`LinkPropertyPicker` in Hiki's
`editor/InlineFormulaPopovers.kt`), not Hiki's `TagPicker` (user correction): a normal menu on
`MenuSurface`, at the menu's max width (280). The search field is **a segment of its own** (Hiki master's
`HikiMenuScope.field` / `MenuFieldSegment`; user: "a detached item that is fully round", the older Hiki
checkout still had an outlined field inside the group): a stadium with the menu's shadow, 56 high (an item
and the group padding), `surfaceContainerHigh` (Hiki's `fieldColors`, the M3 search bar), no border, the
icon (20) and text where the items' icons and labels start, placeholder `onSurfaceVariant`. The group gap
below it, then one group holding the group label (32 high, labelLarge in `menuIcon`) and a list capped at
`tagMenuVisibleRows` (5) rows that scrolls, with Hiki's overlay scrollbar (4 wide, 6 hovered,
`outline`, `onSurface` while dragged, only while the list overflows).
- **Rows** are Hiki's checkbox items (`checkboxItem`): an M3 checkbox (18, corner 2, outline 2 in
  `menuIcon`; checked a `primary` box with an `onPrimary` check) in the icon slot, no selected fill, and
  the menu stays open on a tick. With no query the rows are the tag tree, 16 per level; a query filters to
  names containing it (exact, then starts-with, then the rest) and puts **Create tag "…"** first while no tag
  has that name (Hiki's order). An empty library says "No tags yet. Type a name to create one."
- **Keys**: Up/Down move a highlight (the hover state layer) and scroll it into view, Enter takes the
  highlighted row, which is the create row while one shows (the ugui popup's Enter creates or picks the
  exact name too). So typing "bio" and Enter creates "bio" rather than ticking "biology": click the match
  or type it whole. **After Enter the menu stays open, the field is cleared and keeps focus** (`onConfirmed`
  refocuses it), so several tags can be added in a row; Escape or a tap outside closes. `PageTagMenu` is this
  same component, so it behaves alike (it has no other search).
- Creating is `canvas.addTag(name, "")` (top level, `libraryChanged`, so the home screen relists), then
  ticked. The tree is read fresh at every open (`SumiCanvas.tagTree()` / `SumiHost::tagTree`, the `.write-tags`
  at `tagBrowserRoot()`, as `TagMenu::State::showChoice` does).
- One component, three uses: Create Notebook's "Add tags" (label "Notebook tags"), a card's Tags… (label
  the document's title; each tick is `setDocumentTags`, so it is written at once as before - the old
  `MenuPopup` checklist closed after every tick), and the editor's tag button (below). `checkedIds` is the
  ticked set, which the menu changes itself and reports with `toggled`.
- `choices` puts a first step in the same group (label `choiceLabel`), the way Hiki's picker steps; a second
  group under it holds `todoOffered` (a checkbox row) and `doneText` (an item).
- Traps: a template `T.Popup` has **no implicit size** (a style sets it), so it is set from the content;
  and the position is clamped with `implicitHeight`, since a Popup squeezed by its `margins` reports the
  squeezed `height` and so never moved up off the window's bottom. A template `ScrollBar` shows whatever its
  `policy`; `visible` hides it.
- The mouse wheel scrolls the list (checked in the agent display: five Enters in a row added alpha, beta and
  gamma, then the wheel scrolled them into view). The Add Page grid and the menus did not scroll until
  `MenuPopup` got an implicit size, see "Traps found".

## Page tags: the editor's `#` button (`PageTagMenu.qml`)

The ugui `TagMenu` (tagmenu.cpp, [page-tags.md](page-tags.md)) as a `TagMenu`: "Add tags to" This Page /
Whole Notebook, then the tags. It opens under the right toolbar (`toolbarMenuGap`), like Add Page.
- **Same core calls** through `SumiHost` (`tagTree`, `notebookTags`/`setNotebookTags`, `pageTags`,
  `tagPage`, `pendingTagCount`, `cancelTagPlacement`). Whole Notebook ticks call `ScribbleDoc::setDocTags`
  at once (not undoable). This Page waits for Done: `tagPage` is `removePageTags` (one undo step) and
  `startTagPlacement` (tags on the pointer, with to-do boxes when "Add it as a to-do" is on; it starts off
  at every open). Closing without Done drops the edit; pressing `#` again drops tags still on the pointer.
- **A removal alone needs a refresh**: `startTagPlacement` refreshes only when it has tags, and the host has
  no ugui event loop to refresh after the popup, so `tagPage` calls `uiChanged` + `doRefresh` itself (Undo
  stayed disabled otherwise).
- **Placing on the pointer maps to Qt**: the canvas accepts hover and sends buttonless moves to the core
  (`hoverMoveEvent`, and pen hover in the tablet filter) **only while tags are pending** (each hover move is a
  core call and a frame); the press and release are the canvas' ordinary ones, which `doPressEvent`
  intercepts as in ugui. The hint "Place your tag: tap where it goes, or drag it there" is a `ToolbarSegment`
  under the floating toolbar (and its quick settings) with an X; Escape is a window `Shortcut` while tags are
  pending and the menu is closed (`ScribbleApp::keyPressEvent` never sees keys here). `pendingTagCount` is
  in `uiStateHash`.
- **To-do**: ticking the box on the canvas is the core's own tap handling, unchanged.
- Verified in the agent display (scratch library of 30 tags): add a tag to a page by hover then click, a
  to-do tag, tick it (the file has `__todo="1"` and `pagetags` drops it), undo of the tick and of the
  placement, removing a tag through the menu (one undo step, then undone), Whole Notebook ticks written to the
  document's `tags`, Escape and the hint. Not verified: a pen (the selected-after-placing rule needs real
  hover hardware), a drag placement.

## Split FAB (`SplitFab.qml`)

From androidx Compose `material3/SplitButton.kt` and `tokens/SplitButtonMediumTokens.kt` (Medium is 56
tall, a FAB's height):
- Two buttons 2 apart. Outer corners a FAB's 16, not the spec's full round (user: the pill looked weak at
  this size); inner corners 4, 12 while pressed or hovered, moving on the DefaultEffects spring
  (stiffness 1600, damping 1).
- Leading: icon + label, 24 padding each side. Trailing: a 26 chevron with 15 padding, so 56 wide.
- The trailing button is a toggle, checked while its menu is open: its shape becomes a circle (every corner
  half the height) and the chevron turns 180 degrees; it points up at rest. Compose's samples open a
  drop-down from it, but here it opens a **FAB menu's items** (`FabMenuItems.qml`, user decision), the
  same pills and stagger as `FabMenu`, stacked above the button. `SplitFab` fills the pane so a press
  anywhere closes them; Escape too.
- Colours and elevation are the FAB's (primary container, level 3), not a filled button's, because it
  floats over the grid.

## FAB menu (`FabMenu.qml`, `FabMenuItems.qml`, `MotionSpring.qml`)

`FabMenuItems` is the items column and its stagger, shared by the split FAB and `FabMenu` (the toggle FAB
with items, not used on a screen now).

The FAB menu is new in Material 3 Expressive (2025), and m3.material.io renders its spec pages with
script. So the reference is the androidx Compose implementation: `material3/FloatingActionButtonMenu.kt`
(`FloatingActionButtonMenu`, `FloatingActionButtonMenuItem`, `ToggleFloatingActionButton`),
`tokens/FabMenuBaselineTokens.kt` and `tokens/ExpressiveMotionTokens.kt`. What it does:

- **Toggle FAB.** One checked progress on the fastSpatial spring (stiffness 800, damping 0.6, so it
  overshoots) interpolates everything:
  - size 56 → 56 and corner 16 → 28 (a circle);
  - container primaryContainer → primary and icon onPrimaryContainer → onPrimary (colours clamp to
    0..1, as Compose's `lerp(Color)` does);
  - icon size 24 → 20, with the glyph swapping from "+" to "×" at 0.5 progress (no rotation);
  - elevation 3 the whole time.
- **Items.** Pills 56 tall and at least 56 wide, primaryContainer, **elevation 0** (no shadow, unlike the
  button). Padding is 24 at each end, with a 24 icon, an 8 gap and a titleMedium label. The gap is 4
  between items and 8 down to the button, and the items align to the button's end edge.
- **Stagger.** The number of revealed items is an integer animated on the slowEffects spring (800, 1.0)
  and truncated, so items appear from the button upwards and leave from the top. Compose gives it
  `visibilityThreshold = 1`: it ends within one item of the target. Without that, the critically damped
  spring crept and the farthest item came about 0.4 s late (seen in a screenshot burst).
- **Item reveal.** A revealed item's width progress runs on fastSpatial (overshooting a little) and its
  alpha on fastEffects (3800, 1.0). The pill grows from the end edge, clipped, with its content pinned
  to that edge, so the label is uncovered from the icon's side.
- **Springs.** `MotionSpring` integrates the same spring as Compose (mass 1, stiffness, damping ratio),
  stepping in 4 ms for stability. Qt's `SpringAnimation` takes different parameters, so the scheme's
  numbers cannot be passed to it directly. The springs are in Tokens (`fastSpatialStiffness` and so on).
- Kept from before: a press elsewhere in the pane or Escape closes the menu, and the FAB sits 24 from the
  pane's corner (Compose's own padding is 16, a compact-window value).

## Icons: Material Symbols (`Icon.qml`, `tools/symbols.json`)

The Qt UI draws Material Symbols Rounded (Apache 2.0, licence in `sumi-qt/fonts/`), the instance Hiki uses:
weight 400, grade 0, optical size 20, not filled. `tools/make-symbols.py` cuts Hiki's 15 MB variable
font down to the listed glyphs (about 90, 18 KB, `fonts/MaterialSymbolsSumi.ttf`) and writes
`qml/Symbols.js` (icon name to codepoint). The glyphs are drawn by codepoint, so the font needs no
ligature tables. `symbols.json` maps the core's icon names (`ic_menu_*`, the ones actions carry) to
symbols, so core actions get them with no change. A name it does not map stays a scribbleres/icons SVG
through `IconProvider`: these are Sumi's own tools with no fair symbol (tape, ruled insert space, ruled
select, the skip-lines/ruled/erase-stroke toggles, stretch). To add one, edit the JSON, rerun the
script, rebuild. Every icon goes through `Icon`; `BarButton` had its own `Image`, which is why the
toolbar kept the old icons at first.

## Title font (`Tokens.titleFontFamily`, `titleWeight`)

Headline titles (home header, Settings page, dialog titles) use `fonts/Satoshi-Variable.ttf` (Fontshare,
ITF Free Font License, beside it) at wght 600; body text stays on the static `Satoshi-Medium.otf`. The user
asked for "about 550", but Satoshi's 550 is hardly distinguishable from 500.
- Set the weight **only** as `font.variableAxes: { "wght": ... }`. `font.weight: 550` on this family snaps
  to the nearest named instance (Bold), and the default instance with neither is Black (900).
- The FFL forbids modifying the font, **subsetting and static instancing included**, so the variable
  file ships unchanged. It also forbids redistribution through a repository; the Medium file was
  already in the repo under the same license, so whether a public repo is fine needs checking.
- To compare weights, render offscreen with `/usr/lib/qt6/bin/qml` and measure the grab's **alpha**
  channel (the grab has a transparent background).

## Highlighter opacity in the More menu (`HighlighterOpacityControl.qml`)

With the highlighter in hand (`OptionsRow.highlighterActive`: stroke mode and `canvas.tool === SumiCanvas.Highlighter`,
so not the pen, tape or ephemeral pen) the More menu (`PenOptionsMenu`, `highlighter` property) starts with a
"Highlighter opacity" segment: a percent label and a `ToolbarSlider` as wide as the menu, 10-100 in steps of 5. It
edits the one global `highlighterOpacity` preference through `canvas.setPref` (what Settings > Tools edits,
[highlighter.md](highlighter.md)), which the core applies live to every highlighter stroke, not just new ones; no new
storage. It re-reads `prefValue` on `prefsChanged`, so Settings and the slider stay in sync (an off-preset value selects
no Settings choice). The phone reaches it through the options menu's More Options (the menu's own segment is gone).

History: aaea875 put the slider on the highlighter's row (divider + 168 px); the user found the row far too wide and
meant the popup that More opens (2026-12-11), so it moved there (see "Row widths" under Per-tool quick settings).
The user also reported a crash "moving it"; not reproduced with an ASan+UBSan build (core `SANITIZE=1
BUILDDIR=QtHostAsan`, app built with `-fsanitize=address,undefined`) on the old row (slider drags, More open, tool
keys, undo/redo, Settings presets while the row showed, phone menu slider + preset/Center on Line/Draw Lines taps
that rebuild its Repeater, phone -> wide resize with the menu open) nor on the new menu. Untested: the iPad build,
tab switches with a popup open. Traps: a bare `revision` statement in a QML binding block is optimized away and the
binding never re-evaluates - use it in an expression; the control is built before the core is ready, hence the
`canvas.ready` guard.

## Pen quick settings (`OptionsRow.qml`, `ColorMenu.qml`, `PenWidthMenu.qml`, `PenOptionsMenu.qml`)

The options row under the toolbar has what the ugui pen toolbar has (read
[pen-storage.md](pen-storage.md) first). Every change goes through `PenToolbar` itself, through
`SUMI_QT_HOST` methods named `host*` in `pentoolbar.h`, so the one-writer rules hold: `updateWidth()` is
still the only writer of a width, Relative restores rather than converts, swatches stay `ColorRef` slots.
The ugui lambdas for pen tip, pressure, Center on Line and the picker's snap became the methods both use
(`setPenTip`, `setPressurePercent`, `setCenterOnLine`, `themeSnapped`).

- **API**: `SumiHost::penState()` fills a plain `PenState` (width and its text/label, 8 presets with
  text and preview width, tip, pressure, Center on Line offered/on/offset, snap, draw lines, dash
  style); its bytes are mixed into `uiStateHash()`, so any pen change refreshes QML. `SumiCanvas.pen` is
  that as a map; each setter (`pickSwatch`, `addSwatch`, `setSwatch`, `deleteSwatch`,
  `insertCurrentSwatch`, `pickPenColor`, `setPenWidth(Text)`, `stepPenWidth`, `setPenWidthRelative`,
  `setPenTip`, `setPenPressure`, `setPenCenterOnLine/Offset`, `setPenSnapToGrid`, `setPenDrawLines`,
  `setPenDashStyle`) ends with `syncFromCore` + a frame.
- **Row**: a tap picks a swatch; a tap on the selected one, or right click / long press on any
  (`BarButton.secondaryClicked`), opens the colour menu on it. `+` adds a colour. Presets draw
  **relative to each other** (`Tokens.penPreviewLine`, see "Pen width previews"); a tap on
  the selected preset opens the width menu on that preset. The marker and tape get Center on Line; `⋮`
  is More. The shapes row gained a colour swatch and a width button with the same menus.
- **Menus** are `MenuPanel` (a popup under the toolbar, Escape closes) holding `MenuSegment`s, Hiki's
  connected surfaces; a number or text field is a stadium segment of its own (`MenuFieldSegment`,
  `StepperField`: − field +, typed values apply on Enter or focus loss).
  Colour menu (modelled on Hiki's ChoicePalette): theme grid, "Custom colour…" opening H/S/L sliders
  and a hex field, Cancel/Apply; editing a swatch adds Insert Current and Delete Swatch (the last
  swatch cannot go; the pen moves on only if it was on the deleted one). Width menu: presets, Width
  stepper (edits the opened preset: `hostEditingPreset` counts as the ugui preset editor being open),
  Relative size (pens) or line style (shapes). More: pen tip choice, Pressure, Line offset (when Center on
  Line applies), Snap to Grid, Draw Lines, "Pen settings…" (Settings on the input page).
- **Traps**: the hex field must react to `onTextChanged` only while focused and the text is a full hex
  (`Qt.color("#")` errors, and `textEdited` missed paste). The toolbar's `implicitWidth` is the bar's own,
  or a wider options row pushed the bar off centre. A custom-width button at the end of the row was
  dropped: it appeared and vanished with the width, moving the row under the pointer.
- **Persistence** is the core's config, written at a clean exit. **`--library` turns config saving off**
  (`scribbleapp.cpp`), so a run with it never persists pen changes; checking persistence needs a launcher
  without `--library` (a scratch `HOME` still keeps the library away from the real one; the debug core
  writes `write.xml` beside the binary in `sumi-qt/build/`). Verified across a SIGTERM restart: deleted
  swatch, typed preset width, Chisel, pressure, the marker's Center on Line.

## Rule colour: grey vs blue (sRGB blending)

Reported: ruled lines grey on the canvas, blue in the paper previews, and "turning blue" after a pan or zoom.
**Root cause: the host drew without sRGB (linear light) blending, which the ugui app uses (cfg `sRGB`, on by
default).** The rule colour itself was always right - `#9F0000FF`, blue at 62% - and identical on the direct
and the canvas-layer path (measured: no pan or zoom changed a pixel at the same zoom). What differs is how a
translucent colour is blended over the paper:
- **Host before**: blended on the encoded values, 255*(1-0.62) = **(96, 96, 255)** at 100%: a dark, saturated
  1 px line, which reads as grey - especially in a downscaled screenshot, which is how the agents saw it.
- **ugui** (and the host now): blended in linear light, then encoded: **(165, 165, 255)** at 100%, a light
  blue. Verified: the host now measures exactly the value ugui's formula gives, and ugui's own canvas at its
  scale 0.76 measured (210, 210, 255), the same formula.
- **"Blue after a zoom"**: rule lines carry `write-scale-down` (opacity times scale squared below 1), so zooming
  out made them lighter - (198, 198, 255) at 60% - which no longer read as grey. A pan only changed what was in
  view. The previews (software painter, small scale, the same opacity rule) were light for the same reason.
- **Every translucent colour** was affected the same way (highlighter, antialiased ink edges), so this brings
  the whole canvas in line with ugui, not only the rule lines.

**Fix** (`Application::hostInit`/`hostRender`, application.cpp): the nanovg context gets `NVG_SRGB` and the pane
and canvas-layer framebuffers `NVG_IMAGE_SRGB` when cfg `sRGB` is on, as in ugui's `SDL_main`. Qt's window
framebuffer is not sRGB, but nanovg never draws into it: `GL_FRAMEBUFFER_SRGB` is turned on only inside
`hostRender` while nanovg draws, and **off for each blit** to Qt's framebuffer, so the blit is a raw copy of the
encoded values (the trick `CanvasLayer::shift` already used), and off again when `hostRender` returns - the GL
context is Qt's, and Qt's own drawing must not be encoded. ugui turns it on once at start; here that would
leak into Qt. Not changed: paper previews and page thumbnails still render with a non-sRGB software painter,
as the core's own thumbnails do (`scribblearea.cpp`: "disable sRGB for better contrast").

## Traps found

- **Uninitialized `SDL_Rect` in `getScreenPageDims()`** with no video subsystem gave a garbage page
  height and an endless loop in `Page::generateRuleLayer()`. Zeroed now, and the host passes the
  screen size. Any other `SDL_GetDisplay*`/`SDL_GetWindow*` caller is a candidate for the same bug
  (`svggui.cpp` touch path calls `SDL_GetWindowSize`).
- A QML `Shortcut` listing `StandardKey.Redo` plus `"Ctrl+Shift+Z"` fires nothing: on Linux the
  standard key already contains it, and a duplicate is ambiguous.
- A debug core crashes on purpose on a failed `ASSERT`; ptrace attach is blocked here, so launch under
  gdb inside the display to get a stack.
- **A `MouseArea`'s `enabled` is its own property**, not `QQuickItem::enabled`: a disabled MouseArea is still
  an enabled item (`isEnabled()` true). `topmostInputItem()` checked only `isEnabled()`, so the two always
  present full-canvas pass-through MouseAreas (NavigationBar's readout one, the floating sidebar's) hid the
  canvas from the pen and every finger - `paneAt` never found a pane and the pen path had never worked. It
  now reads `property("enabled")`, which is the MouseArea's for a MouseArea and `isEnabled()` otherwise.
  When one of them is enabled (a readout being typed in, the floating sidebar open) a pen or finger press
  there is Qt's and closes it, but does not reach the canvas, unlike a mouse press.
- **Synthetic touch after an `agent-display.sh click/stroke` crashes inside Qt** (`handleTouchEvent`,
  in the input-device registry walk between `QInputDevice::operator==` and `isRegistered`): every
  agent-pointer call creates and destroys a Wayland virtual pointer, Xwayland/xcb hot-unplugs a pointer
  device each time, and Qt 6.12 keeps a stale device that a later device lookup dereferences. Not our code
  and not the touch path (it faults before queueing the event, with QTest's injector too); keep mouse and
  synthetic touch in separate sessions. Keyboard (`key`) is fine.

- **A popup with no size swallows the wheel.** `MenuPopup` is a template `T.Popup` with no implicit size, so
  its popup item was 0 x 0 (the content is drawn outside it, which looks fine and clicks still work). A modal
  popup only lets the wheel through where its popup item contains the point, so the wheel over the Add Page
  grid (and any scrolling menu content) did nothing. `implicitWidth/Height` from the content (plus
  padding) fixed it; `TagMenu`, `MenuPanel` and `PickerPopup` already set theirs. A new popup needs this too.
  (Settings and the other dialogs are sized and scrolled all along.)

## Create Link

The selection bar's Create Link is `LinkDialog.qml`, the ugui `LinkDialog`'s behaviour on the crop dialog's
pattern: `ScribbleApp::createLink()` calls `SumiHost::openLinkDialog(doc)` in host builds, which makes a
session; its revision goes into `uiStateHash`, the canvas exposes it as `linkRevision`, and the popup opens
on it. Accept and cancel end the session (`acceptLink` / `cancelLink`); a session whose document stopped
being the active one is dropped.

- **One model, two frontends.** The logic moved out of the ugui dialog into `LinkModel` (`linkdialog.h`,
  no widgets): it reads the selection's href, colour, outline and the open tabs, parses an existing href
  (`#pg-`, `#b-`, `<path>#page=N`, URL), counts another document's pages (`setTargetDoc`, loading it only
  for that) and `apply()`s. The ugui `LinkDialog` and the host both call `apply`, so an **unchanged OK keeps
  the old href** in both (checked: a hand-written `#page=3` survived OK; changing the page made `#pg-...`).
- The dialog: Outline / Page / URL as equal choice buttons (`primary` selected); the outline as joined rows
  (indent by level, page trailing, the current page's entry in `currentContainer`); Page lists the open
  documents ("This Document" first) plus "Other Document..." (a `FileDialog`), then a page stepper "of N";
  URL a text field; colour cells from the pen swatches plus a custom colour. Tokens under `link*`.
- Verified: an outline link (followed with Pan to its page), a page link, a URL link, another document's page
  (`../home/Documents/saved-untitled.svgz#page=1`, followed with Pan: it opens in a new tab). A Pan tap on a
  link right after drawing or selecting may select instead - clear the selection first.

## File pickers and drop

Every core file chooser (Save As, Export PDF/PNG/SVG, Insert Document, Insert Image, import, the link
dialog's other document) goes through the core's `FilePicker::systemPick`, which in host builds calls
`SumiHost::askFilePath` -> the canvas's handler -> signal `filePickerRequested` -> `CoreFilePicker.qml`
(one Qt `FileDialog`) and waits in a nested `QEventLoop`, like `askMessageBox`. `FILE_NOT_SHOWN` (asked
during rendering, or while another picker or box waits) maps to UNAVAILABLE, the core's old fallback.
The start folder is the last pick's folder, else Documents, else home (`pickerFolder()`); saving gets one
name filter per extension and `defaultSuffix` from the chosen filter, so a typed name gets its extension.

- **`popupType: T.Popup.Item` is required** on every `FileDialog` here. Qt's own fallback dialog (no
  platform theme, as in the agent display) otherwise opens as a separate window, and in cage closing it
  crashed Xwayland (`pointer_handle_leave` BUG in session.log) and keys stopped reaching the app. As an
  item inside the window it survives. A native dialog is unaffected. `PagesController` and `HomeScreen`'s
  own FileDialogs still use the default.
- Qt's fallback dialog does **not show the suggested name** for a file that does not exist yet (Save As
  "Untitled", export names); a native dialog does. Setting `selectedFile` (before or after `open()`) or
  `currentFile` did not help (Qt 6.12). **`FileNameHint.qml`** works around it: right after `open()` the
  caller runs `nameHint.show(name)`, which finds the dialog's `fileNameTextField` in `T.Overlay.overlay`,
  puts the name in and selects it without its extension (re-applied for ~300 ms in case the first folder
  listing clears it). `CoreFilePicker` passes the core's `suggestedName` (Save As: the document's file name or
  "Untitled.svgz"; exports `<doc>.pdf` / `-p1.png`) and `PagesController`'s export dialog its
  `pagesExportName`; Open dialogs get nothing. It does nothing when no such field exists (a native dialog).
  Checked: Save As of an untitled document, Export PDF, and the Pages view's PNG export all show and save
  with the name.
- New (Ctrl+N) in the host opens an untitled tab (`doNewDocument()`; there is no ugui library to pick from),
  which is what made Save As of an untitled document testable: it wrote the file and renamed the tab.
- **Drop**: a `DropArea` in `Main.qml` (`dropUrls`). In the editor it calls `ScribbleApp::dropFile(path,
  pos)`, the body of the SDL `dropEvent` moved into a function (a NaN position means the SDL mouse
  position, the old behaviour), so a document opens in a tab and an image or SVG is inserted where it was
  dropped. On the home screen it imports into the library and opens, as the import FAB does. Checked by
  calling `dropUrls` from a temporary shortcut (the agent display cannot drag between windows): the photo
  was inserted at the point. A real XDND drag was not tested.
- Verified: Save As of an untitled document, Export PDF (4 pages, the links as `/Link` annotations), Export
  PNG (cancel), Insert Image, the link dialog's other document.

## PDF import (`ProgressDialog.qml`, `PageNumberDialog.qml`; core: [pdf-import.md](pdf-import.md))

Import PDF (home screen), Insert PDF (the Add Page menu: the PDF's pages after the current page) and Insert PDF
in the "+" menu (one page as an image) run the core's own code, so the pages are exactly the ugui app's: the
page image in the rule layer, `write-pdf-background` + `write-no-dup`, page size from the PDF, one undo step
for an insert.

- **Linking.** `sumi-qt/CMakeLists.txt` links with `--exclude-libs,libsumicore.a` and `--gc-sections`. MuPDF
  brings static FreeType, libjpeg (9) and zlib, and Qt loads the shared ones; an executable exports every symbol
  a shared library on the link line refers to, so without `--exclude-libs` the core's `FT_*`/`jpeg_*`/zlib
  would interpose Qt's (libjpeg-turbo has another ABI). `nm -D --defined-only SumiQt` lists no `FT_`, `jpeg_`,
  `fz_` or `inflate` symbol. `--gc-sections` drops the MuPDF nothing reaches (the core objects are compiled with
  `-ffunction-sections -fdata-sections` when `PDF_IMPORT=1`).
- **Size** (debug core, stripped SumiQt, both with the link options): 22.3 MB without, 24.8 MB with MuPDF,
  **+2.5 MB** - about the ugui build's +2.2 MB, MuPDF being `-Os` in either.
- **The busy box.** The core's `ProgressBox` (Import/Insert PDF, Noteful import) runs the whole import inside
  one core call on the UI thread. Under `SUMI_QT_HOST` it calls `SumiHost::showProgress(title, message)` from
  its first `update()` on, and `endProgress()` from `close()`, instead of making a ugui popup (which would be an
  invisible modal over the headless window). `SumiCanvas::reportProgress` sets `progressShown/Title/Message`
  for `ProgressDialog.qml` and lets a frame through when the box opens and then at most every 100 ms:
  `processEvents(ExcludeUserInputEvents | WaitForMoreEvents)` until `frameSwapped` (the update request is
  itself an event that may not be pending yet; capped at 250 ms). `coreAvailable()` is false while the box is
  up, so pumping, commands and input stay out of the core; only rendering reaches it, as during a message box.
  Input made meanwhile is delivered after the import, as SDL queued it in ugui. The dialog has no
  transitions: an animation would be caught at a frame every 100 ms.
- **The insert-page prompt.** Insert PDF (one page) and Insert Document (one page's ink) asked with a ugui
  `TagNameDialog` "Insert page (1-N)", which the host skipped - so every multi-page file dead-ended. Both now go
  through `askInsertPage()` (scribbleapp.cpp): the ugui dialog in the ugui build, `SumiHost::askPageNumber` in
  the host, which waits in a nested loop like `askMessageBox` for `PageNumberDialog.qml` (a page stepper "of N"
  as in the link dialog, Cancel / Insert). Where it cannot ask (`PAGE_NOT_SHOWN`), the first page is taken.
- Verified in the agent display (3-page and 39-page A4 PDFs made with `gs`/`qpdf`): Import PDF from the home
  screen (the box counting pages, the notebook opening with every page; the file's images in the rule group
  with both classes), Insert PDF of 3 pages into a 3-page notebook (6 pages), Insert PDF one page with page 3
  picked in the prompt (inserted, selected) and its undo, and a `PDF_IMPORT=0` build (Import PDF dimmed). Not
  verified: Noteful's box, the prompt's Cancel, Insert Document's prompt (same function), the memory-limit
  message.

## Whiteboard dialogs (`WhiteboardDialog.qml`, `WhiteboardInfoDialog.qml`, `WaitDialog.qml`; core: `scribblesync.cpp`)

Create Whiteboard (editor overflow), Join Whiteboard (home FAB menu), the login, the "Connecting" /
"Reconnecting" wait, Whiteboard Info (users, Disconnect) and a Whiteboard submenu. All networking is still
the core's (`syncAPICall`, `ScribbleSync`); QML only shows the forms.
- **Flow.** `shareDocument()` / `openSharedDoc()` do their old checks (disconnect question, `maybeSave`), then
  `requestDialog(DIALOG_WHITEBOARD_CREATE / _JOIN)` and return. The ugui `syncSignIn` loop was split into
  `syncSavedLogin`, `syncPasswordHash` and `syncAuth`, so the ugui path is unchanged and the host steps reuse
  them: `hostWhiteboardDefaults` (random 6-character id, document name, `syncServer`), `hostWhiteboardSubmit`
  (validates the id, tries the saved login, auths) answers `WHITEBOARD_DONE / FORM / LOGIN` with a message;
  LOGIN switches the dialog to its login stage (`hostWhiteboardLogin`), FORM shows the error under the form,
  DONE closes it and `HostDialogs.whiteboardOpened` hides the home screen. Pending state lives in
  `ScribbleApp::hostSwb`; `whiteboardCancel` clears it. The address syntax is still
  `[user[:pass]@][server/]id[?query]`: the dialog composes `server/id` unless the ID field already holds a
  `/`, `@` or `swb://`. The Server row is new (ugui asked for it only inside the address).
- **The wait** (`SumiHost::waitForCore`, `endWait`; `SumiCanvas::m_waitLoop`): `connectSync` used to re-enter
  the ugui event loop in a message box until the first page arrived. Here it is a nested `QEventLoop` in which
  `pumpCore` **keeps running the core** (`waitMayPump`, guarded by `m_waitPumping` against re-entry) - a
  message box's loop blocks pumping, and the page that ends the wait would never be read. The core ends it with
  `endWait()` (where ugui called `currDialog->finish`); Cancel answers `WAIT_CANCELLED` and `connectSync`
  disconnects. Input to the canvas is blocked while waiting (`coreAvailable()`).
- **Queued socket events after a cancel** (`ScribbleSync::sdlEvent`): events already queued when
  `disconnectSync()` ran used to be handled - a RECV reads 0 bytes from the closed socket, DISCONNECTED/ERROR
  schedule a reconnect - and each set `SYNC_DISCONNECTED`, leaving a session that looked open with no timer to
  reconnect (the bar chip stayed after Cancel). `sdlEvent` now drops socket events once `SYNC_OFF`.
- **`User-Agent` header** (`syncAPICall`): it was sent as `User Agent:`, which Node's HTTP parser answers with
  400, so every API call failed against the stylusboard server. Fixed in the core, so ugui benefits too.
- **State to QML**: `whiteboardState()` (session/active/rx-only bits, user count in bits 8-15; 0 unless
  `ScribbleSync::isSessionOpen()`) is in `uiStateHash`. It drives the Whiteboard submenu in the editor overflow
  (Info, Sync View, View Master, Send Immediately, Disconnect - shown for the whole session, not only while
  syncing) and a navigation bar segment (people icon + count, opens Info). Info lists the users as joined
  rows (scrolls past `whiteboardUserRowsMax`), follows joins and leaves, and closes when the session ends.
- **Status lines** (`showNotify`, e.g. "Connected as alice to whiteboard ...", "bob disconnected.") go through
  `SumiHost::postStatus` to the snackbar.
- New tokens: `formTextFieldWidth`, `whiteboardDialogWidth`, `whiteboardUserRowsMax`. `TextFieldRow.qml` is a
  `FormRow` with a text field.
- **Test server**: the stylusboard Node server (`/home/jan/Documents/AppDev/stylusboard`, `node whiteboard.js`;
  API port 7000, sync 7001; anonymous mode accepts any login). Run the app with `--syncServer=localhost`.
- Verified with two instances (`AGENT_DISPLAY_NAME=sync1/sync2`, scratch HOMEs and libraries, dark theme):
  create form and its ID validation, login stage, a login HTTP error shown in the form, create + connect
  (snackbar, chip), join from the home FAB with the other side's strokes arriving both ways, join of a
  nonexistent ID (error), Info with one and two users, the submenu, Disconnect with its question (the other
  side sees "bob disconnected." and its count drop), the Connecting wait on an empty board and its Cancel
  (socket closed, chip gone).
- Not verified: a real 401 "Incorrect password" (the anonymous server accepts everything), lecture mode /
  rx-only, the Reconnecting wait, the Sync View / View Master toggles, Create while already connected, the
  light theme. The login dialog stays (dimmed) behind the Connecting wait. A cancelled join keeps the saved
  placeholder document, as in ugui.

## Desktop integration, scroller, cursor (`sumi-qt/linux/`, `ScrollerOverlay.qml`, `sumipane.cpp`)

- **Desktop entry.** `sumi-qt/linux/SumiQt.desktop.in` + `install.sh` install the entry and the logo
  (`scribbleres/write_512.png` scaled to 48-512) under `${XDG_DATA_HOME:-~/.local/share}` only (`--binary`,
  `--uninstall`; test with a scratch `XDG_DATA_HOME`). `Exec=<binary> %F`, `MimeType=image/svg+xml;
  image/svg+xml-compressed;` (ugui's claims svg only; `.html` is deliberately not claimed - it would make Sumi
  the handler of every web page). The binary is not copied: the app reads fonts and icons from the source
  tree. `main.cpp` calls `setDesktopFileName("SumiQt")`, so Wayland matches the window to the entry.
- **`SumiQt <file>`.** The core opens it; the outside-the-library question is asked from
  `hostStartupPrompts()` (see "Start-up questions"). `SumiCanvas::commandLineDocument` keeps the editor
  showing it at start instead of the library (`Main.qml onReadyChanged`), overriding `reopenLastDoc`.
- **Scroller** (ugui `ScribbleWidget::setScroller/setScrollPosition/showScroller`). `SumiHost::paneScroll`
  (`ScribbleView::getScrollPosition`, the value ugui feeds `setScrollPosition`) is polled per visible pane
  after every frame (`SumiPane::pollCore`, applied from the event loop; not in `uiStateHash`, which would
  rebuild the UI on every pan). `ScrollerOverlay.qml` per pane: 4 px bar (min 60 long) + 40 px round handle,
  lit for 2.5 s after a scroll, then dimmed to 0.36, or hidden with `autoHideScroller`; the handle drags
  by absolute position (`SumiHost::setPaneScroll` -> `scrollFrac`, the sign ugui's drag uses). Tokens
  `scroller*`. Hidden while the content fits.
- **Cursor.** The core already decides it (`cursorMode`, `drawCursor`); `ScribbleArea::hostCursorKind` mirrors
  the SDL_SetCursor block and `SumiPane` applies it with `setCursor`: arrow; none (Hide while drawing,
  Custom - the core draws its own circle); pen dot / eraser ring made as ugui's cursor images; pan = hand.
  So **Hide only hides for pen/touch**, like ugui (a mouse cursor is never hidden). The core sets it on
  press, release and motion, so entering a pane sends one move (`hoverEnterEvent`); other hover stays out.
- **Settings hidden in Qt**: `linuxWayland`, `glRender`, `undoCircleSteps` (`SettingsCatalog.hidden`).
  **topTabBar Off is not offered** (`omitChoices`; a stored 0 shows as Library only, `valueAlias`): the Qt bar is
  the only home for the library button, View and the overflow menu, which ugui's Off moves onto the toolbar,
  and Qt has no such toolbar section. Library only already did what it does in ugui (tabs in the Tabs view).

## iOS build (`.github/workflows/ios-qt.yml`, `sumi-qt/ios/`)

An ad hoc signed iPad IPA of the Qt frontend, built on GitHub's macOS runner, **dispatch only**:
`gh api -X POST repos/Tear4Pixelation/sumi-notes/actions/workflows/ios-qt.yml/dispatches -f ref=qt`. The file
also sits on master (one commit, the file alone) because a `workflow_dispatch` workflow can only be started once
a file of that name is on the default branch; a run uses the dispatched branch's copy. Artifact
`sumi-qt-ios-adhoc-ipa` (`Sumi-qt.ipa`) plus `sumi-qt-ios-dsym-<build>`; signing secrets and installing as in
[ios-build.md](ios-build.md).

- **Same app as the ugui iOS build**: bundle id `de.gipflig.sumi` (taken from the profile, as `ios.yml` does), so
  installing it replaces that app and keeps its container: config `Library/write.xml`, library `Documents/Sumi/`,
  undo history. The core is built with `PLATFORM_IOS`, so every path is the ugui app's code
  (`ScribbleApp` constructor, `initLibrary()`, the container-move fix) - nothing host-specific there.
- **Pipeline**: SDL `write-mac` (`SDL-Makefile.ios`) → `make IOS=1 QT_HOST=1 DEBUG=0 corelib`
  (`QtHostRelease/libsumicore.a`: the core, ugui, MuPDF and `ios/ioshelper.m`) → Qt 6.12.0 for iOS via aqt
  (6.12.1's iOS repository fails aqt's checksum; desktop Linux is 6.12.1) → `qt-cmake -G Xcode` (`ios/ios.cmake`)
  → `xcodebuild` with `CODE_SIGNING_ALLOWED=NO` → `codesign` with `syncscribble/ios/Sumi.app.xcent` filled in, as
  `Makefile.ios` does. Qt is static on iOS, so nothing nested needs signing.
- **No `main` to rename**: on iOS `SDL_main.h` already turns the core's `main` into `SDL_main`, and SDL's own
  `main` (`SDL_uikit_main.o`) is never pulled since the host defines one. But SDL then refuses `SDL_Init` until
  `SDL_SetMainReady()` - `hostInit` calls it (without it: no event queue, so no core timers).
- **GLES 3**: `main.cpp` asks for an OpenGL ES 3.0 context on iOS (Qt Quick's default there is Metal); the core
  uses nanovg's GLES 3 backend and no GL loader. Framebuffer fetch stays on, as in the ugui iOS app.
  **No sRGB pane framebuffer on iOS**: a GLES 3 blit always decodes an sRGB source (no `GL_FRAMEBUFFER_SRGB`
  switch), so the copy into Qt's linear framebuffer would come out dark. The iOS host blends in gamma space,
  without touching the shared `sRGB` config value - translucent colours (rule lines, highlighter) can look a little
  different from the ugui app.
- **Pickers, camera, share sheet**: the core's iOS code (`FilePicker` → `iosPickFile`/`iosShareFile`, Insert Image →
  `showImagePicker`, scan → `showScanImagePicker`) presents over `presenterViewController()`, which in the host is
  whatever Qt's root view controller (found through the window scenes, not `UIApplication.delegate.window`: the
  delegate is Qt's) is showing on top. Start-up in the host calls `initLibraryMode()` only, never
  `initDocumentBrowser()` (it would replace Qt's root view controller), then goes on as on desktop (open tabs, last
  document). `ScribbleApp::dropFile` does not exist on iOS; `SumiHost::dropFile` is a no-op there.
- **Suspend save**: `QGuiApplication::applicationStateChanged` (direct connection: it arrives inside UIKit's
  callback) calls `SumiHost::appSuspending()` on Inactive and Suspended - the ugui app's save on
  `SDL_APP_WILLENTERBACKGROUND`, which SDL sends on every resign active. Suspended also sets
  `Application::isSuspended` and `SumiCanvas` draws nothing until Active. See "Background save and undo
  history" below for the lock screen and the history that did not survive a kill.
- **Resources from the bundle**: `sumiResourcePath()` (`iconprovider.cpp`) - on iOS `icons/` and `qtfonts/` beside
  the executable and the scribbleres fonts plus `Intro.svg` at the bundle's top, where the core's `appDir`
  (`SDL_GetBasePath()`) finds them; copied by a POST_BUILD step in `ios.cmake`. Desktop still reads the source tree.
- **Edge to edge, safe area, window controls.** `Window.Maximized` plus `Qt.ExpandedClientAreaHint` on iOS/Android
  (Main.qml): Qt then keeps the maximized geometry at the whole UIWindow instead of cutting the safe area off
  (qioswindow.mm `setWindowState`; without the hint the status bar was a black strip), re-applies it on every
  layout so the window follows iPadOS resizing (qiosviewcontroller.mm `viewDidLayoutSubviews`), and picks
  `UIStatusBarStyleDefault` (qiosviewcontroller.mm `updateStatusBarProperties`), whose text follows the UIWindow's
  light/dark style - `iosSetDarkAppearance` (`ios/iosplatform.mm`) sets `overrideUserInterfaceStyle` from the app
  theme. The UI pads itself with QML `SafeArea` (Qt 6.9+): the top bar takes the top inset as padding with its
  surface under the status bar, nothing below it takes any (as ugui, [document-library.md](document-library.md)
  "Top inset"); the bottom inset (home indicator) keeps the unframed canvas above it as the
  old maximized window did. The home screen and the pane beside a pinned sidebar reach further (the pane ends
  `paneMargin` above the window's edge; the bottom rows, FAB, select bar and navigation bar keep clear of the
  indicator): stopping at the inset left a gap of inset + `paneMargin`, in which the hidden editor's navigation bar
  cast its shadow over the library. iPadOS 26 window controls are **not** in the safe area for an app built with the
  iOS 26 SDK (only apps in compatibility mode get a top inset for them): `iosWindowControlsInsets` reads
  `UIViewLayoutRegion safeAreaLayoutRegionWithCornerAdaptation:` (horizontal and vertical) with
  `edgeInsetsForLayoutRegion:` on Qt's view, and the top bar adds the horizontal excess to its leading padding
  (`SumiCanvas.windowControlsLeading`, re-read on resize and safe area changes and 250 ms later).
  `UIRequiresFullScreen` is false. The workflow prints the SDK's `LayoutRegion` declarations and Qt's
  `QT_FEATURE_tabletevent` before configuring.
- No Qt image format plugins (`qt_import_plugins(... EXCLUDE_BY_TYPE imageformats)`): the UI decodes no image
  itself, and Qt's libjpeg would meet MuPDF's (libjpeg 9) in one static link.
- **Minimum iOS 18** (`MinimumOSVersion` 18, Qt 6.12's deployment target; the ugui build allows 15). Xcode 26.6 on
  the runner. The IPA is ~22 MB (the 64 MB binary is not stripped; symbols also go to the dSYM artifact).
- First green run: 48293884509 (2026-12-09, commit 3b81ed6). Checked in the IPA: bundle id, Info.plist keys,
  entitlements (team N3X8XH24MK, `get-task-allow` false), `codesign --verify --strict`, fonts/`Intro.svg` at the top,
  `icons/` (130 SVGs) and `qtfonts/`, the iOS platform plugin and every QML module the UI imports statically
  registered, one libjpeg (MuPDF's). Qt also adds its own `LaunchScreen.storyboardc`; the plist names `LaunchView`.
- First iPad run (IPA c3bf4a8): the Pencil drew as a finger/mouse, a finger did nothing on the canvas, a black
  status bar strip, window controls over the top bar - see "Touch" (the overlay trap) and the bullet above. Still
  untested on a device: the fixes for those, Pencil pressure feel (scaled to ugui's `force / 2`), palm size
  rejection (impossible through Qt: no contact size), the pickers and camera over Qt's view controller,
  the share sheet's popover anchor, "Open in Sumi" from Files (Qt's app delegate gets the URL, not ioshelper's
  `SDLUIKitDelegate(Drop)`: very likely not handled), the home screen's and Pages view's own Qt `FileDialog`s
  (Qt's iOS document picker; security-scoped URLs), safe areas with the status bar shown, rotation, and resume.

### Background save and undo history (2026-12-10)

Report: work lost on the iPad around the lock screen, once, not reproducible; most likely a page deleted
by accident, the app killed in the background, and after the restart the delete could not be undone.

- **The document itself was saved; the lock takes the home gesture's path.** Qt's iOS plugin turns
  `UIApplicationWillResignActive` into Inactive and `DidEnterBackground` into Suspended (it passes Inactive
  explicitly, as `applicationState` still reads Active at that point) and delivers both synchronously, so the
  direct connection runs `appSuspending()` inside UIKit's callback, before iOS suspends. The lock sends both,
  like the home gesture. The save is not tied to rendering: no timer, no frame. The thumbnail is drawn with
  the SW painter, so no GL runs in the background. The basic render loop means `m_rendering` cannot be true
  in that callback. The "OpenGL ES calls are not allowed while an application is backgrounded" lines in
  `ipad-syslog-4` (21:57:29, build e353f9c) are Qt's own `QRhiGles2` makeCurrent being refused after
  `glFinish` and deactivate: a refused call, not the GPU kill, and 94ce5ac stops all rendering there anyway.
  No `beginBackgroundTask` was added: the save runs at Inactive, while the app is still in the foreground.
- **Root cause: the undo history was never kept on iOS** (either UI). `ScribbleApp` sets
  `savedPath = "Library/saved/"` on iOS, *relative* to HOME, and `UndoPersist::dir` came out as the
  relative `Library/undo-history/`. Nothing makes HOME the working directory: an iOS process starts in `/`
  (SDL's app chdirs into its read-only bundle), and no `chdir` exists in the core, the host or ulib. So
  `createPath()` failed, `UndoPersist::save()` returned false without a word, and every reopen, including the
  one after iOS killed the app, came up with no history. Fix: on iOS the folder is
  `$HOME/Library/undo-history/`, resolved at every start (HOME moves with app updates). A failed folder or
  sidecar write is now logged (`PLATFORM_LOG`), so it shows up in the device log.
- **Second iOS key trap, fixed with it**: `docKey()` stripped `getenv("HOME")` from a path that
  `canonicalPath()` does not de-symlink, so `/var/...` and `/private/var/...` gave the same document two
  keys (and with the HOME prefix not stripped, a key that changes with the container). Both sides now go to
  the short `/var` spelling first, as `DocLibrary::contains()` does.
- **Third: the on-disk byte cap dropped a large page delete.** `undoPersistMaxKB` (4 MB) cut at the first
  step over it, newest first, so a deleted page heavier than that (a PDF page or images) left *no* history,
  and the sidecar was removed. The newest undo step is now always kept, as the in-memory cap already did.
  Still a limit: once newer steps follow such a delete, the persisted history stops before it (contiguity,
  [undo-persistence.md](undo-persistence.md)). The in-memory cap (`undoMaxKB`, 10 MB) also drops a delete
  bigger than that as soon as one more step follows it, in the running app too.
- **The fingerprint is not the problem.** `Document::save` flushes and commits (temp file renamed over the
  target) before `UndoPersist::save` fingerprints the file, and the sidecar holds the items' held state
  against exactly that file, so a reopen after the background save matches.
- **A stroke still being drawn when the save runs is dropped**: `saveDocument()` starts with
  `doCancelAction()`. Only that one unfinished stroke; iOS cancels the touch on lock anyway. Not changed.
- **Debug hook**: `SUMI_LIFECYCLE_SIGNALS=1` (Linux) makes SIGUSR1 run `applyLifecycleState(Inactive)`
  then `(Suspended)`, the code iOS's lock runs, and SIGUSR2 `Active`. Verified with it in agent-display:
  Pages view, Delete Page, SIGUSR1 (document and sidecar written), `kill -9`, relaunch: the undo button is
  enabled and one tap brings the deleted page back. On Linux the folder was always absolute, so this proves
  the host's path, not the iOS folder. `undoPersistTest()` gained the over-cap page delete (fails with the
  cap fix reverted).
- **Only the iPad can show**: that `Library/undo-history/*.undo` now appears in the app container after
  going to the background, and that delete, lock, kill (swipe away from the switcher), reopen, undo brings
  the page back. No "Cannot create undo history folder" / "Writing undo history" line should appear in the log.

## Quit, Discard Changes, library, recent (parity fixes 2026-12-09)

- **Quit = ugui's `maybeQuit()`.** The window's close button and Exit (Ctrl+Q, now `window.close()`) go
  through `Main.qml`'s `onClosing` -> `SumiCanvas::requestQuit` -> `ScribbleApp::hostRequestQuit` ->
  `saveForQuit()` (factored out of `maybeQuit`): a named document is saved without asking (unless
  `savePrompt`), an untitled modified one asks Save/Discard/Cancel, Cancel keeps the app open, the other
  split pane is asked too, background tabs are saved. A yes sets `hostQuitConfirmed`, so
  `Application::hostShutdown` does not run `appSuspending()` again - a Discard stays discarded instead of
  going to a recovery file. Refused while another core question waits (`coreAvailable()`), as ugui refuses
  under a modal dialog.
- **SIGTERM/SIGINT still save everything without asking** (`appSuspending()`: modified documents saved,
  an untitled one to "Untitled - recovered"). **Trap**: main.cpp's signal notifier must call
  `QCoreApplication::exit(0)`, not `quit()` - Qt 6's `quit()` closes the windows first, so `onClosing`
  put up Save/Discard/Cancel for an untitled document and the signal was ignored.
- **Discard Changes (Ctrl+W)** really discards: the core's `revert()` resets the document in place, which
  closes its tab, and then asks for the library (core fix, see editor-tabs.md). It used to open an untitled
  tab plus the theme dialog and leave the edits in the original tab, which quit then saved.
- **Whatever reaches the ugui library shows the home screen**: `execTagDocList()` (host branch) now calls
  `SumiHost::requestDialog(DIALOG_LIBRARY)` (8); `HostDialogs.qml` emits `libraryRequested` and Main sets
  `homeShown`. Covers Open / Ctrl+O (`openDocument()`: saves the current document first, as ugui), Discard
  Changes, closing the last tab and `openOrCreateDoc()`'s other callers. They were silent no-ops.
- **Recent Documents** (ugui's title button long press, `MainWindow::menuRecent_Files`): a right click or
  long press on Home (`IconButton.hasSecondary`, `TopBar.homeMenuRequested`) opens `recentMenu`, the core's
  `recentDocs` without the open document and files that are gone (`SumiHost::recentDocuments`); a pick is
  `ScribbleApp::openRecentFile` (saves the current one first) and leaves the home screen.
- **Library**: single and multi Delete use the ugui words through its translations (`Delete Document` /
  `Delete Documents`, `Delete "%s"? This cannot be undone.`) - the delete is permanent in both apps, there
  is no trash. Rename to an existing name now says `"x.svgz" already exists.` and a failed move `Unable to
  rename "x".` (core `renameLibraryDocument`, the ugui messages). Rename/delete of a document whose tab has
  unsaved edits: saved first then moved, or dropped for a delete (core `closeDocs`, editor-tabs.md).
- **Import PDF failure** is a message box ("Error importing x.pdf: ..."), as ugui's library, instead of a
  status line. A corrupt Import Document already said "Error opening document".
- **Core bug found on the way** (both apps): a dangling `else` in `sdlEventHandler` dropped every
  `scribbleSDLEvent` code after `SAFE_AREA_CHANGED` - the update check never answered, and Android's
  APP_SUSPEND save, the simulated pen button and IAP_COMPLETE were never handled.
- Verified in the agent display (scratch HOME, `savePrompt` off): Ctrl+W Discard (tab closed, home shown,
  file 19043 bytes unchanged, reopened without the stroke), Save (file grew, tab closed), Cancel (kept);
  Ctrl+O shows home; Ctrl+Q with a modified named document (saved, exited); untitled + Ctrl+Q (asked;
  Cancel kept running; Discard exited, no recovery file); SIGTERM with a modified named document (saved)
  and an untitled one (recovery file, no prompt); rename of a modified open document (saved under the new
  name, 22204 -> 23788 bytes, no old file after quit); rename to an existing name (message); delete of a
  modified open document (gone, not recreated by quit); the Recent menu (lists the other document, opens
  it); the Reset/Clear confirmations; About's version and Check for Update ("You have the latest version
  of Sumi."); the `--library=` warning; a bad PDF import. Not run: the compositor's close button itself
  (the same `onClosing` as Exit).

## Pen width previews (2026-12-11)

The preset bars, the width menu's presets and the shapes row's width button used to be the preset width
resolved against the page's line spacing (`PenToolbar::widthPreview`, capped), so a relative pen's 0.05 / 0.08
/ 0.15 of a line all came out nearly the same. Now `Tokens.penPreviewLine(width, widths)` maps the widths shown
together onto `presetLineMin`..`presetLineMax` (1.5..8 dp): the thinnest preset is 1.5, the thickest 8, the rest
by the **logarithm** of their width between them (monotonic, equal widths equal; one distinct width draws
mid-range; a pen width edited outside the preset range clamps). It uses the raw `width` values QML already has
(`pen.presets[].width`, `pen.width`), in the pen's own unit, so the picture is the same for absolute and
relative pens. The width a pen writes with is untouched (relative still follows the page's line spacing in the
core). The selection bar keeps its fixed 2/4/7 bars.

Previews no longer depend on the page, so the host's `presetPreviews`/`widthPreview` fields
(`hostPresetPreview`/`hostPenPreview`) were removed and `syncFromCore` no longer holds back `refreshPen()` while
`m_pageSettleTimer` runs (that gate existed only for the page-dependent previews, see "Pan and zoom
performance"); a page change still re-reads nothing pen-related. The settle timer itself stays for the rest of
the UI.

## Phone layout (2026-12-11)

The window counts as compact below `Tokens.compactWidthMax` (600). That number comes from measurement: the
docked library rail (288) plus one card column and the header needs about 600, the editor toolbar row with
full side toolbars needs about 600, and 600 is also M3's compact window class. `Main.qml` binds
`Tokens.windowWidth` to the window width, so tokens such as `dialogWindowMargin` (48 → 16) follow it.
**Wide layouts are pixel-identical.** This was checked base vs new at 1280x720 for home, editor, select mode and overflow;
the maximum difference was 3/255, which is noise.

- **Tool collapse** (`FloatingToolbar.qml`): every tool has a `priority` (Pan = Pen 0, Eraser 2, Select 3,
  Insert Space 4, Highlighter 5, Shape 6, Tape 7, Laser 8). `shownToolCount` comes from
  `Tokens.toolbarWidthFor(count, extra)` against `availableWidth`. It counts from **tokens, never from live
  widths**, because BarButton's press spring changes widths and the count would oscillate. The collapse is
  continuous, not tied to the breakpoint: at 760 wide, 4 tools are shown. The rest go into one overflow BarButton
  (`trailingIcon` chevron, `Tokens.overflowButtonWidth`). Its icon is the collapsed tool in hand, otherwise
  `more_horiz`. Its MenuPopup lists the collapsed tools.
- **Quick settings** (`OptionsRow.qml`, `QuickSettingsMenu.qml`): compact keeps what fits in `availableWidth`
  (the tool row's `fillWidth`) and a tune button at the row's end opens the rest (2026-12-18; it used to collapse
  straight to one swatch + tune). Every row item has a key (`swatch:i`, `add`, `preset:i`, `center`, `drawLines`,
  `tapeSolid`, `more`, `help`, `eraserSize`, `entry:<action>`, `shapeColor`, `shapeWidth`, `toolMore`) and a group
  (dividers sit between groups, shown only where both sides keep something). `collapseItems.ranked` is the order
  they stay in; `shownKeys` takes ranked keys greedily, widths from tokens (`rowWidthFor`), and stops at the
  first that does not fit. **Pen priority (user 2026-12-18)**: a colour (always, even if nothing else fits), a
  thickness, colours and thicknesses in turn up to 3 each, the other settings, then the rest of the
  thicknesses (not in the user's list; put before swatches), the rest of the swatches, Add Color. The swatch and
  preset the pen is on rank first, so a colour picked from the menu moves onto the row. Shapes: colour and width
  first; other rows: row order. Kept items stay in row order. The menu shows only `!row.shows(key)`: a colours
  segment (hidden swatches, Add Color), hidden presets, eraser sizes, hidden entries as `MenuCheckRow`s, hidden
  extras. `toggle:` entries are checkable; actions use `MenuCheckRow.selected` and close the menu. Wide rows are
  unchanged: not compact, `shownKeys` is every key.
- **Library rail** (`HomeScreen.qml`): on compact the rail reparents into a `ModalDrawer` (`T.Drawer`, scrim
  `Tokens.scrim`, `dragMargin 0`, so there is no edge swipe to open it). A `menu` button in the header opens it. A
  tap outside, a swipe or `railPicked()` (All Documents, a tag outside multi-tag mode, Settings) closes it. The
  compact header puts search under the title, and the card tokens are smaller so 360 still shows two columns.
- **Editor sidebar** (`Main.qml` `sidebarDrawer`): on phones it is a `ModalDrawer` with `Sidebar { pinnable: false }`;
  `loadSidebarState` never opens it there. The floating sidebar is disabled on compact.
- **Undo/redo** (`NavigationBar.qml`, `HistoryButton.qml`): the first segment of the bottom bar on compact,
  with a `navigationHistoryPanel` above the bar. The toolbar's history segment is hidden. The bar drops
  back/forward, Last Page, the whiteboard and (when it doesn't fit) zoom into a More segment menu. The snackbar
  rises above the bar.
- **Page actions**: on compact the right toolbar becomes one overflow button (Tag, Add Page, Insert / Paste,
  Save). Paste leaves the left toolbar.
- **Menus and dialogs**: a submenu that fits on neither side opens over its menu (`submenuOver`).
  `PaperChooser` takes `maxWidth`, which sets the columns per row, and puts labels above when narrow. Create Notebook,
  Margin, Page Setup and Theme wrap their side-by-side columns (Row → Flow) and cap form widths at the body width.
  The Settings title is padded clear of the back arrow when not split.

Testing: `AGENT_DISPLAY_NAME=phone tools/agent-display.sh size 392 844` (widths must be a multiple of 4). Set
`XWAYLAND_NO_GLAMOR=1` in the session, or Xwayland crashes. Sizes checked: 360, 392 and 432 portrait, plus
760, 1000 and 1280.

Open:
- the Pages view's select bar (about 352 wide) sits behind the scrim in the compact drawer
- the top tab strip clips with three or more tabs
- Change Margin was not opened, so its Flow is unverified
- at 360 the Theme gallery is one left-aligned column
- the history panel above the nav bar is not styled as joined to it
- there is no drawer edge swipe

## Multiple windows (`DocumentWindow.qml`, `sumicanvas.cpp`, `ios/iosplatform.mm`; core: `editortabs.cpp`)

Two notebooks side by side in two windows: desktop windows, and on the iPad iPadOS windowing / Split View /
Stage Manager. Before this the app was one process, one QQuickWindow, one `SumiCanvas`, and on iOS a
single-scene app: `Info.plist` had no `UIApplicationSceneManifest`, so iPadOS offered no New Window at all.

**Design: one core, one GL context, one window per extra document.** The main window stays the app (library,
tabs, sidebar, split view, menus). A **document window** shows one tab's document in a core area of its own:
`ScribbleApp::windowAreas[slot]` (6 slots) beside `scribbleAreas` (the split's two panes), host pane index
`2 + slot` in `render()`, `pointer()`, `activatePane()` and the rest (`Application::HOST_MAX_PANES` = 8,
`SumiHost::MAX_PANES`). A document open in two windows is **one ScribbleDoc**, as in a split: edits show in both
and it is saved once.
- **Core**: the window's document is a shown document (`shownAreas()` feeds `rebuildShownDocs()`, so it is in
  `scribbleDocs`: autosave, `appSuspending()` (the iOS background save), mode changes, `closeDocs`, `moveLibraryTo`,
  the external modification check all reach it), and `refreshUI` walks the window areas too (the common UI is
  refreshed only for the active area, which may be one). `openWindowArea(tab)` reuses `showTabInArea` (shared if
  loaded, opened where the other pane looks; read from disk if unloaded) and makes the area active.
  `closeWindowArea(slot)`: active area back to a main pane, then a **save point** unless another pane still shows
  the document (one doc, its other pane's save points cover it), then `detachDoc` - the document stays its tab.
  `saveForQuit` asks/saves every shown area's document once (it used to assume two panes). `closeTab` closes the
  windows showing that tab (saved just before). A window's document reset to untitled (Discard Changes, the
  library deleting/renaming its file) loses its tab in `syncTabs()`; the window is closed from a `postDeferred`
  (not inside `onLoadFile`, whose callers still hold the document). Window areas are never deleted until exit
  (reused per slot, like `scribbleAreas[1]`); a closed one's widget is hidden so its canvas layer frees memory.
  Each window area has a ugui widget (`MainWindow::createWindowAreaWidget`, never laid out) because
  `setActiveArea` and the labels expect one.
- **GL**: every QQuickWindow adopts **one shared QOpenGLContext** (`SumiCanvas::adoptSharedContext`,
  `QQuickGraphicsDevice::fromOpenGLContext`, before its first frame). The core's FBOs, textures and nanovg's VAO
  belong to the context they were made in, and FBOs/VAOs are never shared between contexts, so a window with its
  own context could not draw the core at all. Qt 6.12's GL QRhi with an imported context makes its own VAO per
  QRhi, tracks state per frame and never deletes the context (qrhigles2.cpp), and with the basic render loop
  windows render one after another on the GUI thread. **Trap**: the context must be made with the window's
  requested format (depth 24 / stencil 8), not the bare default format, or the QRhi teardown at quit could not
  make it current on Qt's offscreen fallback surface ("QRhiGles2: Failed to make context current").
- **Render**: each window's `beforeRenderPassRecording` calls `renderPanes(window)` with only that window's
  pane rects; `hostRender` skips empty rects, frees a closed window's pane FBO, and `prepareLayers` gets the
  frame's own views (`only`), since a view prepared by another window's frame would have its dirt consumed by a
  frame that does not show it. The sRGB switch is now set per pane (the old code looked only at `pane + 1`).
  `requestFrame` updates every window; one with nothing new just blits its retained FBOs.
- **Input and focus**: the application event filter takes every one of our windows (`m_eventWindow` /
  `inputWindow()` for `paneAt`, `popupOpen`, `describeHit`). A press (mouse, tablet, touch) in a window first
  makes its pane active (`activateWindowPane`), and keyboard focus moving does too (`activeChanged`): the toolbar,
  the shortcuts and the stroke all act on the document under the pointer. The main window gets back the split
  pane it had (`m_mainActivePane`). `activePaneOffset()` of a window pane is in its own window's coordinates.
- **UI**: `DocumentWindow.qml` = the pane, the scroller, a title chip, the floating toolbar (the app's tools; acts
  on the active pane), its own selection popup (`SelectionBar.bounds/paneHere`) and tooltip (`PlainTooltip` shows
  only for a target in its own window), the core shortcuts minus the main window's own (sidebar, preferences,
  full screen, split), Exit and Ctrl+Shift+W closing just this window. The main window hides its selection popup
  and patch panel while a window pane is active. Opening: tab menu **Open in New Window** (the active tab tapped
  again) and **Ctrl+Shift+N** (the active tab); `SumiCanvas.openDocumentWindow` -> `documentWindowRequested(slot,
  scene)` -> Main.qml creates the window (kept in `documentWindows`, else the JS GC could take a parentless
  Window). `windowTabs[slot] === -2` (the core closed the slot) closes the window. Quitting: the main window's
  close goes through `requestQuit` (which now saves every window's document) and then `closeDocumentWindows`
  closes them without asking again; SIGTERM saves through `shutdownCore` as before.
- **iOS** (Qt 6.12, qtbase `src/plugins/platforms/ios`, read at v6.12.0): Qt's app delegate sets its own scene
  delegate on every session, and each scene gets a QUIWindow + QIOSViewController - so scenes work - **but a
  top-level QWindow's view is always put into `rootViewForScreen()`, the first connected scene on its UIScreen**
  (qiosglobal.mm, qioswindow.mm `setParent`), and every new scene's view controller pulls all top-level windows on
  the screen into that one again (qiosviewcontroller.mm `viewDidLoad`). There is no QWindow-to-scene API. On an
  iPad all scenes share one screen, so without help every window lands in one scene. `iosplatform.mm` therefore
  records which scene each window belongs to and moves its QUIView into that scene's root view
  (QIOSDesktopManagerView: lays a maximized window out to its scene and unhides the scene's UIWindow on
  `didAddSubview`), and puts every window back after each scene connection. `Info.plist` gets
  `UIApplicationSceneManifest` / `UIApplicationSupportsMultipleScenes` (no configurations: Qt sets the delegate)
  and `NSUserActivityTypes` `de.gipflig.sumi.document`. Flow: Open in New Window -> `iosRequestDocumentScene(path)`
  (`activateSceneSessionForRequest`, iOS 17+) with the path queued; any scene connecting without a window of ours
  (that request, iPadOS's own New Window, a window restored at launch) -> `SumiCanvas::openSceneWindow`: the queued
  path, else the path kept in the scene session's `userInfo`, else the active tab; no tab at all -> the scene is
  dismissed again. The scene going (closed in the app switcher, or released by the system - its session keeps
  the document for a reconnection) closes its window (saved); a window closing itself (its tab closed) dismisses
  its scene. The **main window's** scene going calls nothing: the main window waits out of any scene and comes
  back in its own scene reconnecting or the next new one, before any document window.

**Verified** (Linux, agent display, `QT_QPA_PLATFORM=xcb`): the shared context renders the main window and a
document window; Ctrl+Shift+N and the tab menu's Open in New Window open one; a stroke in the window shows in the
main window's pane of the same document (one ScribbleDoc) with Undo enabled there; closing the window while the
main window shows the same document does not save (the doc stays modified in the main pane); closing it while it
alone shows the document saves the file (mtime and size changed); Ctrl+Q in the main window with a modified
document window open saves once and exits with no GL warnings; SIGTERM with one open saves; the ugui in-app
`--test` run gives exactly the known baseline (see tests.md). Agent display traps: cage maximizes every window, so
only the newest is visible and clickable (`xdotool windowfocus <id>` on the session's own `x-display` moves the
keyboard between them; a dialog-typed window floats but takes the pointer grab), and `agent-display.sh stop`
kills cage first, so the app dies on the X connection without its SIGTERM save - send SIGTERM to `app.pid` first.
**Not verified here**: closing a tab whose document a window shows, Discard Changes in a window (both close it;
the confirmation box shows in the main window), anything iOS - the scene shim is not compiled here; check on the
iPad: New Window from the app switcher / Exposé "+", Open in New Window, two windows in Split View and Stage
Manager, the Pencil in each, closing either scene, the main scene closed while a document window stays, scenes
restored at launch, the background save with two scenes.
**Gaps**: a document window shows one tab and has no tab bar, library, sidebar, navigation bar or patch panel;
message boxes, pickers and the share sheet always open in the main window (iOS: over the first scene's view
controller); the toolbar's state is the app's (as with a split); a document window cannot show an untitled
document; up to 6 windows.

## Not done / limits

- Pen pressure is wired (`QTabletEvent` → `SOURCE_PEN` with pressure) but **untested**: the agent
  display has no tablet (the pen path itself was exercised with a stylus-type touch point). Touch is
  forwarded and checked with synthetic touch only - see "Touch".
- Quitting: see "Quit, Discard Changes, library, recent" (close button and Exit ask as ugui does; a
  signal saves everything without asking).
- Pan and zoom cost the same as in the ugui app (see "Pan and zoom performance"); a pinch still redraws the whole
  view each step, as ugui does. Kinetic scrolling still steps at `timerPeriod` (33 ms, 30 Hz) in both apps.
- Every pane's `screenOrigin` is 0 (positions are pane-local); modifiers from `SDL_GetModState()` are 0.
- Icons read from the source tree on desktop (from the bundle on iOS - see "iOS build"); no Android build.
- Not in the Qt UI yet (snackbar instead): every ugui dialog except Settings, Create Notebook, the crop
  dialog, the message boxes, Page Setup (and layout editing), Change Margin, the theme picker, Create Link,
  the file pickers, the import busy box, the insert-page prompt, Scan Document and the camera, the
  whiteboard dialogs and Convert to Subpage's chooser.
- **First start shows no help document** (`#if !SUMI_QT_HOST` around `openHelp()` in the constructor): the
  home screen covers the active document, so the ugui first run's Intro.svg opened invisibly. It lives in the
  shared `/tmp/.styluslabs/`, which any other instance clears as it starts; the window activation's
  `checkExtModified()` then found it deleted and reset it to untitled (`doNewDocument` ->
  `askThemeForNewDoc`): the theme dialog over the home screen, and once a theme was applied the first New
  Notebook asked to save that invisible document (audit 2026-12-09, reproduced and caught with a backtrace in
  `requestDialog`). Help stays in Settings > About.
- **Page tags' This Page waits for Done in ugui too** (`tagmenu.cpp` `State::done`; page-tags.md): the audit's
  "applies only on Done" is the ugui behaviour, left as is. Whole Notebook applies each tick at once in both.
  The canvas background and paper are still the core's.
- New (Ctrl+N) skips the core's theme question for a new document, so it posts a "not in the Qt UI" notice
  while the untitled tab opens.

## Migration path, if Qt is chosen

1. Put `SvgGui::headless` in the ugui fork; make `QT_HOST` a real build (release, LTO; MuPDF is in).
2. Grow `qthost_api.h` one feature at a time; replace each skipped dialog with QML as the log shows.
3. Move core state the UI needs (pen list, page count, document list) behind the API, not into QML.
4. Android/iOS: Qt for Android/iOS with the same RHI path, then the pen/touch mapping per platform.
5. Drop ugui from the core library only at parity; until then both frontends link the same core.

### Tree folds (tags, outline)

A fold animates: the list's model stays the unfiltered array (`home.tags`, `canvas.outline`) and each row
reads `folded` from a map (`foldedTags`, `foldedEntries`), shrinking its height and opacity to 0 on a
critically damped spatial spring (`Tokens.foldDamping`), while the chevron turns 180 on the same spring. A
filtered model reset the ListView on every fold and so could not animate. `MotionSpring.snapTo` assigns
`target` and breaks a bound target; a row starts settled with `value = target` instead.

## Shape bar (`ShapeBar.qml`)

The bar is shown while a polyline or curve is being placed, and also for any later shape whose `ShapeDef`
gesture is `SHAPEGESTURE_MULTIPOINT`. It is docked at the bottom. The core side, and why Fit and Closed
apply to one shape only, are in [shapes.md](shapes.md#shape-bar-qt-ui-2026-12-11).

```
 [x]   [<- ->][pentagon rounded][Fit ---o---]   [check]          wide: one row
       [Fit -----o-----]                                         phone: Fit stacked on the options
 [x]   [<- ->][pentagon]   [check]
```

- **Built like the floating action bar** (ui-floating-bar.md). It uses Hiki's connected surfaces in the Qt form
  (`ToolbarSegment` + `BarButton`): the option segments are joined `segmentGap` (2) apart with inner corners.
  Cancel (left) and Done (right) are each a one-button `ToolbarSegment`, which makes a 48 circle, and sit
  `shapeBarDetachedGap` (8) away from the options. Done is filled `selectedContainer` with an `iconOnSelected`
  check, as the primary action. Cancel is a plain toolbar. The Fit slider is `ToolbarSlider` at the crop
  dialog's radius width (`shapeBarFitSliderWidth` 120), with a "Fit" label. The Closed toggle is the Material
  symbol `pentagon`, added to `symbols.json` `extra`. The other icons are the options row's.
- **State on its own signal.** `SumiCanvas.shapeProgress` (a QVariantMap of `ShapeProgressState`) is compared in
  `refreshShapeProgress()` after every `syncFromCore()` and announced by `shapeProgressChanged`. It is not
  part of `uiStateHash`. The map has no point positions and the tightness is rounded to hundredths, so
  dragging the last point emits nothing. Measured with `SUMI_FRAME_STATS=2`: a 6-step drag of a new point
  gave one `QTSIG shapeProgress` (from the press that added the point) and no `uiChanged`.
- **Actions.** `setShapeHead(start, on)`, `setShapeRounded`, `setShapeClosed` and `setShapeTightness` call
  `SumiHost::setShapeProgress*`. `finishShape()` and `cancelShape()` call `finishShapeProgress` and
  `cancelShapeProgress`. Each one then runs `syncFromCore()` and requests a frame.
- **Widths come from tokens** (`Tokens.toolbarWidthFor`), not from live widths, because a pressed button's
  spring changes those. When one row would be wider than `availableWidth` (the canvas less `toolbarEdge` on
  both sides), the curve's Fit segment stacks on top of the options, as wide as they are (`joinBottom` over
  `joinTop`). This is the vertical segmentation that the quick settings use. `fitSegment` is a child of the
  bar, not of the row, and `fitSpacer` keeps its place in the row, so nothing is reparented.
- **Placement** (`Main.qml`): the bar is centred over the canvas, `toolbarEdge` from the bottom. Where it would
  meet the navigation bar it is lifted `shapeBarAboveNavigation` (8) above it, and above the History panel
  on a phone. On a phone the navigation bar is centred too, so the bar is always lifted there. The snackbar
  rises above the shape bar. The bar is hidden while the home screen shows.
- Verified in the agent display at 1280x720 and 392x844:
  - placing points shows the bar
  - heads, Rounded and Closed change the shape live, and the options row follows
  - an options row toggle no longer discards the shape
  - Fit 0.35 -> 1 passes through the points
  - Done commits one undo step and leaves the shape selected
  - Cancel leaves the history as it was
  - a tool switch commits the shape and hides the bar, and Undo is enabled
  - on the phone layout the curve's Fit stacks
  Not verified: touch and pen (mouse only), the light theme, split view (the bar follows the active pane's
  shape only; a shape left in progress in the other pane shows no bar until that pane is active again).

## Haptic feedback (`haptics.h/.cpp`, config `haptics`)

One **light tick** on a device with a vibration motor (iPhone, Android phone; an iPad has none, so it does nothing
there), never on a normal tap. `Haptics` (QML singleton + `Haptics::fire()` for C++) is the one entry: it checks the
setting, logs, then calls the platform. iOS: `iosHapticTick()` in `ios/iosplatform.mm`
(`UIImpactFeedbackGenerator`, light; not compiled here, kept to four lines). Android: stub with a TODO in
`haptics.cpp` (no Android Qt build yet; `performHapticFeedback(CLOCK_TICK)` via `QJniObject` when there is one).
Desktop: no-op.

Triggers (each once per transition into the state, never per frame):
- **Fit**: `SumiCanvas::syncFromCore` ticks when the core's `fitHint()` goes false -> true (a pinch came within
  reach of fit width).
- **Shape snap / 45 degree snap**: the core calls `SumiHost::hapticTick()` (`qthost_core.h`), which counts; the
  host reads `SumiHost::hapticTicks()` in `syncFromCore` and fires once per increase. Core sites in
  `scribblearea.cpp` (`HAPTIC_TICK()`, a no-op outside `SUMI_QT_HOST`): the hold-to-snap shape landing
  (`snapActive` set), and `snapShapeAngleAt` when the dragged point moves from unsnapped to snapped (flag
  `angleSnapHeld`, reset at pen down; set by the shape snap so it does not tick twice).
- **Long press opening a menu**: `Haptics.tick` in the `onPressAndHold` of `BarButton` / `IconButton` (only the
  secondary-menu branch, not press-tracking buttons), `DocumentCard`, `PageThumbnail`, `PaperTile`, `SidebarRow`.
- **End of the history**: `HistoryPanel.applySteps` ticks when a step is refused (`rejected`), once per end until a
  step lands again (`endTicked`, reset in `begin`); the edge repeat timer does not re-tick.

Setting: Settings > Interface > Device > **Haptic feedback** (`haptics` in `SettingsCatalog.js`, host switch like
Input diagnostics: `SumiCanvas.haptics`, config int `haptics`, default on, read at `onReadyChanged` in `Main.qml`).

Verifying without a device: `SUMI_HAPTICS_LOG=1` (or Input diagnostics) logs `haptic: <fit|snap|long press|history end>`
for every tick that would fire. Agent display (scratch HOME): a long press on a document card logged one
`long press`; a straight line drawn and held logged one `snap`. **Not verified live**: the History ruler end and the
pinch-to-Fit tick (the scripted drag on Undo did not open the panel here; the pinch needs two touches) - the logic is
a plain edge detector, check with the log on a device.
