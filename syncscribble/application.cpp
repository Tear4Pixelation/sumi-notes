#include "application.h"
#include "usvg/svgpainter.h"
#include "usvg/svgwriter.h"
#include "usvg/svgparser.h"
#include "ugui/svggui.h"
#include "scribbleapp.h"
#include "scribbleview.h"
#include "scribblearea.h"
#include "scribbledoc.h"
#if SUMI_QT_HOST
#include "qthost/qthost_api.h"
#include "mainwindow.h"
#include "scribblewidget.h"
#endif
#include "canvaslayer.h"
#include "scribbleconfig.h"
#include "sumiwindowicon.h"

#if PLATFORM_WIN
#include "windows/winhelper.h"
#include "SDL_syswm.h"
#elif PLATFORM_LINUX
#include "linux/linuxtablet.h"
#include "linux/sdl3input.h"
#elif PLATFORM_OSX
#include "macos/macoshelper.h"
#elif PLATFORM_EMSCRIPTEN
#include "wasm/wasmhelper.h"
#endif

// note that bug w/ iOS split view was fixed after SDL 2.0.10 (https://hg.libsdl.org/SDL/rev/806598d72494)
//  so we need to use a later rev until 2.0.12 comes out
#if PLATFORM_IOS
#include <OpenGLES/ES3/gl.h>
#include <OpenGLES/ES3/glext.h>
#elif PLATFORM_ANDROID
// to test Thinkpad Android tablet (API level 15), change to GLES2 and comment out nanovg_gl stuff
#include <GLES3/gl31.h>
#include <GLES3/gl3ext.h>
#elif PLATFORM_OSX
#include <OpenGL/gl3.h>
#include <OpenGL/gl3ext.h>
#elif PLATFORM_EMSCRIPTEN
#include <GLES3/gl3.h>
#include <GLES3/gl2ext.h>
#define GL_FRAMEBUFFER_SRGB GL_FRAMEBUFFER_SRGB_EXT
#else
// GLAD generated files are in nanovg-2 repo; link to generate is:
// https://glad.dav1d.de/#profile=core&language=c&specification=gl&loader=on&api=gl%3D3.3&extensions=GL_ARB_shader_image_load_store&extensions=GL_EXT_shader_framebuffer_fetch
#include "glad.h"
//#define GLEW_STATIC
//#include <GL/glew.h>
#endif

// SW renderer used on Mac since GL extensions not avail; GL blitter used because SDL surface doesn't support
//  high-DPI scaling on OSX (it just uses the window size)
// SW renderer used on Android if GLES 3.1 not available; GL blitter due to problems on old Samsung tablets
//  with both SDL SW renderer (uses GLES too) and ANativeWindow_unlockAndPost
// SW renderer only used on iOS when forced in config file; SDL surface doesn't support high-DPI on iOS
#define USE_GL_BLITTER (PLATFORM_OSX || PLATFORM_ANDROID || PLATFORM_IOS)  // || PLATFORM_EMSCRIPTEN)

// possible regression on iOS 18.4, so safer to stick w/ framebuffer fetch for now
#define USE_NANOVG_VTEX (!PLATFORM_IOS)
// note these are not marked as build dependencies (in application.d) since nanovg-2 is `isystem`
// Only basic GLES3, at best, so use SW renderer
#if PLATFORM_EMSCRIPTEN
#define NANOVG_GLU_IMPLEMENTATION  // no nanovg_gl - utils only
#elif PLATFORM_MOBILE
#define NANOVG_GLES3_IMPLEMENTATION
#else
#define NANOVG_GL3_IMPLEMENTATION
#endif
#define NVG_LOG PLATFORM_LOG
#if USE_NANOVG_VTEX
#include "nanovg_vtex.h"
#else
#include "nanovg_gl.h"
#endif
#include "nanovg_gl_utils.h"

#define NANOVG_SW_IMPLEMENTATION
#define NVGSW_QUIET_FRAME
#include "nanovg_sw.h"

#if PLATFORM_ANDROID || PLATFORM_EMSCRIPTEN
#define NVGSWU_GLES2
#elif PLATFORM_IOS
#define NVGSWU_GLES3
#else
#define NVGSWU_GL3
#endif
#include "nanovg_sw_utils.h"

#define FONTSTASH_IMPLEMENTATION
#include "fontstash.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

//#define MINIZ_GZ_TEST
#define MINIZ_GZ_IMPLEMENTATION
#include "ulib/miniz_gzip.h"

#define PLATFORMUTIL_IMPLEMENTATION
#include "ulib/platformutil.h"

#define STRINGUTIL_IMPLEMENTATION
#include "ulib/stringutil.h"

#define FILEUTIL_IMPLEMENTATION
#include "ulib/fileutil.h"

#define UNET_IMPLEMENTATION
#include "ulib/unet.h"

// tracing
#define UTRACE_ENABLE
#define UTRACE_IMPLEMENTATION
#include "ulib/utrace.h"

#define SVGGUI_UTIL_IMPLEMENTATION
#include "ugui/svggui_util.h"  // sdlEventLog for debugging

#include <chrono>

// SUMI_FRAME_STATS=1: time every frame the core draws (ugui: layoutAndDrawGL up to the swap; Qt host:
//  hostRender), glFinish() included so the GPU's share counts, and log a summary each second: frames, mean,
//  max, and how many pixels were drawn.  =2 also logs every frame.  For comparing pan and zoom between the
//  two apps (docs/agent/performance.md, "Qt host")
namespace {
struct FrameStats
{
  using Clock = std::chrono::steady_clock;
  int level = -1;
  Clock::time_point frameStart, windowStart;
  int frames = 0;
  double totalMs = 0, maxMs = 0, pixels = 0;

  bool enabled()
  {
    if(level < 0)
      level = getenv("SUMI_FRAME_STATS") ? atoi(getenv("SUMI_FRAME_STATS")) : 0;
    return level > 0;
  }
  void begin() { if(enabled()) frameStart = Clock::now(); }
  void end(double drawnPixels, const char* note = "")
  {
    if(!enabled())
      return;
    glFinish();
    Clock::time_point now = Clock::now();
    double frameMs = std::chrono::duration<double, std::milli>(now - frameStart).count();
    if(level > 1)
      PLATFORM_LOG("FRAME %.2f ms, %.0f px %s\n", frameMs, drawnPixels, note);
    if(frames == 0)
      windowStart = frameStart;
    ++frames;
    totalMs += frameMs;
    maxMs = std::max(maxMs, frameMs);
    pixels += drawnPixels;
    double windowMs = std::chrono::duration<double, std::milli>(now - windowStart).count();
    if(windowMs >= 1000) {
      PLATFORM_LOG("FRAMESTATS %d frames in %.0f ms: mean %.2f ms, max %.2f ms, %.0f px/frame\n",
          frames, windowMs, totalMs/frames, maxMs, pixels/frames);
      frames = 0;
      totalMs = maxMs = pixels = 0;
    }
  }
};
FrameStats frameStats;
}  // namespace


SvgGui* Application::gui = NULL;

bool Application::runApplication = true;
bool Application::glRender = false;
bool Application::isSuspended = false;
// Without this the desktop shows whatever icon it has cached for the window's class (an old Write one) until
//  Sumi.desktop is matched; the Sumi logo is embedded so the very first frame already carries it
static void setSumiWindowIcon(SDL_Window* window)
{
#if PLATFORM_LINUX || PLATFORM_WIN
  if(!window)
    return;
  const int iconSize = 64;
  SDL_Surface* icon = SDL_CreateRGBSurfaceWithFormatFrom(const_cast<unsigned char*>(sumiWindowIconPixels),
      iconSize, iconSize, 32, iconSize*4, SDL_PIXELFORMAT_RGBA32);
  if(icon) {
    SDL_SetWindowIcon(window, icon);
    SDL_FreeSurface(icon);
  }
#endif
}

SDL_Window* Application::sdlWindow = NULL;
Painter* Application::painter = NULL;
std::string Application::appDir;

static int nvglFBFlags = 0;
static NVGLUframebuffer* nvglFB = NULL;
static void* swFB = NULL;
#if USE_GL_BLITTER
static NVGSWUblitter* swBlitter = NULL;
#endif

// thread pool for nanovgXC SW renderer
static ThreadPool* swThreadPool = NULL;
static std::vector< std::future<void> > swFutures;

static void poolSubmit(void (*fn)(void*), void* arg)
{
  swFutures.push_back(swThreadPool->enqueue(fn, arg));
}

static void poolWait()
{
  for(auto& future : swFutures)
    future.wait();
  swFutures.clear();
}

// the screen's SW framebuffer, recorded so a CanvasLayer render can switch to its own buffer and back
static void* swScreenPixels = NULL;
static int swScreenW = 0, swScreenH = 0, swScreenRShift = 0, swScreenGShift = 8, swScreenBShift = 16;

static void setScreenSWFramebuffer(void* pixels, int w, int h, int rshift, int gshift, int bshift)
{
  swScreenPixels = pixels;  swScreenW = w;  swScreenH = h;
  swScreenRShift = rshift;  swScreenGShift = gshift;  swScreenBShift = bshift;
  nvgswSetFramebuffer(Application::painter->vg, pixels, w, h, rshift, gshift, bshift, 24);
}

// CanvasLayer (canvaslayer.h)

CanvasLayer::~CanvasLayer()
{
  release();
}

void CanvasLayer::release()
{
  // GL objects belong to the context: once the painter is gone (app exit) they are left to the context
  bool alive = vg && Application::painter && Application::painter->vg == vg;
#ifndef NO_PAINTER_GL
  for(void*& f : fb) {
    if(f && alive)
      nvgluDeleteFramebuffer((NVGLUframebuffer*)f);
    f = NULL;
  }
#endif
  if(image >= 0 && alive)
    nvgDeleteImage(vg, image);
  image = -1;
  free(pixels);
  pixels = NULL;
  width = height = 0;
  cur = 0;
}

bool CanvasLayer::resize(int w, int h)
{
  Painter* p = Application::painter;
  if(!p || w <= 0 || h <= 0) {
    release();
    return true;
  }
  int fmt = Application::glRender ? nvglFBFlags :
      (swScreenRShift | swScreenGShift << 8 | swScreenBShift << 16) + (1 << 30);
  if(w == width && h == height && fmt == format && vg == p->vg)
    return false;
  release();
  vg = p->vg;
  format = fmt;
  bool ok = false;
  if(Application::glRender) {
#ifndef NO_PAINTER_GL
    // NEAREST: the layer is only ever drawn 1:1 at whole device pixels; same (sRGB) format as nvglFB
    fb[0] = nvgluCreateFramebuffer(vg, w, h, nvglFBFlags | NVG_IMAGE_NEAREST);
    // a transparent layer is never shifted, so needs no second texture
    fb[1] = transparent ? NULL : nvgluCreateFramebuffer(vg, w, h, nvglFBFlags | NVG_IMAGE_NEAREST);
    ok = fb[0] && (fb[1] || transparent);
#endif
  }
  else {
    pixels = (unsigned char*)malloc(size_t(w)*h*4);
    // NOCOPY: nanovg_sw reads the buffer as it is when the frame renders, in the framebuffer's byte order
    if(pixels)
      image = nvgCreateImageRGBA(vg, w, h, NVG_IMAGE_NOCOPY | NVG_IMAGE_NEAREST | NVG_IMAGE_PREMULTIPLIED, pixels);
    ok = image > 0;
  }
  if(!ok) {
    release();
    return true;
  }
  width = w;
  height = h;
  return true;
}

void CanvasLayer::shift(int dx, int dy)
{
  int w = width, h = height;
  if(!isValid() || transparent || (dx == 0 && dy == 0) || std::abs(dx) >= w || std::abs(dy) >= h)
    return;
  // source rect of what survives, in top-down rows
  int x0 = std::max(0, -dx), x1 = std::min(w, w - dx);
  int y0 = std::max(0, -dy), y1 = std::min(h, h - dy);
  if(Application::glRender) {
#ifndef NO_PAINTER_GL
    NVGLUframebuffer* src = (NVGLUframebuffer*)fb[cur];
    NVGLUframebuffer* dst = (NVGLUframebuffer*)fb[1 - cur];
    GLint prevRead = 0, prevDraw = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevRead);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevDraw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, src->fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst->fbo);
    nvgluSetScissor(0, 0, 0, 0);
    // a raw copy: with sRGB conversion on, the blit could decode and re-encode
    if(nvglFBFlags & NVG_IMAGE_SRGB)
      nvgluSetFramebufferSRGB(0);
    // GL rows are bottom-up: top-down row y is GL row h-1-y, so moving content down (dy > 0) is -dy in GL
    glBlitFramebuffer(x0, h - y1, x1, h - y0, x0 + dx, h - y1 - dy, x1 + dx, h - y0 - dy,
        GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if(nvglFBFlags & NVG_IMAGE_SRGB)
      nvgluSetFramebufferSRGB(1);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, prevRead);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prevDraw);
    cur = 1 - cur;
#endif
  }
  else {
    // in place: rows in the order that never overwrites a row still to be read; memmove within a row
    size_t stride = size_t(w)*4, nbytes = size_t(x1 - x0)*4;
    if(dy > 0) {
      for(int y = y1 - 1; y >= y0; --y)
        memmove(pixels + (y + dy)*stride + (x0 + dx)*4, pixels + y*stride + x0*4, nbytes);
    }
    else {
      for(int y = y0; y < y1; ++y)
        memmove(pixels + (y + dy)*stride + (x0 + dx)*4, pixels + y*stride + x0*4, nbytes);
    }
  }
}

void CanvasLayer::render(Painter* p, const std::vector<Rect>& rects, const std::function<void(Painter*, const Rect&)>& draw)
{
  if(!isValid() || rects.empty())
    return;
  Rect savedDeviceRect = p->deviceRect;
  p->deviceRect = Rect::wh(width, height);
  Rect bbox;
  for(const Rect& r : rects)
    bbox.rectUnion(r);
  bbox.rectIntersect(Rect::wh(width, height));
  if(!Application::glRender) {
    if(transparent && bbox.isValid()) {
      int x0 = int(bbox.left), x1 = int(bbox.right), y0 = int(bbox.top), y1 = int(bbox.bottom);
      for(int y = y0; y < y1; ++y)
        memset(pixels + (size_t(y)*width + x0)*4, 0, size_t(x1 - x0)*4);
    }
    nvgswSetFramebuffer(vg, pixels, width, height, swScreenRShift, swScreenGShift, swScreenBShift, 24);
  }
  p->beginFrame();
  for(const Rect& r : rects) {
    p->save();
    p->setClipRect(r);
    draw(p, r);
    p->restore();
  }
  if(Application::glRender) {
#ifndef NO_PAINTER_GL
    int prev = nvgluBindFramebuffer((NVGLUframebuffer*)fb[cur]);
    // GL scissor limits fill to the union; the painter clip above is exact per rect
    nvgluSetScissor(int(bbox.left), height - int(bbox.bottom), int(bbox.width()), int(bbox.height()));
    if(transparent)
      nvgluClear(nvgRGBA(0, 0, 0, 0));  // within the scissor
    p->endFrame();
    nvgluSetScissor(0, 0, 0, 0);
    nvgluBindFBO(prev);
#endif
  }
  else {
    p->endFrame();
    if(transparent && bbox.isValid())
      unpremultiplySW(bbox, p->sRGB());
    if(swScreenPixels)
      nvgswSetFramebuffer(vg, swScreenPixels, swScreenW, swScreenH, swScreenRShift, swScreenGShift, swScreenBShift, 24);
  }
  p->deviceRect = savedDeviceRect;
}

// nanovg_sw blends as if the destination were premultiplied, so drawing over transparent pixels leaves
//  premultiplied color - but it reads every image, NOCOPY ones as they are, as straight alpha.  Composited
//  as is, antialiased edges would be multiplied by their alpha twice (thin, dark edges; worst for light ink
//  on dark paper).  So the partly covered pixels are divided by their alpha, in the space nanovg_sw blended
//  in: linear for an sRGB painter (its gamma, 2.31), the stored values otherwise.
void CanvasLayer::unpremultiplySW(const Rect& r, bool linear)
{
  static constexpr float SW_GAMMA = 2.31f;  // nanovg_sw.h sRGBgamma
  static float toLinear[256];
  static bool inited = false;
  if(!inited) {
    for(int ii = 0; ii < 256; ++ii)
      toLinear[ii] = std::pow(ii/255.0f, SW_GAMMA);
    inited = true;
  }
  int x0 = int(r.left), x1 = int(r.right), y0 = int(r.top), y1 = int(r.bottom);
  for(int y = y0; y < y1; ++y) {
    unsigned char* px = pixels + (size_t(y)*width + x0)*4;
    for(int x = x0; x < x1; ++x, px += 4) {
      int alpha = px[3];  // alpha shift 24 (nvgswSetFramebuffer above)
      if(alpha == 0 || alpha == 255)
        continue;
      for(int c = 0; c < 3; ++c) {
        int straight = linear ?
            int(0.5f + 255*std::pow(std::min(1.0f, toLinear[px[c]]*255/alpha), 1/SW_GAMMA)) : (px[c]*255 + alpha/2)/alpha;
        px[c] = (unsigned char)std::min(255, straight);
      }
    }
  }
}

bool Application::readFramebuffer(std::vector<unsigned char>& out, int& w, int& h)
{
  w = int(painter->deviceRect.width());
  h = int(painter->deviceRect.height());
  if(w <= 0 || h <= 0)
    return false;
  out.resize(size_t(w)*h*4);
  if(glRender) {
#ifndef NO_PAINTER_GL
    if(!nvglFB)
      return false;
    int prev = nvgluBindFramebuffer(nvglFB);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, out.data());
    nvgluBindFBO(prev);
    std::vector<unsigned char> row(size_t(w)*4);
    for(int y = 0; y < h/2; ++y) {
      unsigned char* a = &out[size_t(y)*w*4];
      unsigned char* b = &out[size_t(h - 1 - y)*w*4];
      memcpy(row.data(), a, row.size());  memcpy(a, b, row.size());  memcpy(b, row.data(), row.size());
    }
    return true;
#endif
    return false;
  }
  if(!swScreenPixels || swScreenW != w || swScreenH != h)
    return false;
  memcpy(out.data(), swScreenPixels, out.size());
  return true;
}

void CanvasLayer::composite(Painter* p, int x, int y)
{
  if(!isValid())
    return;
  int img = image;
#ifndef NO_PAINTER_GL
  if(Application::glRender)
    img = nvgluGetImageHandle((NVGLUframebuffer*)fb[cur]);
#endif
  NVGcontext* ctx = p->vg;
  nvgSave(ctx);
  nvgResetTransform(ctx);
  nvgShapeAntiAlias(ctx, 0);
  nvgGlobalAlpha(ctx, 1);
  nvgBeginPath(ctx);
  nvgRect(ctx, x, y, width, height);
  nvgFillPaint(ctx, nvgImagePattern(ctx, x, y, width, height, 0, img, 1.0f));
  nvgFill(ctx);
  nvgRestore(ctx);
}

// nanovg_gl (the iOS renderer, framebuffer fetch) fills a path in two passes: each segment adds its signed
//  area to a winding buffer over a quad from the segment up to the path's top (pathYMin), 0.55 px wider than
//  the segment all round; then one quad over the fill's bounds reads the winding into coverage and resets it
//  to 0.  nanovg clips those bounds to the scissor, the winding quads it does not clip, so whatever a path
//  adds outside its clip (a ruling line running from the page top down through a small dirty rect, a page
//  scrolled under the top bar) stays in the buffer and corrupts the next fill drawn there - a thin column of
//  missing or doubled pixels in the top bar, a tab or a floating toolbar, frames later.  The image atomic
//  method (desktop GL without vtex) indexes its buffer by the bounds, so there the excess lands in another
//  call's slots.  The fix: fill bounds that cover every winding quad - the segments' own extent, padded past
//  the 0.55 px - so the read pass resets every pixel the winding pass touched.  Colour is unchanged: the
//  read pass multiplies by the scissor mask, 0 outside the clip, and by coverage, 0 outside the path, and the
//  GL scissor (the frame's dirty rect) still bounds the work.
void Application::windingFillBounds(const NVGpath* paths, int npaths, const float* clipped, float* out)
{
  float xmin = 1e30f, ymin = 1e30f, xmax = -1e30f, ymax = -1e30f;
  for(int i = 0; i < npaths; ++i) {
    const NVGpath& path = paths[i];
    if(path.nfill <= 0)
      continue;
    ymin = std::min(ymin, path.bounds[1]);  // the shader's pathYMin: the top of every winding quad
    // both ends of each segment: stroke outline segments are not emitted end to end
    for(int j = 0; j < path.nfill; ++j) {
      const NVGvertex& seg = path.fill[j];
      xmin = std::min(xmin, std::min(seg.x0, seg.x1));
      xmax = std::max(xmax, std::max(seg.x0, seg.x1));
      ymin = std::min(ymin, std::min(seg.y0, seg.y1));
      ymax = std::max(ymax, std::max(seg.y0, seg.y1));
    }
  }
  if(xmin > xmax) {  // nothing to accumulate
    std::copy(clipped, clipped + 4, out);
    return;
  }
  // the fill quad is bounds +/- 0.5, a winding quad its segment's extent +/- 0.55
  const float pad = 0.1f;
  out[0] = xmin - pad;
  out[1] = ymin - pad;
  out[2] = xmax + pad;
  out[3] = ymax + pad;
}

#if !USE_NANOVG_VTEX && !defined(NO_PAINTER_GL)
static void (*nvglRenderFillClipped)(void* uptr, NVGpaint* paint, NVGcompositeOperationState op,
    NVGscissor* scissor, int flags, const float* bounds, const NVGpath* paths, int npaths) = NULL;

static void nvglRenderFillWinding(void* uptr, NVGpaint* paint, NVGcompositeOperationState op,
    NVGscissor* scissor, int flags, const float* bounds, const NVGpath* paths, int npaths)
{
  float fillBounds[4];
  Application::windingFillBounds(paths, npaths, bounds, fillBounds);
  nvglRenderFillClipped(uptr, paint, op, scissor, flags, fillBounds, paths, npaths);
}
#endif

static int sdlEventFilter(void* app, SDL_Event* event)
{
#if PLATFORM_LINUX
  if(event->type == SDL_SYSWMEVENT) {
    linuxProcessXEvent(event);
    return 0;  // no further processing
  }
  return 1;
#elif PLATFORM_MOBILE || PLATFORM_WIN  // we translate WM_QUERYENDSESSION to SDL_APP_WILLENTERBACKGROUND
  return static_cast<ScribbleApp*>(app)->sdlEventFilter(event);
#else
  return 1;
#endif
}

#if PLATFORM_EMSCRIPTEN
#include "emscripten.h"

static void wasmMainLoop()
{
  // SvgGui's timer thread does not exist without pthreads, so nothing would ever fire - long press, hold
  //  to snap, history autorepeat.  Post the same event it would, at frame granularity; processTimers()
  //  moves nextTimeout on, so it is posted once per due timer, not every frame.  0 means shutting down.
  SvgGui* gui = Application::gui;
  if(gui && gui->nextTimeout > 0 && gui->nextTimeout <= mSecSinceEpoch()) {
    SDL_Event event = {};
    event.type = SvgGui::TIMER;
    event.user.timestamp = SDL_GetTicks();
    SDL_PushEvent(&event);
  }
  if(Application::processEvents())
    Application::layoutAndDraw();
  if(!Application::runApplication)
    emscripten_cancel_main_loop();
}
#endif

static const char* getLocale()
{
#if PLATFORM_IOS
  return iosGetLocale();
#else
  // Windows: GetUserDefaultLocaleName
  // Android: Locale.getDefault().getLanguage() + .getCountry() (or .toString())
  return ""; //"zh_CN";
#endif
}

// for better text editing (see mapsapp)
void PLATFORM_setImeText(const char* text, int selStart, int selEnd) {}

// Windows DPI notes: GetDpiForMonitor(MDT_RAW_DPI) returns error (not supported) in Windows 8.1 VM
// - GetDpiForMonitor(MDT_EFFECTIVE_DPI) is what SDL uses (returns 120; actual is 210 and 125% scaling)
// - GetDeviceCaps(hdc, HORZSIZE or VERTSIZE) very unreliable; suggested approach is to read EDID with SetupAPI
float Application::imageSaveScale = 1;

void Application::setupUIScale(float horzdpi)
{
  float pxRatio = 1.0f;
#if SUMI_QT_HOST
  // no SDL window: Qt reports the ratio, and the scale is iOS's (150 units per inch at 1x)
  pxRatio = hostPxRatio;
  // Images are downsampled on save to imageSaveScale px per unit (savePicScaled), for good: that is the
  //  ugui app's paintScale, from the dpi it works out below for the same screen - on desktop the screen's
  //  device pixels across over 11.2 in (2560 px: 1.53), on iOS pxRatio*150 as here.  This host's own
  //  paintScale is Qt's ratio (the canvas works in logical px), 1 on that monitor, and saving with it kept
  //  images (Noteful page backgrounds) a third coarser than ugui does.  Only the save uses this.
  float uguiDpi = horzdpi;
  if(uguiDpi <= 0) {
#if PLATFORM_DESKTOP
    if(hostScreenWidth > 0 && hostScreenHeight > 0)
      uguiDpi = std::max(hostScreenWidth, hostScreenHeight)/11.2f;
#endif
    // iOS (ugui: pxRatio*150); Android ugui asks SDL for the panel's dpi, which the host does not have
    if(uguiDpi <= 0)
      uguiDpi = pxRatio * 150;
  }
  imageSaveScale = std::max(90, int(uguiDpi + 0.5f))/150.0;
  horzdpi = horzdpi > 0 && horzdpi < 700 ? horzdpi : pxRatio * 150;
  gui->paintScale = std::max(90, int(horzdpi + 0.5f))/150.0;
  gui->inputScale = pxRatio/gui->paintScale;
  ScribbleView::unitsPerPx = 1/gui->paintScale;
  SvgLength::defaultDpi = 150;
  painter->setAtlasTextThreshold(24 * gui->paintScale);
  return;
#endif
  int winWidth, winHeight;
  SDL_GetWindowSize(sdlWindow, &winWidth, &winHeight);
  int fbWidth = winWidth, fbHeight = winHeight;
  if(glRender || USE_GL_BLITTER)
    SDL_GL_GetDrawableSize(sdlWindow, &fbWidth, &fbHeight);

#if PLATFORM_IOS
  // SDL sets UIWindow.contentScaleFactor to UIScreen.nativeScale to use actual screen res on iPhone Plus, so
  //  pxRatio (== nativeScale) can be non-integer (e.g. 2.6 for iPhone Plus)
  pxRatio = float(fbWidth)/float(winWidth);  //int(float(fbWidth)/float(winWidth) + 0.5f);
  horzdpi = horzdpi > 0 && horzdpi < 700 ? horzdpi : pxRatio * 150;
#elif PLATFORM_EMSCRIPTEN
  pxRatio = emscripten_get_device_pixel_ratio();
  horzdpi = horzdpi > 0 && horzdpi < 700 ? horzdpi : pxRatio * 150;
#else
  if(fbWidth != winWidth) {
    //  PLATFORM_LOG("Warning: unexpected system UI scaling!\n");
    pxRatio = float(fbWidth)/float(winWidth);
  }
  if(horzdpi <= 0) {
#if PLATFORM_DESKTOP
    // DPI reported by Windows is 96*<scaling factor> ... using 168 is about right for our UI
    //SDL_GetDisplayDPI(0, NULL, &horzdpi, NULL);
    //horzdpi = 168*horzdpi/96;
    //if(horzdpi <= 125) { // 72, 96, and 120 are common garbage values returned by Windows
      SDL_Rect r;
      int disp = SDL_GetWindowDisplayIndex(sdlWindow);
      SDL_GetDisplayBounds(disp < 0 ? 0 : disp, &r);
      horzdpi = pxRatio*std::max(r.h, r.w)/11.2f;  // 12.3in diag (Surface Pro) => 10.2in width; 14 in diag (X1 yoga) => 12.2in width
    //}
#else
    SDL_GetDisplayDPI(0, NULL, &horzdpi, NULL);  // just Android for now
#endif
  }
#endif
  // 150 - 160 dpi is pretty standard ref
  gui->paintScale = std::max(90, int(horzdpi + 0.5f))/150.0;
  gui->inputScale = pxRatio/gui->paintScale;
  ScribbleView::unitsPerPx = 1/gui->paintScale;
  SvgLength::defaultDpi = 150;
  imageSaveScale = gui->paintScale;

  painter->setAtlasTextThreshold(24 * gui->paintScale);  // 24px font is default for dialog titles
}


int SDL_main(int argc, char* argv[])
{
  Application::runApplication = true;
#if PLATFORM_WIN
  setDPIAware();
  winLogToConsole = attachParentConsole();  // printing to old console is slow, but Powershell is fine
#endif
  unet_init();
  //setlocale(LC_NUMERIC, "C");  -- we may need this if using sprintf for writing SVGs
  //SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Attach Debugger", "Attach debugger than click OK.", NULL);

  // these apply to software renderer only (and must preceed SDL_Init) - avoid OpenGL entirely
  SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
  SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
  SDL_Init(SDL_INIT_VIDEO);

#if PLATFORM_IOS || PLATFORM_EMSCRIPTEN
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#elif PLATFORM_ANDROID
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#else
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  // 2.1 was working w/ GLES3 shader on desktop (VM and host), but probably shouldn't count on it
  // nanovg gl3 impl. uses 3.3 core - consider trying 3.0 or 3.1 instead
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif
  //SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
  // if we're rendering everything to our own FB, we could try this:
  //SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 0);  -- replace swap buffers with glFlush()
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);  // SDL docs say this gives speed up on iOS
  SDL_GL_SetAttribute(SDL_GL_RETAINED_BACKING, 0);  // SDL docs say this gives speed up on iOS
  // SDL defaults to RGB565 on iOS - I think we want more quality (e.g. for smooth gradients)
  SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);

  const char* sdlBasePath = SDL_GetBasePath();
  Application::appDir = sdlBasePath ? sdlBasePath : "";
  SDL_free((void*)sdlBasePath);
  // event filter clears SDL event queue, so set it before showing window
  ScribbleApp* scribbleApp = new ScribbleApp(argc, argv);
  ScribbleApp::app = scribbleApp;
  SDL_SetEventFilter(sdlEventFilter, scribbleApp);  // for app lifecycle events
#if PLATFORM_LINUX
  SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");  // play nice with other apps
  // On sdl2-compat, SDL3 picks the X11 backend for us because Write links libX11 (for linuxtablet.c),
  //  so on a Wayland desktop the app runs under Xwayland - and Xwayland reports pointer positions in
  //  whole pixels.  The Wayland backend delivers 1/256 px positions, which sdl3input.cpp recovers.
  //  The X11 tablet path is dead on sdl2-compat anyway (no SDL_SYSWMEVENT), so nothing is given up.
  //  Re-initializing the video subsystem here is fine: no window exists yet.
  if(ScribbleApp::cfg->Int("linuxWayland") && sdl3InputOnCompat() && getenv("WAYLAND_DISPLAY")
      && !getenv("SDL_VIDEODRIVER") && SDL_GetCurrentVideoDriver() && strcmp(SDL_GetCurrentVideoDriver(), "wayland") != 0) {
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    SDL_SetHint(SDL_HINT_VIDEODRIVER, "wayland");
    if(SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {  // no Wayland after all: back to what worked
      SDL_SetHint(SDL_HINT_VIDEODRIVER, "");
      SDL_InitSubSystem(SDL_INIT_VIDEO);
    }
  }
#elif PLATFORM_ANDROID
  if(AndroidHelper::doAction(A_GPU_BLACKLIST))  // try to catch some bad GPUs before even trying GL
    ScribbleApp::cfg->set("glRender", 0);
#endif

  bool sRGB = ScribbleApp::cfg->Bool("sRGB");
  int nvgFlags = NVG_AUTOW_DEFAULT | (sRGB ? NVG_SRGB : 0) | NVG_NO_FONTSTASH;
  nvglFBFlags = sRGB ? NVG_IMAGE_SRGB : 0;
#if PLATFORM_MOBILE
  if(sRGB)
    SDL_GL_SetAttribute(SDL_GL_FRAMEBUFFER_SRGB_CAPABLE, 1);  // needed for sRGB on iOS and Android
#endif

  SDL_Rect dispBounds;
  auto winGeom = parseNumbersList(ScribbleApp::cfg->String("windowState", ""), 6);
  int dispIdx = winGeom.size() < 6 || winGeom[5] >= SDL_GetNumVideoDisplays() ? 0 : winGeom[5];
  SDL_GetDisplayBounds(dispIdx, &dispBounds);
  if(winGeom.size() < 5 || winGeom[0] > dispBounds.w
      || winGeom[1] > dispBounds.h || winGeom[2] > dispBounds.w || winGeom[3] > dispBounds.h)
    winGeom = { 100, 100, 800, 800, 1, 0 };
  Uint32 winMaxFlag = (winGeom[4] || PLATFORM_EMSCRIPTEN) ? SDL_WINDOW_MAXIMIZED : 0;
  winGeom[0] += dispBounds.x;
  winGeom[1] += dispBounds.y;

  SDL_Window* sdlWindow = NULL;
  SDL_GLContext sdlContext = NULL;
  NVGcontext* nvgContext = NULL;
  // mac and emscripten always use SW renderer
#if !PLATFORM_OSX && !PLATFORM_EMSCRIPTEN
  if(ScribbleApp::cfg->Int("glRender")) {
    // create window so we can create GL context
    sdlWindow = SDL_CreateWindow("Sumi", winGeom[0], winGeom[1], winGeom[2], winGeom[3],
        winMaxFlag|SDL_WINDOW_RESIZABLE|SDL_WINDOW_OPENGL|SDL_WINDOW_ALLOW_HIGHDPI);
    setSumiWindowIcon(sdlWindow);
    if(!sdlWindow)
      PLATFORM_LOG("SDL_CreateWindow (OpenGL) failed: %s\n", SDL_GetError());
    else {
      sdlContext = SDL_GL_CreateContext(sdlWindow);
      if(!sdlContext)
        PLATFORM_LOG("SDL_GL_CreateContext failed: %s\n", SDL_GetError());
      else {
        bool glLoadOK = true;
#if PLATFORM_WIN || PLATFORM_LINUX
        glLoadOK = gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress);
        if(!glLoadOK)
          PLATFORM_LOG("gladLoadGLLoader failed\n");
        // don't need any extensions for vtex renderer
        //if(!GLAD_GL_EXT_shader_framebuffer_fetch && !GLAD_GL_ARB_shader_image_load_store
        //     && ScribbleApp::cfg->Int("glRender") < 2) {  // set glRender > 1 to force
        //  PLATFORM_LOG("GL extensions not found\n");
        //  glLoadOK = false;
        //}
#elif PLATFORM_ANDROID
        // blacklist PowerVR GPUs (libGLESv2_mtk.so crashes); glGetString doesn't work until context is created
        const char* glRenderer = (const char*)glGetString(GL_RENDERER);
        glLoadOK = ScribbleApp::cfg->Int("glRender") > 1 || !glRenderer || strncmp(glRenderer, "PowerVR", 7) != 0;  //"Mali",4 too?
#endif
        // FB fetch is even slower than FB swap on Intel HD 620 GPU
        // also, FB fetch messes up system cursor on Windows ... maybe just because we disable GL_BLEND?
        int cfgFlags = ScribbleApp::cfg->Int("nvgGlFlags", 0);
#if PLATFORM_DESKTOP && !USE_NANOVG_VTEX
        if(!cfgFlags) cfgFlags |= NVGL_NO_FB_FETCH;
#endif
        nvgContext = glLoadOK ? nvglCreate(nvgFlags | cfgFlags | (SCRIBBLE_DEBUG ? NVGL_DEBUG : 0)) : NULL;
#if !USE_NANOVG_VTEX
        // every fill's read pass must reset all the winding it accumulated (windingFillBounds)
        if(nvgContext) {
          NVGparams* params = nvgInternalParams(nvgContext);
          nvglRenderFillClipped = params->renderFill;
          params->renderFill = nvglRenderFillWinding;
        }
#endif
        // This will cause SDL_GL_SwapWindow to stall for vsync, so we'd want to call it on a separate thread
        //if(SDL_GL_SetSwapInterval(-1) == 0) PLATFORM_LOG("Adaptive vsync enabled\n");
        //else if(SDL_GL_SetSwapInterval(1) == 0) PLATFORM_LOG("Non-adpative vsync enabled\n");
        //else PLATFORM_LOG("Unable to enable vsync\n");
        if(!nvgContext) {
          SDL_GL_DeleteContext(sdlContext);
          sdlContext = NULL;
        }
      }  // sdlContext
      if(!nvgContext) {
        SDL_DestroyWindow(sdlWindow);
        sdlWindow = NULL;
      }
    }  // /sdlWindow
  }  // /useGL
#endif
  Application::glRender = nvgContext != NULL;
  // create SW window and nanovg-2 SW renderer if GL didn't work
  if(!nvgContext) {
#if PLATFORM_ANDROID
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
#if PLATFORM_MOBILE
    SDL_GL_SetAttribute(SDL_GL_FRAMEBUFFER_SRGB_CAPABLE, 0);  // otherwise Android will convert SW renderer output!
#endif
    sdlWindow = SDL_CreateWindow("Sumi", winGeom[0], winGeom[1], winGeom[2], winGeom[3],
        winMaxFlag|SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI|(USE_GL_BLITTER ? SDL_WINDOW_OPENGL : 0));
    setSumiWindowIcon(sdlWindow);
#if USE_GL_BLITTER
    // note that OpenGL loader is not needed for Mac
    sdlContext = SDL_GL_CreateContext(sdlWindow);
#if PLATFORM_WIN || PLATFORM_LINUX
    bool glLoadOK = gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress);
    if(!glLoadOK)
      PLATFORM_LOG("gladLoadGLLoader failed\n");
#endif
    swBlitter = nvgswuCreateBlitter();
#endif
    nvgContext = nvgswCreate(nvgFlags);
    ScribbleApp::cfg->set("glRender", 0);
    if(!sdlWindow || !nvgContext || (USE_GL_BLITTER && !sdlContext))
      PLATFORM_LOG("SW renderer setup failed: %s\n", SDL_GetError());

    int ncores = std::thread::hardware_concurrency();
    int nthreads = (ncores > 0 ? ncores : 4);  //(PLATFORM_MOBILE ? 1 : 2) -- hyperthreading incl on Windows
#if !IS_DEBUG
    if(nthreads > 1) {
      swThreadPool = new ThreadPool(nthreads);
      nvgswSetThreading(nvgContext, nthreads/2, 2, poolSubmit, poolWait);
    }
#endif
  }
  Application::sdlWindow = sdlWindow;


  if(ScribbleApp::cfg->Bool("perfTrace")) { TRACE_INIT(); }
#if PLATFORM_WIN
  initTouchInput(sdlWindow, ScribbleApp::cfg->Bool("useWintab"));
#elif PLATFORM_OSX
  macosDisableMouseCoalescing();  // get all tablet input points
#elif PLATFORM_LINUX
  linuxInitTablet(sdlWindow);
  SDL_EventState(SDL_SYSWMEVENT, SDL_ENABLE);  // linuxtablet.c handles touch events even if no pen
  if(sdl3InputInit())  // running on sdl2-compat: recover the float positions it truncates
    SvgGui::subpixelHook = sdl3SubpixelPoint;
#elif PLATFORM_EMSCRIPTEN
  wasmSetupInput();
#endif

  Painter::initFontStash(FONS_DELAY_LOAD | FONS_SUMMED);
  nvgSetFontStash(nvgContext, Painter::fontStash);
  Painter* painter = new Painter(nvgContext);
  Painter::cachingPainter = painter;
  // image textures (page scans: ~35 MB each for A4 at 300 DPI) count against the process on mobile, where
  //  GPU memory is shared and jetsam / the low memory killer act on the total, and on wasm they are JS heap;
  //  the cache evicts least recently used ones beyond this (ulib/painter.cpp)
#if PLATFORM_IOS || PLATFORM_ANDROID || PLATFORM_EMSCRIPTEN
  Painter::maxCachedBytes = 128*1024*1024;
#endif
  Application::painter = painter;
  if(Application::glRender) {  //useFramebuffer
    nvglFB = nvgluCreateFramebuffer(nvgContext, 0, 0, NVGLU_NO_NVG_IMAGE | nvglFBFlags);
    if(sRGB)
      nvgluSetFramebufferSRGB(1);  // no-op for GLES - sRGB enabled iff FB is sRGB
  }

  Painter boundsPainter(Painter::PAINT_NULL);
  SvgPainter boundsCalc(&boundsPainter);
  SvgDocument::sharedBoundsCalc = &boundsCalc;

  setupResources();  // load fonts, icons, etc.
  const char* cfgLocale = ScribbleApp::cfg->String("locale", "");
  scribbleApp->hasI18n = setupI18n(cfgLocale[0] ? cfgLocale : getLocale());
  SvgGui* svgGui = new SvgGui();
  Application::gui = svgGui;
  svgGui->setWindowStylesheet(std::unique_ptr<SvgCssStylesheet>(createStylesheet()));
  // canvases render their retained content layers here, before the frame that composites them begins
  svgGui->onBeforeDraw = [](Painter* p, const Rect& dirty) { ScribbleView::prepareLayers(p, dirty); };

  // maybe increase dpi by 1.5x if screen larger than 15 inches?
  Dim dpi = ScribbleApp::cfg->Int("screenDPI");
  Application::setupUIScale(dpi >= 10 && dpi <= 1200 ? dpi : 0);

  scribbleApp->init();  // this previously could enter event loop, but not anymore
#if PLATFORM_EMSCRIPTEN
  //SvgGui::debugDirty = true;
  emscripten_set_main_loop(wasmMainLoop, 0, 1);  // fps = 0 (use default), infinite loop = 1 (never returns)
#else
  while(Application::processEvents()) {
    Application::layoutAndDraw();
  }
#endif

  // save window state
  int winMax = 0, winX = 0, winY = 0, winW = 0, winH = 0;
  Uint32 winstate = SDL_GetWindowFlags(sdlWindow);
  winMax = winstate & SDL_WINDOW_MAXIMIZED ? 1 : 0;
  if(winMax)
    SDL_RestoreWindow(sdlWindow);
  // we could get size from SvgGui winBounds, but we have to get position from SDL anyway
  dispIdx = SDL_GetWindowDisplayIndex(sdlWindow);
  SDL_GetDisplayBounds(dispIdx, &dispBounds);
  SDL_GetWindowPosition(sdlWindow, &winX, &winY);
  SDL_GetWindowSize(sdlWindow, &winW, &winH);
  ScribbleApp::cfg->set("windowState", fstring("%d %d %d %d %d %d",
      winX - dispBounds.x, winY - dispBounds.y, winW, winH, winMax, dispIdx).c_str());

#if IS_DEBUG && !PLATFORM_MOBILE
  SDL_HideWindow(sdlWindow);
  if(Application::glRender)
    SCRIBBLE_LOG("\n**** RUNNING TESTS ****\n%s\n", scribbleApp->runTest("test").c_str());
#endif

  delete scribbleApp;
  delete svgGui;
  delete painter;
  Application::painter = NULL;
  if(nvglFB)
    nvgluDeleteFramebuffer(nvglFB);
  if(swThreadPool)
    delete swThreadPool;
  if(sdlContext)
    SDL_GL_DeleteContext(sdlContext);
#if USE_GL_BLITTER
  nvgswuDeleteBlitter(swBlitter);
  free(swFB);
  swFB = NULL;  // SDL_main can be called again on Android(!)
#endif
  SDL_Quit();
  unet_terminate();
  return 0;
}

#if SUMI_QT_HOST
// Qt Quick host (sumi-qt/, docs/agent/qt-spike.md).  The same start-up as SDL_main() minus everything
//  window related: Qt has created the window and made its GL context current, so only nanovg is set up on
//  it.  SDL runs for its event queue and timers alone - SvgGui's timers and the core's background threads
//  post SDL events, which the host drains (qthost.cpp, pumpEvents()).
float Application::hostPxRatio = 1;
int Application::hostScreenWidth = 0;
int Application::hostScreenHeight = 0;
static Painter* hostBoundsPainter = NULL;
static SvgPainter* hostBoundsCalc = NULL;

bool Application::hostInit(int argc, char* argv[], void* (*glGetProcAddress)(const char*), float pxRatio,
    int screenWidth, int screenHeight)
{
  runApplication = true;
  hostPxRatio = pxRatio > 0 ? pxRatio : 1;
  // the first-run page size is made from the screen (ScribbleApp::getScreenPageDims)
  hostScreenWidth = screenWidth;
  hostScreenHeight = screenHeight;
  unet_init();
  // the host handles SIGTERM/SIGINT (sumi-qt main.cpp); SDL's handlers would turn them into an SDL_QUIT
  //  event the host never reads, so the app ignored them
  SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
  // where SDL wants its own main (iOS: SDL_MAIN_NEEDED), SDL_Init refuses to start until SDL_SetMainReady() -
  //  the host's main is Qt's, so say so here; without it no event queue, so no timers.  A no-op elsewhere
  SDL_SetMainReady();
  if(SDL_Init(SDL_INIT_EVENTS | SDL_INIT_TIMER) != 0)
    PLATFORM_LOG("SDL_Init failed: %s\n", SDL_GetError());
  const char* sdlBasePath = SDL_GetBasePath();
  appDir = sdlBasePath ? sdlBasePath : "";
  SDL_free((void*)sdlBasePath);

  ScribbleApp* scribbleApp = new ScribbleApp(argc, argv);
  ScribbleApp::app = scribbleApp;

  // Blending in linear light (cfg "sRGB", on by default) as the ugui app does.  The window's framebuffer is
  //  Qt's and is not sRGB, but nanovg never draws into it: each pane is drawn into an sRGB framebuffer of its
  //  own and copied over raw (hostRender).  Without this, every translucent colour came out darker than in
  //  the ugui app - the 62% blue rule lines read as grey at 100% (docs/agent/qt-spike.md, "Rule colour")
  //  On iOS (GLES 3) a blit always decodes an sRGB source (there is no GL_FRAMEBUFFER_SRGB switch), so the
  //  copy into Qt's linear framebuffer would come out dark: the iOS host blends in gamma space instead.  The
  //  config value is left alone - the ugui app reads the same file (same app container)
  const bool sRGB = !PLATFORM_IOS && ScribbleApp::cfg->Bool("sRGB");
  int nvgFlags = NVG_AUTOW_DEFAULT | (sRGB ? NVG_SRGB : 0) | NVG_NO_FONTSTASH;
  nvglFBFlags = sRGB ? NVG_IMAGE_SRGB : 0;
#if PLATFORM_IOS
  (void)glGetProcAddress;  // GLES 3 is linked directly (OpenGLES.framework): no loader
#else
  if(!gladLoadGLLoader((GLADloadproc)glGetProcAddress)) {
    PLATFORM_LOG("gladLoadGLLoader failed\n");
    return false;
  }
#endif
  int cfgFlags = ScribbleApp::cfg->Int("nvgGlFlags", 0);
  // as SDL_main: no framebuffer fetch on desktop; iOS keeps it (USE_NANOVG_VTEX is off there)
#if PLATFORM_DESKTOP && !USE_NANOVG_VTEX
  if(!cfgFlags) cfgFlags |= NVGL_NO_FB_FETCH;
#endif
  NVGcontext* nvgContext = nvglCreate(nvgFlags | cfgFlags | (SCRIBBLE_DEBUG ? NVGL_DEBUG : 0));
  if(!nvgContext) {
    PLATFORM_LOG("nvglCreate failed\n");
    return false;
  }
#if !USE_NANOVG_VTEX
  NVGparams* params = nvgInternalParams(nvgContext);
  nvglRenderFillClipped = params->renderFill;
  params->renderFill = nvglRenderFillWinding;
#endif
  glRender = true;
  sdlWindow = NULL;

  Painter::initFontStash(FONS_DELAY_LOAD | FONS_SUMMED);
  nvgSetFontStash(nvgContext, Painter::fontStash);
  painter = new Painter(nvgContext);
  Painter::cachingPainter = painter;
  // a new page's 2481x3508 background is a 35 MB texture: 20-45 ms in one frame on desktop GL, so the host
  //  uploads it in bands across frames (hostRender) and the canvas leaves it out until complete
  painter->uploadBytesPerFrame = 6*1024*1024;
#if PLATFORM_IOS || PLATFORM_ANDROID
  Painter::maxCachedBytes = 128*1024*1024;  // as SDL_main: GPU memory counts against the process on mobile
#endif
  // the canvas is drawn into this and blitted to Qt's framebuffer, as layoutAndDrawGL() does to SDL's
  nvglFB = nvgluCreateFramebuffer(nvgContext, 0, 0, NVGLU_NO_NVG_IMAGE | nvglFBFlags);

  hostBoundsPainter = new Painter(Painter::PAINT_NULL);
  hostBoundsCalc = new SvgPainter(hostBoundsPainter);
  SvgDocument::sharedBoundsCalc = hostBoundsCalc;

  setupResources();
  const char* cfgLocale = ScribbleApp::cfg->String("locale", "");
  scribbleApp->hasI18n = setupI18n(cfgLocale[0] ? cfgLocale : getLocale());
  SvgGui::headless = true;
  gui = new SvgGui();
  gui->setWindowStylesheet(std::unique_ptr<SvgCssStylesheet>(createStylesheet()));
  Dim dpi = ScribbleApp::cfg->Int("screenDPI");
  setupUIScale(dpi >= 10 && dpi <= 1200 ? dpi : 0);

  // builds the whole ugui window too: it is never laid out or drawn, but ScribbleApp and ScribbleArea still
  //  reach into it (pen toolbar, overlay widget, timers) - replacing those is the migration itself
  scribbleApp->init();
  return runApplication;
}

// The split's second pane (scribbleAreas[1]) counts only while MainWindow shows it: the area outlives an
//  unsplit (toggleSplitView creates it once and keeps it).  Panes 2 and up are the document windows'
//  (ScribbleApp::windowAreas[pane - 2]), counted while the window is open.
ScribbleArea* Application::hostPaneArea(int pane)
{
  ScribbleApp* app = ScribbleApp::app;
  if(!app || pane < 0 || pane >= HOST_MAX_PANES)
    return NULL;
  ScribbleArea* area = NULL;
  if(pane >= 2) {
    const int slot = pane - 2;
    area = app->windowOpen[slot] ? app->windowAreas[slot] : NULL;
  }
  else if(pane < int(app->scribbleAreas.size())) {
    if(pane > 0 && (!ScribbleApp::win || ScribbleApp::win->splitState <= 0))
      return NULL;
    area = app->scribbleAreas[pane];
  }
  return area && area->scribbleDoc ? area : NULL;
}

// one framebuffer per pane: a shared one would be resized twice a frame once the divider makes the panes
//  differ.  [0] is unused (pane 0 draws into nvglFB)
static NVGLUframebuffer* hostPaneFB[Application::HOST_MAX_PANES] = {};
// Each pane's framebuffer is retained, as SvgGui retains the window's: a frame redraws only what changed in
//  it (or nothing) and copies the whole of it to Qt's framebuffer, which Qt clears every frame.  What a
//  pane's framebuffer was last drawn for: anything here differing means drawing all of it again
struct HostPaneState
{
  const ScribbleArea* area = NULL;
  const ScribbleDoc* doc = NULL;  // the document the area showed (a tab switch keeps the area)
  int width = 0, height = 0;
  const ColorMap* colorMap = NULL;
  int colorKey = 0;
  bool valid = false;
  // what the pane framebuffer shows, in UI units: the zoom and the screen position of document 0,0
  Dim shownScale = 0, shownOx = 0, shownOy = 0;
  // pinch preview: a copy of the framebuffer from the gesture's first zoom step, drawn scaled each frame
  //  instead of redrawing the page (hostPinchPreview)
  NVGLUframebuffer* snapFB = NULL;
  Dim snapScale = 0, snapOx = 0, snapOy = 0;
  bool previewing = false;
  Dim lastSeenScale = 0;
  Timestamp lastZoomChange = 0;
};
static HostPaneState hostPaneState[Application::HOST_MAX_PANES];
// a pinch shows the scaled snapshot until the fingers lift or the zoom stays this long, then draws sharp
//  (SUMI_PINCH_SETTLE_MS overrides it, to look at the preview in tests)
static const Timestamp PINCH_SETTLE_MS = getenv("SUMI_PINCH_SETTLE_MS") ? atoi(getenv("SUMI_PINCH_SETTLE_MS")) : 150;
// SUMI_PINCH_PREVIEW=0: every pinch step redrawn, as ugui (A/B)
static bool hostPinchPreviewOn()
{
  static const bool on = !getenv("SUMI_PINCH_PREVIEW") || atoi(getenv("SUMI_PINCH_PREVIEW")) > 0;
  return on;
}

// whether this frame shows pane's snapshot scaled (a pinch in progress) rather than drawing the page
static bool hostWantsPreview(HostPaneState& state, Dim scale, bool pinching)
{
  const Timestamp now = mSecSinceEpoch();
  if(scale != state.lastSeenScale) {
    state.lastSeenScale = scale;
    state.lastZoomChange = now;
  }
  return hostPinchPreviewOn() && pinching && now - state.lastZoomChange < PINCH_SETTLE_MS
      && (state.previewing || scale != state.shownScale);
}

static void hostEndPreview(HostPaneState& state)
{
  state.previewing = false;
  if(state.snapFB) {
    nvgluDeleteFramebuffer(state.snapFB);
    state.snapFB = NULL;
  }
}
static bool hostRedrawAll = false;

#if PLATFORM_DESKTOP
// SUMI_HOST_VERIFY=1 (testing): after each partly redrawn frame, the pane is drawn again in full and directly
//  (ScribbleView::testDirectPaint, as the canvas layer test does) into a scratch framebuffer and the two are
//  compared; differences over 8 levels (the canvas layer is not bit-exact by design, canvas-layer.md) are
//  logged as HOSTVERIFY lines.  A stale or missing area shows up here as a large count
static NVGLUframebuffer* hostVerifyFB = NULL;
void Application::hostVerifyPane(int pane, ScribbleArea* area, NVGLUframebuffer* paneFB)
{
  const int width = paneFB->width, height = paneFB->height;
  std::vector<unsigned char> partial(size_t(width)*height*4), full(size_t(width)*height*4);
  glBindFramebuffer(GL_FRAMEBUFFER, paneFB->fbo);
  glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, partial.data());
  if(!hostVerifyFB)
    hostVerifyFB = nvgluCreateFramebuffer(painter->vg, 0, 0, NVGLU_NO_NVG_IMAGE | nvglFBFlags);
  ScribbleView::testDirectPaint = true;
  painter->deviceRect = Rect::wh(width, height);
  painter->beginFrame();
  painter->scale(gui->paintScale);
  painter->clipRect(area->screenRect);
  painter->setsRGBAdjAlpha(false);
  area->doPaintEvent(painter, Rect());
  nvgluBindFramebuffer(hostVerifyFB);
  nvgluSetFramebufferSize(hostVerifyFB, width, height, nvglFBFlags);
  painter->endFrame();
  ScribbleView::testDirectPaint = false;
  glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, full.data());
  int differing = 0, maxDiff = 0;
  Rect bounds;
  for(int y = 0; y < height; ++y) {
    for(int x = 0; x < width; ++x) {
      const unsigned char* partialPx = &partial[(size_t(y)*width + x)*4];
      const unsigned char* fullPx = &full[(size_t(y)*width + x)*4];
      int diff = 0;
      for(int channel = 0; channel < 4; ++channel)
        diff = std::max(diff, std::abs(int(partialPx[channel]) - int(fullPx[channel])));
      maxDiff = std::max(maxDiff, diff);
      if(diff > 8) {
        ++differing;
        bounds.rectUnion(Rect::ltwh(x, height - 1 - y, 1, 1));
      }
    }
  }
  if(differing > 0)
    PLATFORM_LOG("HOSTVERIFY pane %d: %d px differ (max %d) in %.0f,%.0f %.0fx%.0f\n", pane, differing, maxDiff,
        bounds.left, bounds.top, bounds.width(), bounds.height());
  static int checked = 0;
  if(++checked % 100 == 0)
    PLATFORM_LOG("HOSTVERIFY %d partial frames checked\n", checked);
}
#endif

// the next frame draws every pane in full (SumiHost::invalidateCanvas): for a host-side change the core cannot mark
void Application::hostInvalidate()
{
  hostRedrawAll = true;
}

bool Application::hostUploadsPending()
{
  return painter && painter->hasPendingUploads();
}

// when the host must render again although nothing asks: 0 = next frame (a texture uploading in parts),
//  > 0 = in that many ms (a pinch preview settling into a sharp frame), -1 = not needed
int Application::hostFrameDelay()
{
  if(hostUploadsPending())
    return 0;
  int delay = -1;
  const Timestamp now = mSecSinceEpoch();
  for(int pane = 0; pane < HOST_MAX_PANES; ++pane) {
    const HostPaneState& state = hostPaneState[pane];
    if(!state.previewing)
      continue;
    const ScribbleArea* area = hostPaneArea(pane);
    const int wait = !area || !area->pinchZooming ? 0 : int(std::max(Timestamp(1), PINCH_SETTLE_MS - (now - state.lastZoomChange)));
    delay = delay < 0 ? wait : std::min(delay, wait);
  }
  return delay;
}

// Whether a frame would draw anything in a pane: the page dirt collected and mapped as hostRender() does, then
//  the view's pending repaint.  A core timer or background event that changed nothing on the canvas (the 5 s
//  external modification check) must not cost a frame
bool Application::hostNeedsRender()
{
  if(hostRedrawAll || hostUploadsPending())
    return true;
  for(int pane = 0; pane < HOST_MAX_PANES; ++pane) {
    ScribbleArea* area = hostPaneArea(pane);
    if(!area)
      continue;
    if(!hostPaneState[pane].valid || hostPaneState[pane].area != area || hostPaneState[pane].doc != area->scribbleDoc)
      return true;
    // a preview ends with a sharp frame once the fingers lift or the zoom settles
    if(hostPaneState[pane].previewing && (!area->pinchZooming
        || mSecSinceEpoch() - hostPaneState[pane].lastZoomChange >= PINCH_SETTLE_MS))
      return true;
    if(area->getCurrPageNum() < area->numPages())
      area->scribbleDoc->dirtyPage(area->getCurrPageNum());
    area->reqRepaint();
    if(area->pendingRepaint().isValid())
      return true;
    const ColorMap* colorMap = area->viewColorMap();
    if(hostPaneState[pane].colorMap != colorMap || hostPaneState[pane].colorKey != (colorMap ? colorMap->imageKey() : 0))
      return true;
  }
  return false;
}

// One frame of a pinch: instead of drawing the page at the new zoom (a full redraw every step, as ugui does),
//  the pane shows what it showed when the pinch began, scaled about the current pan with GL's linear
//  filtering; where a zoom out uncovers more, the pages there without their strokes.  The copy is taken at the first zoom step, from
//  the pane's framebuffer (raw blit); the sharp frame follows when a finger lifts or the zoom stays for
//  PINCH_SETTLE_MS (hostRender, hostFrameDelay).  The pen never sees this: a pinch is fingers only.
void Application::hostPinchPreview(HostPaneState& state, ScribbleArea* area, NVGLUframebuffer* paneFB, int width, int height)
{
  NVGcontext* vg = painter->vg;
  if(!state.previewing) {
    if(state.snapFB && (state.snapFB->width != width || state.snapFB->height != height)) {
      nvgluDeleteFramebuffer(state.snapFB);
      state.snapFB = NULL;
    }
    if(!state.snapFB)
      state.snapFB = nvgluCreateFramebuffer(vg, width, height, nvglFBFlags);
    if(!state.snapFB)
      return;
    GLint prevRead = 0, prevDraw = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevRead);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevDraw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, paneFB->fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, state.snapFB->fbo);
    nvgluSetScissor(0, 0, 0, 0);
    const bool sRGB = nvglFBFlags & NVG_IMAGE_SRGB;
    if(sRGB)
      nvgluSetFramebufferSRGB(0);  // a raw copy
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if(sRGB)
      nvgluSetFramebufferSRGB(1);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, prevRead);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prevDraw);
    state.snapScale = state.shownScale;
    state.snapOx = state.shownOx;
    state.snapOy = state.shownOy;
    state.previewing = true;
  }
  // document point d is at o + s*d (UI units): the copy's device pixel p goes to ps*o1 + k*(p - ps*o0)
  const Dim ps = gui->paintScale;
  const Dim scale = state.snapScale > 0 ? area->mScale/state.snapScale : 1;
  const Dim left = ps*(area->xorigin + area->panxoffset) - scale*ps*state.snapOx;
  const Dim top = ps*(area->yorigin + area->panyoffset) - scale*ps*state.snapOy;
  int prev = nvgluBindFramebuffer(paneFB);
  painter->deviceRect = Rect::wh(width, height);
  painter->beginFrame();
  painter->setsRGBAdjAlpha(false);
  const bool covered = left <= 0 && top <= 0 && left + scale*width >= width && top + scale*height >= height;
  if(covered) {
    painter->setColorMap(NULL);
    painter->fillRect(Rect::wh(width, height), ScribbleArea::BACKGROUND_COLOR);  // hidden under the copy
  }
  else {
    // zooming out uncovers what the copy never held: the pages there at the new zoom, cheaply - paper,
    //  ruling and background images whose textures are cached, no strokes (the content layer is skipped),
    //  nothing decoded or uploaded in this frame.  The strokes come with the sharp frame
    painter->save();
    painter->scale(ps);
    painter->clipRect(area->screenRect);
    painter->translate(area->xorigin + area->panxoffset, area->yorigin + area->panyoffset);
    painter->scale(area->mScale);
    painter->setColorMap(area->viewColorMap());
    painter->deferImageDecode = ScribbleView::deferImages;
    auto prevSkip = SvgPainter::skipNode;
    SvgPainter::skipNode = [](const SvgNode* node) { return node->hasClass("write-content"); };
    area->drawImage(painter, area->screenToDim(area->screenRect));
    SvgPainter::skipNode = prevSkip;
    painter->deferImageDecode = false;
    painter->deferredImages = 0;
    painter->restore();
  }
  painter->setColorMap(NULL);
  nvgSave(vg);
  nvgResetTransform(vg);
  nvgShapeAntiAlias(vg, 0);
  nvgGlobalAlpha(vg, 1);
  nvgBeginPath(vg);
  nvgRect(vg, left, top, scale*width, scale*height);
  nvgFillPaint(vg, nvgImagePattern(vg, left, top, scale*width, scale*height, 0, nvgluGetImageHandle(state.snapFB), 1.0f));
  nvgFill(vg);
  nvgRestore(vg);
  painter->endFrame();
  nvgluBindFBO(prev);
}

void Application::hostRender(const int* rects, int paneCount, int fbHeight)
{
  // in the background iOS refuses GL (and may kill an app that tries): no drawing, uploads or pinch preview
  if(!painter || !gui || !ScribbleApp::app || isSuspended)
    return;
  frameStats.begin();
  // SUMI_HOST_FULL_REDRAW=1: every pane drawn in full on every frame, as before the panes were retained (A/B)
  static const bool alwaysFull = getenv("SUMI_HOST_FULL_REDRAW") && atoi(getenv("SUMI_HOST_FULL_REDRAW")) > 0;
  double drawnPixels = 0;
  int layerPanes = 0;
  paneCount = std::min(paneCount, int(HOST_MAX_PANES));
  // a document window's pane that closed: its framebuffer goes (the GL context is the one every window
  //  shares, so whichever window draws next can free it)
  for(int pane = 2; pane < HOST_MAX_PANES; ++pane) {
    if(hostPaneFB[pane] && !hostPaneArea(pane)) {
      nvgluDeleteFramebuffer(hostPaneFB[pane]);
      hostPaneFB[pane] = NULL;
      hostEndPreview(hostPaneState[pane]);
      hostPaneState[pane] = HostPaneState();
    }
  }
  // the next bands of textures uploaded in parts; one completed repaints the views that left it out, in
  //  this frame
  if(painter->hasPendingUploads() && painter->continueUploads() > 0)
    ScribbleView::imagesDecoded();
  // each pane fills its item; in UI units (device pixels / paintScale) like the rest of the core.  Every
  //  pane's origin stays 0,0: the host gives pointer positions relative to the pane's item (qthost.cpp), and
  //  each is drawn in a frame of its own, then blitted to its item's place
  // a window draws only its own panes (the others' rects are empty): each window is a frame of its own
  ScribbleArea* areas[HOST_MAX_PANES] = {};
  bool preview[HOST_MAX_PANES] = {};
  Rect dirtyPx[HOST_MAX_PANES];  // device pixels of each pane to draw this frame
  Rect allPanes, allDirty;
  for(int pane = 0; pane < paneCount; ++pane) {
    const int* rect = rects + 4*pane;
    ScribbleArea* area = hostPaneArea(pane);
    if(!area || rect[2] <= 0 || rect[3] <= 0)
      continue;
    const int width = rect[2], height = rect[3];
    Rect uiRect = Rect::wh(width/gui->paintScale, height/gui->paintScale);
    if(area->screenRect != uiRect) {
      area->screenOrigin = Point(0, 0);
      area->doResizeEvent(uiRect);
      // ScribbleWidget::bounds() is the area's screenRect: the never laid out ugui tree caches it, and
      //  anything asking that tree for bounds later (toggleSplitView does) tripped the debug core's
      //  "Cached bounds are wrong" assertion once the divider had resized a pane
      if(area->widget)
        area->widget->node->invalidateBounds(false);
    }
    areas[pane] = area;
    allPanes.rectUnion(uiRect);
    // what changed: the current page's pending dirt goes to the views as ScribbleDoc::doRefresh() sends it
    //  (input already refreshes; a change made from the Qt side may not have), then the view's own dirt -
    //  what SvgGui would repaint for ScribbleWidget
    if(area->getCurrPageNum() < area->numPages())
      area->scribbleDoc->dirtyPage(area->getCurrPageNum());
    area->reqRepaint();
    HostPaneState& state = hostPaneState[pane];
    const ColorMap* colorMap = area->viewColorMap();
    const int colorKey = colorMap ? colorMap->imageKey() : 0;
    const bool full = alwaysFull || hostRedrawAll || !state.valid || state.area != area
        || state.doc != area->scribbleDoc || state.width != width
        || state.height != height || state.colorMap != colorMap || state.colorKey != colorKey;
    Rect deviceRect = Rect::wh(width, height);
    preview[pane] = !full && !alwaysFull && hostWantsPreview(state, area->mScale, area->pinchZooming);
    if(preview[pane])
      dirtyPx[pane] = Rect();
    else if(full || state.previewing) {
      dirtyPx[pane] = deviceRect;  // the sharp frame after a preview
      hostEndPreview(state);
    }
    else {
      Rect dirty = area->pendingRepaint();
      // as SvgGui: a unit around the dirt, out to whole device pixels
      if(dirty.isValid())
        dirtyPx[pane] = Rect(dirty).pad(1).scale(gui->paintScale).round().rectIntersect(deviceRect);
      if(!dirtyPx[pane].isValid() || dirtyPx[pane].width() <= 0 || dirtyPx[pane].height() <= 0)
        dirtyPx[pane] = Rect();
    }
    state.area = area;
    state.doc = area->scribbleDoc;
    state.width = width;
    state.height = height;
    state.colorMap = colorMap;
    state.colorKey = colorKey;
    if(dirtyPx[pane].isValid())
      allDirty.rectUnion(Rect(dirtyPx[pane]).scale(1/gui->paintScale));
  }
  hostRedrawAll = false;
  // sRGB encoding on while nanovg draws into the (sRGB) pane and layer framebuffers - the ugui app turns it on
  //  once at start, but here the GL context is Qt's, so it is on only inside this function
  const bool sRGB = nvglFBFlags & NVG_IMAGE_SRGB;
  if(allDirty.isValid()) {
    if(sRGB)
      nvgluSetFramebufferSRGB(1);
    // canvas layers render their retained content first, in frames of their own (SvgGui::onBeforeDraw) -
    //  once for every view: prepareLayers() walks them all.  Only a frame that draws something prepares them,
    //  as SvgGui calls it only for a frame with a dirty rect
    painter->deviceRect = Rect::wh(allPanes.width()*gui->paintScale, allPanes.height()*gui->paintScale);
    // only this frame's views: another window's view prepared here would have its dirt drawn into its
    //  layer by a frame that does not show it
    std::vector<const ScribbleView*> frameViews;
    for(ScribbleArea* area : areas) {
      if(area)
        frameViews.push_back(area);
    }
    ScribbleView::prepareLayers(painter, allDirty, &frameViews);
  }
  for(int pane = 0; pane < paneCount; ++pane) {
    ScribbleArea* area = areas[pane];
    if(!area)
      continue;
    const int x = rects[4*pane], y = rects[4*pane + 1], width = rects[4*pane + 2], height = rects[4*pane + 3];
    NVGLUframebuffer*& paneFB = pane == 0 ? nvglFB : hostPaneFB[pane];
    if(!paneFB)
      paneFB = nvgluCreateFramebuffer(painter->vg, 0, 0, NVGLU_NO_NVG_IMAGE | nvglFBFlags);
    if(!paneFB)
      continue;
    int prev = 0;
    // encoding on while this pane is drawn (off again for its blit below)
    if(sRGB && (preview[pane] || dirtyPx[pane].isValid()))
      nvgluSetFramebufferSRGB(1);
    if(preview[pane]) {
      hostPinchPreview(hostPaneState[pane], area, paneFB, width, height);
      prev = nvgluBindFramebuffer(paneFB);
    }
    else if(dirtyPx[pane].isValid()) {
      const Rect dirty = dirtyPx[pane];
      const bool full = dirty == Rect::wh(width, height);
      painter->deviceRect = Rect::wh(width, height);
      painter->beginFrame();
      painter->scale(gui->paintScale);
      painter->clipRect(area->screenRect);
      painter->setsRGBAdjAlpha(false);
      // only the dirty part, as SvgGui draws a widget: its dirty rect a unit larger than the scissor, which
      //  limits the fill (ScribbleView::doPaintEvent() culls the content by the rect it is given)
      area->doPaintEvent(painter, full ? Rect() : Rect(dirty).scale(1/gui->paintScale).pad(1));
      drawnPixels += dirty.width()*dirty.height();
      if(area->layerComposited())
        layerPanes++;
      prev = nvgluBindFramebuffer(paneFB);
      nvgluSetFramebufferSize(paneFB, width, height, nvglFBFlags);
      if(!full)
        nvgluSetScissor(int(dirty.left), height - int(dirty.bottom), int(dirty.width()), int(dirty.height()));
      painter->endFrame();
      nvgluSetScissor(0, 0, 0, 0);
      hostPaneState[pane].valid = paneFB->width == width && paneFB->height == height;
      hostPaneState[pane].shownScale = area->mScale;
      hostPaneState[pane].shownOx = area->xorigin + area->panxoffset;
      hostPaneState[pane].shownOy = area->yorigin + area->panyoffset;
#if PLATFORM_DESKTOP
      static const bool verify = getenv("SUMI_HOST_VERIFY") && atoi(getenv("SUMI_HOST_VERIFY")) > 0;
      if(verify && !full) {
        hostVerifyPane(pane, area, paneFB);
        glBindFramebuffer(GL_FRAMEBUFFER, paneFB->fbo);
      }
#endif
    }
    else
      prev = nvgluBindFramebuffer(paneFB);
    // to the item's place in Qt's framebuffer (GL's y runs up), then Qt's framebuffer is bound again.  With
    //  sRGB conversion off the blit is a raw copy of the encoded values, which is what Qt's framebuffer holds
    if(sRGB)
      nvgluSetFramebufferSRGB(0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, paneFB->fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prev);
    int bottom = fbHeight - y - height;
    glBlitFramebuffer(0, 0, width, height, x, bottom, x + width, bottom + height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, prev);
  }
  // Qt's own drawing must not be encoded
  if(sRGB)
    nvgluSetFramebufferSRGB(0);
  frameStats.end(drawnPixels, layerPanes ? "layer" : "");
}

// What ScribbleWidget's handler and SvgGui's pointer translation do for an SDL window, done here directly:
//  the ugui window is never laid out, so SvgGui cannot hit test into it.  x, y are the window's logical
//  pixels relative to the pane's item, whose top left is the area's origin (hostRender).
void Application::hostPointer(int pane, int sdlType, long long touchId, unsigned int buttons, float x, float y, float pressure,
    float tiltX, float tiltY)
{
  ScribbleArea* area = hostPaneArea(pane);
  ScribbleView* view = area;
  if(!area || !gui)
    return;
  // SvgGui tracks whether the pen is down (sdlTouchEvent): every finger is sent as MULTITOUCH meanwhile, so a
  //  palm landing during a stroke never starts a one finger pan or stroke of its own (hostTouch)
  const bool isPen = touchId == PenPointerPen || touchId == PenPointerEraser;
  if(isPen && sdlType == SVGGUI_FINGERCANCEL) {
    // as SvgGui sends it: a cancel always goes out as MULTITOUCH, its points the fingers - ScribbleInput
    //  recognises the pen's cancel there and drops the stroke (docs/agent/touch-input.md)
    SDL_Event cancelEvent = {};
    cancelEvent.type = SVGGUI_FINGERCANCEL;
    cancelEvent.tfinger.timestamp = SDL_GetTicks();
    cancelEvent.tfinger.touchId = touchId;
    cancelEvent.tfinger.fingerId = buttons;
    SDL_Event multiEvent = {};
    multiEvent.type = SvgGui::MULTITOUCH;
    multiEvent.user.timestamp = cancelEvent.tfinger.timestamp;
    multiEvent.user.data1 = &cancelEvent;
    multiEvent.user.data2 = &gui->touchPoints;
    view->scribbleInput->sdlEvent(gui, &multiEvent);
    gui->penDown = false;
    gui->multiTouchActive = !gui->touchPoints.empty();
    view->doRefresh();
    return;
  }
  if(isPen && sdlType == SDL_FINGERDOWN)
    gui->penDown = true;
  else if(isPen && sdlType == SDL_FINGERUP)
    gui->penDown = false;
  // a press anywhere on the canvas closes a tap-paste popup, as an outside press closes ugui's (a selection's
  //  bar is not closed: it shows while the selection exists, qthost.cpp selectionPopup)
  if(sdlType == SDL_FINGERDOWN) {
    ScribbleApp::app->hostPressClosesPaste(area);
    // a press in the other half of a split makes it the active one and still draws, as the ugui pane's
    //  container taking focus does (MainWindow::createScribbleAreaWidget, FOCUS_GAINED)
    if(area != ScribbleApp::app->activeArea())
      ScribbleApp::app->setActiveArea(area);
  }
  SDL_Event event = {};
  event.type = sdlType;
  event.tfinger.timestamp = SDL_GetTicks();
  event.tfinger.touchId = touchId;
  event.tfinger.fingerId = buttons;
  event.tfinger.x = x*gui->inputScale;
  event.tfinger.y = y*gui->inputScale;
  event.tfinger.pressure = pressure;
  // a pen's tilt rides in dx/dy, where ScribbleInput::sdlEvent reads it (a touch's are its contact size)
  if(isPen) {
    event.tfinger.dx = tiltX;
    event.tfinger.dy = tiltY;
  }
  bool handled = view->scribbleInput->sdlEvent(gui, &event);
  // a press or release can change what the UI shows (undo, the selection) whether or not the input layer
  //  reports it handled; the doc's refresh is what flushes that to MainWindow::refreshUI
  if(handled || sdlType != SDL_FINGERMOTION)
    view->doRefresh();
}

// A touch screen finger: SvgGui::sdlTouchEvent's bookkeeping, done here because the host never hands SvgGui
//  an event (its hit testing needs the ugui window laid out).  Its own state is used - touchPoints,
//  multiTouchActive, penDown - so ScribbleInput's pen cancel workaround and anything else reading it see what
//  they would in the ugui app.  Left out of sdlTouchEvent: the long press timer (ScribbleView's
//  doLongPressAction does nothing) and pressedWidget, whose job (keeping a gesture on one widget) the Qt side
//  does by sending the whole gesture to one pane.
static constexpr SDL_TouchID HOST_TOUCH_ID = 1;  // any id but SDL_TOUCH_MOUSEID and the PenPointer ones

void Application::hostTouch(int pane, int sdlType, long long fingerId, float x, float y, float pressure, float diameter)
{
  ScribbleArea* area = hostPaneArea(pane);
  ScribbleView* view = area;
  if(!area || !gui)
    return;
  std::vector<SDL_Finger>& touchPoints = gui->touchPoints;
  if(sdlType == SDL_FINGERDOWN) {
    // Only a press SvgGui would deliver as one closes a tap-paste popup (its OUTSIDE_MODAL): the first
    //  finger, with the pen up and no gesture in progress.  A selection's bar is not closed here at all: it
    //  shows while the selection exists (qthost.cpp selectionPopup).  sdlTouchEvent sends every other finger as
    //  MULTITOUCH, which closes nothing.  Closing on every finger down lost the popup on the iPad, where a
    //  palm is fingers (Qt gives no contact size there, so palmThreshold cannot drop it): a palm contact
    //  landing beside one already resting, after the Pencil lifted, took the popup away before it was seen.
    if(touchPoints.empty() && !gui->multiTouchActive && !gui->penDown)
      ScribbleApp::app->hostPressClosesPaste(area);
    // the first finger makes its pane the active one, as a mouse press does (hostPointer)
    if(touchPoints.empty() && area != ScribbleApp::app->activeArea())
      ScribbleApp::app->setActiveArea(area);
  }
  SDL_Event event = {};
  event.type = sdlType;
  event.tfinger.timestamp = SDL_GetTicks();
  event.tfinger.touchId = HOST_TOUCH_ID;
  event.tfinger.fingerId = fingerId;
  event.tfinger.x = x*gui->inputScale;
  event.tfinger.y = y*gui->inputScale;
  // contact size: ScribbleInput takes the larger of dx, dy as the touch width it compares with palmThreshold
  event.tfinger.dx = diameter*gui->inputScale;
  event.tfinger.dy = diameter*gui->inputScale;
  event.tfinger.pressure = pressure;
  const float posX = event.tfinger.x, posY = event.tfinger.y;  // every pane's origin is 0 (hostRender)

  auto touchPoint = std::find_if(touchPoints.begin(), touchPoints.end(),
      [fingerId](const SDL_Finger& finger) { return finger.id == fingerId; });
  if(sdlType == SDL_FINGERDOWN) {
    if(touchPoint != touchPoints.end())
      touchPoints.erase(touchPoint);
    touchPoints.push_back({ SDL_FingerID(fingerId), posX, posY, pressure });
    touchPoint = touchPoints.end();
  }
  else if(sdlType == SDL_FINGERMOTION) {
    if(touchPoint == touchPoints.end())
      return;  // motion for a finger that is not down
    *touchPoint = { SDL_FingerID(fingerId), posX, posY, pressure };
  }
  else if(sdlType == SDL_FINGERUP || sdlType == SVGGUI_FINGERCANCEL) {
    if(touchPoint == touchPoints.end())
      return;  // a finger we never saw go down (or already cancelled)
    if(!gui->multiTouchActive && sdlType == SDL_FINGERUP) {
      touchPoints.erase(touchPoint);  // a multitouch event still needs it: erased after sending
      touchPoint = touchPoints.end();
    }
  }
  // every finger goes out as MULTITOUCH while the pen is down, once a second finger has landed and until the
  //  last one lifts, and for any cancel
  const bool wasMultiTouch = gui->multiTouchActive || gui->penDown;
  gui->multiTouchActive = wasMultiTouch || touchPoints.size() > 1 || sdlType == SVGGUI_FINGERCANCEL;
  bool handled;
  if(gui->multiTouchActive) {
    SDL_Event multiEvent = {};
    multiEvent.type = SvgGui::MULTITOUCH;
    multiEvent.user.timestamp = event.tfinger.timestamp;
    multiEvent.user.data1 = &event;
    multiEvent.user.data2 = &touchPoints;
    handled = view->scribbleInput->sdlEvent(gui, &multiEvent);
    if((sdlType == SDL_FINGERUP || sdlType == SVGGUI_FINGERCANCEL) && touchPoint != touchPoints.end())
      touchPoints.erase(touchPoint);
    if(touchPoints.empty())
      gui->multiTouchActive = false;
  }
  else {
    // one finger is the primary pointer, like the left mouse button
    event.tfinger.fingerId = SDL_BUTTON_LMASK;
    handled = view->scribbleInput->sdlEvent(gui, &event);
  }
  if(handled || sdlType != SDL_FINGERMOTION)
    view->doRefresh();
}

// the pane under the pointer scrolls or zooms, active or not, as in the ugui app
void Application::hostWheel(int pane, float dx, float dy, bool ctrl, bool shift, float x, float y)
{
  ScribbleView* view = hostPaneArea(pane);
  if(!view || !gui)
    return;
  // ScribbleWidget's math below expects SvgGui's wheel units, 120 per notch (svggui.cpp rescales SDL's)
  dx *= 120;
  dy *= 120;
  if(ctrl) {
    Dim speed = ScribbleApp::cfg->Float("wheelZoomSpeed")/120.0;
    Point pos = Point(x, y)*gui->inputScale - view->screenOrigin;
    view->zoomBy(std::pow(1.25, speed*dy), pos.x, pos.y);
  }
  else {
    Dim speed = ScribbleApp::cfg->Float("wheelScrollSpeed");
    if(shift)
      view->scrollBy(speed*dy, -speed*dx);
    else
      view->scrollBy(-speed*dx, speed*dy);
  }
  view->doRefresh();
}

void Application::hostShutdown()
{
  // quitting (window closed, SIGTERM/SIGINT) used to delete the app without saving: unsaved strokes were lost.
  //  Save as on going to the background - every modified document, an untitled one to a recovery file - since
  //  the window is already gone and nothing can prompt any more.
  //  Not after the close button or Exit: hostRequestQuit() then did what the ugui maybeQuit() does (saved,
  //  or asked about an untitled document), and a Discard must stay discarded rather than go to a recovery file.
  if(ScribbleApp::app && !ScribbleApp::app->hostQuitConfirmed)
    ScribbleApp::app->appSuspending();  // (the config is written by ~ScribbleApp either way)
  delete ScribbleApp::app;
  ScribbleApp::app = NULL;
  delete gui;
  gui = NULL;
  // quitting from the background (iOS ends a suspended app with the scene): GL is refused there, and the
  //  process is ending anyway, so the GL objects are left to it
  if(!isSuspended) {
    delete painter;
    if(nvglFB)
      nvgluDeleteFramebuffer(nvglFB);
    for(NVGLUframebuffer*& paneFB : hostPaneFB) {
      if(paneFB)
        nvgluDeleteFramebuffer(paneFB);
    }
    for(HostPaneState& state : hostPaneState)
      hostEndPreview(state);
  }
  painter = NULL;
  nvglFB = NULL;
  for(NVGLUframebuffer*& paneFB : hostPaneFB)
    paneFB = NULL;
  SvgDocument::sharedBoundsCalc = NULL;
  delete hostBoundsCalc;
  delete hostBoundsPainter;
  SDL_Quit();
  unet_terminate();
}
#endif  // SUMI_QT_HOST

void Application::layoutAndDraw()
{
  glRender ? layoutAndDrawGL() : layoutAndDrawSW();
}

static Rect tracedGuiLayoutAndDraw(int w, int h)
{
  if(Application::isSuspended) return Rect();  // trying to use GL when suspended crashes app on iOS
  TRACE_BEGIN(t00);
  Application::painter->deviceRect = Rect::wh(w, h);
  Rect dirty = Application::gui->layoutAndDraw(Application::painter);
  int dirtyw = dirty.isValid() ? int(dirty.width()) : 0;
  int dirtyh = dirty.isValid() ? int(dirty.height()) : 0;
  TRACE_END(t00, fstring("SvgGui::layoutAndDraw; %d*%d = %d pixels dirty", dirtyw, dirtyh, dirtyw*dirtyh).c_str());
  return dirty;
}

#if USE_GL_BLITTER
void Application::layoutAndDrawSW()
{
  int fbWidth = 0, fbHeight = 0;
  SDL_GL_GetDrawableSize(sdlWindow, &fbWidth, &fbHeight);
  if(fbWidth <= 0 || fbHeight <= 0)
    return;
  bool sizeChanged = swFB && (fbWidth != swBlitter->width || fbHeight != swBlitter->height);
  if(!swFB || sizeChanged)
    swFB = realloc(swFB, fbWidth*fbHeight*4);
  setScreenSWFramebuffer(swFB, fbWidth, fbHeight, 0, 8, 16);

  Rect dirty = tracedGuiLayoutAndDraw(fbWidth, fbHeight);
  if(!dirty.isValid())
    return;

  TRACE(painter->endFrame());
  // note we don't flip y of dirty rect since that is done when rendering
  TRACE(nvgswuBlit(swBlitter, swFB, fbWidth, fbHeight,
      int(dirty.left), int(dirty.top), int(dirty.width()), int(dirty.height())));
  TRACE(SDL_GL_SwapWindow(sdlWindow));

#if PLATFORM_ANDROID
  if(sizeChanged) {
    TRACE(nvgswuBlit(swBlitter, swFB, fbWidth, fbHeight,
        int(dirty.left), int(dirty.top), int(dirty.width()), int(dirty.height())));
    TRACE(SDL_GL_SwapWindow(sdlWindow));
  }
#endif
  TRACE_FLUSH();
}
#elif 0 //PLATFORM_ANDROID  -- seems to have some issues on the same devices as the SDL surface version!
// since Android can enlarge the dirty area from what was requested, I think it makes sense to draw to a
//  separate buffer, then copy dirty area instead of drawing directly to Android surface
void Application::layoutAndDrawSW()
{
  static int prevWidth = 0, prevHeight = 0;
  int fbWidth = 0, fbHeight = 0;
  SDL_GetWindowSize(sdlWindow, &fbWidth, &fbHeight);
  if(!swFB || fbWidth != prevWidth || fbHeight != prevHeight)
    swFB = realloc(swFB, fbWidth*fbHeight*4);
  prevWidth = fbWidth;  prevHeight = fbHeight;
  nvgswSetFramebuffer(Painter::vg, swFB, fbWidth, fbHeight, 0, 8, 16, 24);

  Rect dirty = tracedGuiLayoutAndDraw(fbWidth, fbHeight);
  if(!dirty.isValid())
    return;
  TRACE(painter->endFrame());

  TRACE(AndroidHelper::blitSurface(swFB, fbWidth, fbHeight,
      int(dirty.left), int(dirty.top), int(dirty.width()), int(dirty.height())));
  TRACE_FLUSH();
}
#else
void Application::layoutAndDrawSW()
{
  SDL_Surface* sdlSurface = SDL_GetWindowSurface(sdlWindow);  // has to be done every frame in case window resizes
  if(!sdlSurface) {
    // hopefully this only happens when app is getting hidden (was getting crashes on Android)
    PLATFORM_LOG("SDL_GetWindowSurface failed: %s\n", SDL_GetError());
    return;
  }
  int fbWidth = sdlSurface->w;
  int fbHeight = sdlSurface->h;
  SDL_PixelFormat* fmt = sdlSurface->format;
  setScreenSWFramebuffer(sdlSurface->pixels, fbWidth, fbHeight, fmt->Rshift, fmt->Gshift, fmt->Bshift);
  //SDL_FillRect(sdlSurface, NULL, SDL_MapRGB(sdlSurface->format, 255, 255, 255));

  Rect dirty = tracedGuiLayoutAndDraw(fbWidth, fbHeight);
  if(!dirty.isValid())
    return;

  SDL_LockSurface(sdlSurface);
  TRACE(painter->endFrame());
  SDL_UnlockSurface(sdlSurface);

  if(dirty != painter->deviceRect) {
    SDL_Rect r;
    r.x = int(dirty.left); r.y = int(dirty.top); r.w = int(dirty.width()); r.h = int(dirty.height());
    TRACE(SDL_UpdateWindowSurfaceRects(sdlWindow, &r, 1));
  }
  else
    TRACE(SDL_UpdateWindowSurface(sdlWindow));
  TRACE_FLUSH();
}
#endif

void Application::layoutAndDrawGL()
{
  int fbWidth = 0, fbHeight = 0;
  SDL_GL_GetDrawableSize(sdlWindow, &fbWidth, &fbHeight);

  Rect oldDeviceRect = painter->deviceRect;
  frameStats.begin();
  Rect dirty = tracedGuiLayoutAndDraw(fbWidth, fbHeight);
  if(!dirty.isValid())
    return;
  // for now, we scissor here to limit fill rate; we may add support directly to nanovg-2 later (but we would
  //  still need to set glScissor here to use glClear); we assume dirty has already been rounded to ints

  if(dirty != painter->deviceRect)
    nvgluSetScissor(int(dirty.left), fbHeight - int(dirty.bottom), int(dirty.width()), int(dirty.height()));
  //nvgluClear(nvgRGBA(0, 0, 0, 0));

  if(nvglFB) {
    // drawing to screen on iOS is accomplished with EAGLContext::presentRenderbuffer - there is no default
    //  framebuffer (FB 0 is "incomplete"); SDL creates a framebuffer for us, so we need to keep track of it
    // FB handle can also be obtained from SDL_GetWindowWMInfo
    int prev = nvgluBindFramebuffer(nvglFB);
    nvgluSetFramebufferSize(nvglFB, fbWidth, fbHeight, nvglFBFlags);
    TRACE(painter->endFrame());
    nvgluSetScissor(0, 0, 0, 0);  // disable scissor for blit
    TRACE(nvgluBlitFramebuffer(nvglFB, prev));  // blit to prev FBO and rebind it
  }
  else
    TRACE(painter->endFrame());
  if(frameStats.enabled()) {
    bool composited = false;
    for(ScribbleArea* area : ScribbleApp::app->scribbleAreas)
      composited = composited || (area && area->layerComposited());
    frameStats.end(dirty.width()*dirty.height(), composited ? "layer" : "");
  }

  TRACE(SDL_GL_SwapWindow(sdlWindow));
  TRACE_FLUSH();

  // workaround for bug on Android ... due to SDL threading? only on some devices? WTF!?!
  //  note that SDL surfaceChanged() reports RGB_565 (default for non-GL), but GL surface is always RGBA_8888
#if PLATFORM_ANDROID
  if(oldDeviceRect != painter->deviceRect) {
    PLATFORM_LOG("Performing extra GL_SwapWindow due to FB size change\n");
    int prev = nvgluBindFramebuffer(nvglFB);
    TRACE(nvgluBlitFramebuffer(nvglFB, prev));  // blit to prev FBO and rebind it
    TRACE(SDL_GL_SwapWindow(sdlWindow));
  }
#endif
}

// called from timerThreadFn() in svggui.cpp
void PLATFORM_WakeEventLoop()
{
#if SUMI_QT_HOST
  // the Qt host's event loop runs the core only when woken (qthost.cpp)
  SumiHost::wakeHost();
#elif PLATFORM_WIN
  // Wake up main thread, assumed to wait using WaitMessage()
  SDL_SysWMinfo wmInfo;
  SDL_VERSION(&wmInfo.version);
  if(!Application::gui->windows.empty() && SDL_GetWindowWMInfo(Application::gui->windows.front()->sdlWindow, &wmInfo))
    PostMessage(wmInfo.info.win.window, WM_USER + 1337, 0, 0);
#elif PLATFORM_IOS
  iosWakeEventLoop();
#elif PLATFORM_OSX
  macosWakeEventLoop();
#endif
}

// If this causes *any* difficulty in the future, move processEvents() and execWindow() back into ScribbleApp
bool Application::processEvents()
{
  SDL_Event event;
  // SDL_WaitEvent() does while(!SDL_PeekEvent()) { SDL_Delay(10) } ... fixed as of 2.24
#if PLATFORM_WIN
  while(!SDL_PollEvent(&event))
    TRACE(WaitMessage());  // Windows API fn
  // ... this still isn't quite right, because SDL's WIN_PumpEvents returns after some elapsed time even if
  //  messages are still available, so if it happens that none of the messages generates an SDL event, we will
  //  enter WaitMessage() w/ unprocessed messages still available!
#elif PLATFORM_IOS
  // seems to work; keep an eye out for issues
  while(!SDL_PollEvent(&event))
    TRACE(iosPumpEventsBlocking());
#elif PLATFORM_OSX
  while(!SDL_PollEvent(&event))
    TRACE(macosWaitEvent());
#elif PLATFORM_EMSCRIPTEN
  if(!SDL_PollEvent(&event))
    return false;
#else
  TRACE(SDL_WaitEvent(&event));
#endif

  // use loop to empty event queue before rendering frame, so that user's most recent input is accounted for
  do {
    //PLATFORM_LOG("%s\n", sdlEventLog(&event).c_str());
    TRACE_SCOPE("sdlEvent: type = %s", sdlEventName(&event).c_str());
#if IS_DEBUG
    if(event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_PRINTSCREEN) {
      if(event.key.keysym.mod & KMOD_CTRL)
        SvgGui::debugDirty = !SvgGui::debugDirty;
      else {
        Window* debugWin = gui->windowfromSDLID(event.key.windowID);
        if(debugWin && debugWin->modalChild())
          debugWin = debugWin->modalChild();
        debugWin = debugWin ? debugWin : gui->windows.front();
        if(!(event.key.keysym.mod & KMOD_SHIFT)) {
          // need to rerun layout w/ debugLayout set to get layout:ltwh data (prevent w/ Shift+PrintScreen)
          SvgGui::debugLayout = true;
          layoutAndDraw();
          SvgGui::debugLayout = false;
        }
        XmlStreamWriter xmlwriter;
        SvgWriter::DEBUG_CSS_STYLE = true;
        SvgWriter(xmlwriter).serialize(debugWin->documentNode());
        SvgWriter::DEBUG_CSS_STYLE = false;
#if PLATFORM_WIN
        const char* debug_layout = "C:/Temp/debug_layout.svg";
#else
        const char* debug_layout = "/home/mwhite/styluslabs/usvg/test/debug_layout.svg";
#endif
        xmlwriter.saveFile(debug_layout);
        PLATFORM_LOG("Post-layout SVG written to %s\n", debug_layout);
      }
    }
    else
#endif
      gui->sdlEvent(&event);
  } while(runApplication && SDL_PollEvent(&event));

  return runApplication;
}

// show window and reenter event loop to block until window finishes
void Application::execWindow(Window* w)
{
#if SUMI_QT_HOST
  // the loop below waits on SDL's queue, which nothing fills in the host: the app hung (closing the last
  //  tab runs the ugui library this way).  Not shown; the caller finds it cancelled (docs/agent/qt-spike.md)
  PLATFORM_LOG("Qt host: modal window skipped\n");
  return;
#endif
  // bit of a hack to display modal on behalf of another modal
  gui->showModal(w, gui->windows.front()->modalOrSelf());  //win->modalOrSelf());
  // event queue will have been drained before modal shown, so we need to make sure it's actually drawn
#ifndef SVGGUI_MULTIWINDOW  // assuming there will be events from showing new window for non-mobile case
  layoutAndDraw();
#endif
  // if window is closed, do not redraw so we don't clear dirty rect on parent window before caller updates
  //  in response to window closure
  while(processEvents() && w->isVisible())
    layoutAndDraw();
  if(w->isVisible())
    gui->closeWindow(w);  // in case runApplication was cleared instead of window being closed
}

int Application::execDialog(Dialog* dialog)
{
#if SUMI_QT_HOST
  // a modal ugui dialog would run its own event loop with nothing on screen: cancelled, until it has a QML
  //  version (docs/agent/qt-spike.md)
  PLATFORM_LOG("Qt host: modal dialog skipped\n");
  SumiHost::postNotice("");  // the host names it from the command it just ran
  return Dialog::CANCELLED;
#endif
  execWindow(dialog);
  return dialog->result;
}

void Application::asyncDialog(Dialog* dialog, const std::function<void(int)>& callback)
{
#if SUMI_QT_HOST
  // as execDialog: a ugui window would be an invisible modal that swallows the canvas' input
  PLATFORM_LOG("Qt host: async dialog skipped\n");
  SumiHost::postNotice("");
  if(callback)
    callback(Dialog::CANCELLED);
  SvgGui::delayDeleteWin(dialog);
  return;
#endif
  dialog->onFinished = [dialog, callback](int res){
    if(callback)
      callback(res);
    //delete dialog;  //gui->deleteWidget(dialog);  -- Window deletes node
    SvgGui::delayDeleteWin(dialog);  // immediate deletion causes crash when closing link dialog by dbl click
  };
  gui->showModal(dialog, gui->windows.front()->modalOrSelf());
}

/*
#include "document.h"
#include <chrono>

int SDL_main(int argc, char* argv[])
{
  Document* newdoc = new Document();
  std::string ioshome = getenv("HOME");
  auto t0_load = std::chrono::high_resolution_clock::now();
  newdoc->load((ioshome + "/Documents/Optimization.svgz").c_str());

  auto t0_save = std::chrono::high_resolution_clock::now();
  //newdoc->save((ioshome + "/Documents/Optimization2.svgz").c_str(), NULL);
  newdoc->save((ioshome + "/Documents/Optimization3.svg").c_str(), NULL);  // NOTE .svg
  auto t1_save = std::chrono::high_resolution_clock::now();
  PLATFORM_LOG("Load time: %.3f s\n", std::chrono::duration<float>(t0_save - t0_load).count());
  PLATFORM_LOG("Save time: %.3f s\n", std::chrono::duration<float>(t1_save - t0_save).count());
  PLATFORM_LOG("$HOME: %s\n", getenv("HOME"));

  // Release build: time to save Optimization.svg(z) (does not include load time)
  // 6 = 2.73s, 6.7MB; 1 = 1.13s, 8.9 MB, 2 = 1.15s, 7.7 MB, 4 = 1.4s, 6.8 MB, 3 = 1.34s, 7.0 MB
  // save .svg (no compression): 0.87s, 22.4 MB; slow realToStr: 0.34s; fast realToStr: 0.18s; stb_sprintf for Element attribs: 0.155s
  // ... optimized save + level = 2 compression: 0.41s; 16 MB buffer for miniz_go doesn't make much difference

  // iOS (Release build): 0.8s load, 1.4s save svgz (level=2), 0.5s save svg

  // Let's stick w/ compression level = 2 for now - 3 or 4 aren't much slower and gain a little bit of ratio, but let's wait until
  //  we're sure overall performance is OK

  return 0;
}
*/
