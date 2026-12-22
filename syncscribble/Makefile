# cross-platform C/C++ makefile for Sumi
# - platform-specific, project-independent stuff moved to Makefile.msvc, .ios, .unix
# - generates files in ./Release (default) or ./Debug (with DEBUG=1 passed to make)
# - while it is tempting to try to move generic code to a shared file, the complete make file
#   is part of a project and should be included with it
# useful ref: https://www.gnu.org/software/make/manual/html_node/Quick-Reference.html

TARGET = Sumi
# build application.cpp first since that contains impl. for single header libraries
SOURCES = \
  application.cpp \
  resources.cpp \
  basics.cpp \
  strokebuilder.cpp \
  strokesimplify.cpp \
  shape.cpp \
  shaperec.cpp \
  rulingregion.cpp \
  erasegeom.cpp \
  element.cpp \
  layers.cpp \
  page.cpp \
  syncundo.cpp \
  undopersist.cpp \
  crashjournal.cpp \
  pageextents.cpp \
  atomicfile.cpp \
  selection.cpp \
  smartscale.cpp \
  smartscalegesture.cpp \
  document.cpp \
  scribblemode.cpp \
  scribbleinput.cpp \
  scribbleview.cpp \
  nightmode.cpp \
  screenshot.cpp \
  cropshape.cpp \
  scribblearea.cpp \
  scribbledoc.cpp \
  scribblewidget.cpp \
  scribbleconfig.cpp \
  scribblesync.cpp \
  documentlist.cpp \
  tagstore.cpp \
  tagdoclist.cpp \
  searchfield.cpp \
  doclibrary.cpp \
  filepicker.cpp \
  notefulfile.cpp \
  notefulimport.cpp \
  sidebar.cpp \
  sidebartabs.cpp \
  topbar.cpp \
  rowdrag.cpp \
  tablist.cpp \
  editortabs.cpp \
  rulingdialog.cpp \
  themedialog.cpp \
  cover.cpp \
  newdocdialog.cpp \
  tagmenu.cpp \
  addpagemenu.cpp \
  scandialog.cpp \
  camera.cpp \
  cameradialog.cpp \
  configdialog.cpp \
  linkdialog.cpp \
  pentoolbar.cpp \
  widthpresets.cpp \
  syncdialog.cpp \
  touchwidgets.cpp \
  mainwindow.cpp \
  scribbleapp.cpp

SOURCES += \
  ../ugui/svggui.cpp \
  ../ugui/widgets.cpp \
  ../ugui/textedit.cpp \
  ../ugui/colorwidgets.cpp

SOURCES += \
  ../ulib/geom.cpp \
  ../ulib/homography.cpp \
  ../ulib/image.cpp \
  ../ulib/imageenhance.cpp \
  ../ulib/imagewarp.cpp \
  ../ulib/quaddetect.cpp \
  ../ulib/oklab.cpp \
  ../ulib/palettegen.cpp \
  ../ulib/path2d.cpp \
  ../ulib/painter.cpp \
  ../usvg/svgnode.cpp \
  ../usvg/svgstyleparser.cpp \
  ../usvg/svgparser.cpp \
  ../usvg/svgpainter.cpp \
  ../usvg/svgwriter.cpp \
  ../usvg/pdfwriter.cpp \
  ../usvg/cssparser.cpp \
  ../nanovgXC/src/nanovg.c \
  ../pugixml/src/pugixml.cpp

# image I/O; stb_image and stb_image_write are included inline in uvg/image.cpp
SOURCES += \
  ../miniz/miniz.c \
  ../miniz/miniz_tdef.c \
  ../miniz/miniz_tinfl.c \
  ../miniz/miniz_zip.c


# if source contains ../ paths, this should be the <current> directory; if ../../, <parent>/<current>; etc.
# - this ensures object files remain under build directory
TOPDIR = syncscribble

# -I and -isystem include paths
INC = . .. ../nanovgXC/src ../nanovgXC/glad
INCSYS = ../pugixml/src ../stb

MAJORVER := 3
MINORVER := 1
#HGREV := $(shell hg id -n)
GITREV := $(shell git rev-parse --short HEAD || wsl git rev-parse --short HEAD)
GITCOUNT := $(shell git rev-list --count HEAD || wsl git rev-list --count HEAD)
APPVERSION := $(MAJORVER).$(MINORVER).$(GITCOUNT)
# defines for pugixml config instead of forking whole repo; use external STB libs in nanovg
DEFS = PUGIXML_NO_XPATH PUGIXML_NO_EXCEPTIONS
DEFS += SCRIBBLE_REV_NUMBER="$(GITREV)"

# PDF import via MuPDF, compiled inline - see mupdf.mk.  Pass PDF_IMPORT=0 to build without it
# (smaller binary, "Import PDF" reports that the build has no PDF support).
PDF_IMPORT ?= 1
# pdfimport.cpp is always built; with PDF_IMPORT=0 its body compiles out and PdfImport::isAvailable()
# returns false, so callers don't need their own #ifdefs
SOURCES += pdfimport.cpp
ifneq ($(PDF_IMPORT),0)
  # by path, not bare name: ndk-build includes this Makefile by absolute path from android/app
  include $(dir $(lastword $(MAKEFILE_LIST)))mupdf.mk
endif


ifeq ($(OS),Windows_NT)
# Windows

SOURCES += \
  windows/winhelper.cpp \
  windows/camera_mf.cpp \
  windows/wintab/Utils.c \
  ../nanovgXC/glad/glad.c

RESOURCES = windows/resources.rc
INCSYS += ../SDL/include
DEFS += SCRIBBLE_TEST_PATH="\"$(CURDIR)/../scribbletest\""
DEFS += _USE_MATH_DEFINES UNICODE NOMINMAX FONS_WPATH

# only dependencies under this path will be tracked in .d files; note [\\] must be used for "\"
# ensure that no paths containing spaces are included
FWDSLASH := /
BACKSLASH_ESC := [\\]
DEPENDBASE ?= $(subst $(FWDSLASH),$(BACKSLASH_ESC),$(abspath ..))

# shell32 for ShellExecute; user32 for clipboard fns; libs below opengl32.lib needed only for static SDL,
#  except mf* (Media Foundation, for the camera in windows/camera_mf.cpp)
LIBS = \
  ws2_32.lib \
  shell32.lib \
  user32.lib \
  glu32.lib \
  opengl32.lib \
  gdi32.lib \
  winmm.lib \
  ole32.lib \
  oleaut32.lib \
  advapi32.lib \
  setupapi.lib \
  imm32.lib \
  version.lib \
  mfplat.lib \
  mf.lib \
  mfreadwrite.lib \
  mfuuid.lib

SDL_LIB ?= ../SDL/Release/SDL2.lib
LIBS += $(SDL_LIB)

FORCECPP = ../layout/layout.obj

# distribution package
MSIFILE = sumi-$(GITREV).msi
ZIPFILE = sumi-$(GITREV).zip
ZIPDIR = Sumi
DISTRES = \
  ..\scribbleres\fonts\Roboto-Regular.ttf \
  ..\scribbleres\fonts\DroidSansFallback.ttf \
  ..\scribbleres\fonts\Raleway-Bold.ttf \
  ..\scribbleres\fonts\Satoshi-Medium.otf \
  ..\scribbleres\Intro.svg
# installer
WXS = windows\InstallWrite.wxs

include Makefile.msvc

else ifneq ($(MACOS),)
# pass MACOS=1 to make to force macOS build (instead of default of iOS on mac)

APPDIR = Sumi.app
SOURCES += macos/macoshelper.m macos/camera_avf.m macos/camera_mac.cpp ../nanovgXC/glad/glad.c
INCSYS += ../SDL/include
DEFS += SCRIBBLE_TEST_PATH='"$(CURDIR)/../scribbletest"'
LIBS = ../SDL/MacRelease/libSDL2.a -liconv
FRAMEWORKS = CoreServices CoreGraphics IOKit Metal OpenGL AppKit CoreVideo Carbon AVFoundation CoreMedia
#AudioToolbox CoreAudio ForceFeedback
# copied to root of app bundle
INFOPLIST = macos/Info.plist
# copied to Resources/ in app bundle
DISTRES = \
  ../scribbleres/macos/write.icns \
  ../scribbleres/fonts/SanFranciscoDisplay-Regular.otf \
  ../scribbleres/fonts/DroidSansFallback.ttf \
  ../scribbleres/fonts/Raleway-Bold.ttf \
  ../scribbleres/fonts/Satoshi-Medium.otf \
  ../scribbleres/Intro.svg
# copied to root of dmg
DMGRES = ../scribbleres/macos/Readme.txt

include Makefile.mac

else ifneq ($(IOS)$(XPC_FLAGS),)
# iOS (XPC_FLAGS seems to be defined on macOS, but not reliably in a CI shell - pass IOS=1 there)

SOURCES += ios/ioshelper.m
DEFS += GLES_SILENCE_DEPRECATION
XIB = ios/LaunchView.xib
# app store now requires app icon be in an asset catalog
XCASSETS = ../scribbleres/Assets.xcassets
IOSRES = \
  ../scribbleres/fonts/SanFranciscoDisplay-Regular.otf \
  ../scribbleres/fonts/DroidSansFallback.ttf \
  ../scribbleres/fonts/Raleway-Bold.ttf \
  ../scribbleres/fonts/Satoshi-Medium.otf \
  ../scribbleres/Intro.svg
INFOPLIST = ios/Info.plist
IOS_MIN_VERSION ?= 15.0
PLISTENV = CURRENT_PROJECT_VERSION=$(GITCOUNT) MARKETING_VERSION=$(APPVERSION) IOS_MIN_VERSION=$(IOS_MIN_VERSION)

# Signing - nothing machine-specific lives here; pass these on the command line (CI does), e.g.
#   make IOS=1 DIST=adhoc DEBUG=0 IOS_TEAM_ID=ABCDE12345 IOS_SIGN_ID="Apple Distribution" \
#     IOS_PROFILE=sumi.mobileprovision ipa
# IOS_TEAM_ID is the 10 character Team ID from the Membership page of the developer account.
# IOS_SIGN_ID is anything `security find-identity -v -p codesigning` prints for the certificate.
# IOS_PROFILE must be issued for IOS_BUNDLE_ID: a development profile for DIST=0, an ad hoc (or
# App Store) one otherwise.  With IOS_SIGN_ID empty the app is built unsigned - to check that the
# build works, or to be signed later by a sideloading tool.
IOS_BUNDLE_ID ?= de.gipflig.sumi
IOS_TEAM_ID ?=
IOS_SIGN_ID ?=
IOS_PROFILE ?=
# entitlements are generated from ios/Sumi.app.xcent with the team and bundle id filled in
XCENT = ios/Sumi.app.xcent
PLISTENV += PRODUCT_BUNDLE_IDENTIFIER=$(IOS_BUNDLE_ID) TEAM_ID=$(IOS_TEAM_ID)

DIST ?= 0
ifeq ($(DIST), 0)
  APPDIR = Sumi.app
  # lets a debugger attach; only a development profile allows it
  PLISTENV += GET_TASK_ALLOW=true
else
  ifneq ($(DEBUG), 0)
    $(error DIST build requires DEBUG=0)
  endif
  APPDIR = Payload/Sumi.app
  PLISTENV += GET_TASK_ALLOW=false
endif

ifneq ($(IOS_SIGN_ID),)
  ifeq ($(IOS_TEAM_ID),)
    $(error signing (IOS_SIGN_ID) needs IOS_TEAM_ID)
  endif
  PROVISIONING_PROFILE = $(IOS_PROFILE)
  CODESIGN = /usr/bin/codesign --force --sign "$(IOS_SIGN_ID)" --timestamp=none
endif

INCSYS += ../SDL/include
FRAMEWORKS = AVFoundation GameController CoreMotion Foundation UIKit CoreGraphics OpenGLES QuartzCore CoreAudio AudioToolbox Metal StoreKit UniformTypeIdentifiers

SIM ?= 0
ifneq ($(SIM), 0)
  LIBS = ../SDL/SimDebug/libSDL2.a
else
  LIBS = ../SDL/Release/libSDL2.a
endif

IAP ?= 0
ifneq ($(IAP), 0)
  DEFS += SCRIBBLE_IAP
endif

# QT_HOST=1: the core as a static library for the Qt Quick host on iOS (sumi-qt/, docs/agent/qt-spike.md,
#  "iOS build") - `make IOS=1 QT_HOST=1 DEBUG=0 corelib` writes QtHostRelease/libsumicore.a.  ioshelper.m
#  stays in: the library path, the system pickers and the camera sheet are the ugui app's
QT_HOST ?= 0
ifneq ($(QT_HOST),0)
  DEFS += SUMI_QT_HOST=1
  SOURCES += qthost/qthost.cpp
endif

include Makefile.ios

ifneq ($(QT_HOST),0)
.PHONY: corelib
corelib: $(BUILDDIR)/libsumicore.a

# no main to rename (unlike Linux): on iOS SDL_main.h turns the core's main() into SDL_main, and the host's
#  link never pulls SDL's own main (SDL_uikit_main.o) since the host defines main
$(BUILDDIR)/libsumicore.a: $(OBJ)
	rm -f $@
	$(AR) -o $@ $^ $(ARFLAGS)
endif

else ifneq ($(BUILD_SHARED_LIBRARY),)
# Android
# Uses SDL 2.0.9 (branch write-android)
# ./start_gradle assembleRelease && cp app/build/outputs/apk/release/app-release.apk . && ./resignapk.sh app-release.apk ~/styluslabs.keystore && mv signed_app-release.apk write300.apk

# working dir is android/app apparently
ifneq ($(shell git -C ../../../SDL rev-parse --abbrev-ref HEAD),write-android)
  $(error Not on write-android branch!)
endif

LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)

SOURCES += android/androidhelper.cpp

# SDLActivity is hardcoded to load "libmain.so"
LOCAL_MODULE := main

ALL_INC := $(INC) $(INCSYS) ../SDL/include
LOCAL_C_INCLUDES := $(addprefix $(LOCAL_PATH)/, $(ALL_INC))

LOCAL_CFLAGS := $(addprefix -D, $(DEFS))
# Export only what is looked up by name: every exported dynamic symbol is a GC root, so otherwise
#  --gc-sections keeps all of MuPDF's ~3200 global functions whether reachable or not.  The two that
#  must stay exported are SDL_main (SDL's nativeRunMain dlsym()s it) and JNI_OnLoad (the JVM finds it;
#  it binds the jni* natives with RegisterNatives, so there are no Java_* exports).  Both are also
#  declared default-visibility by their headers (SDLMAIN_DECLSPEC in SDL_main.h on Android, JNIEXPORT
#  in jni.h).  -fvisibility=hidden hides our own code and lets the compiler call it directly; the
#  version script also hides FreeType's FT_* API (FT_EXPORT forces visibility("default")) and libc++
#  instantiations.  A new native looked up by name (Java_*, dlsym) must be added to libmain.map.
LOCAL_CFLAGS += -fvisibility=hidden
LOCAL_CPPFLAGS := -std=c++14 -Wno-unused -Wno-error=format-security -fvisibility-inlines-hidden
LOCAL_LDFLAGS := -Wl,--version-script=$(LOCAL_PATH)/android/libmain.map

LOCAL_SRC_FILES := $(addprefix $(LOCAL_PATH)/, $(SOURCES))
LOCAL_SHARED_LIBRARIES := SDL2
# libandroid needed for ANativeWindow_* fns
LOCAL_LDLIBS := -lGLESv3 -llog -ljnigraphics -landroid

include $(BUILD_SHARED_LIBRARY)

else ifneq ($(EMSDK),)
# Emscripten

SOURCES += wasm/wasmhelper.c
# SDL's write-wasm branch, built with `emconfigure ../configure && emmake make` in its build/ subdir;
#  SDL_DIR allows keeping it in a separate worktree so ../SDL can stay on the desktop branch
SDL_DIR ?= ../SDL
INCSYS += $(SDL_DIR)/include
#INCFILES = linux/force_glibc.h
DEFS += SCRIBBLE_TEST_PATH='"$(CURDIR)/../scribbletest"'
# MuPDF uses POSIX calls (fseeko, mkstemp, realpath, timegm) that --std=c99 hides, as on Linux
DEFS += _GNU_SOURCE
# the web build always renders in software (application.cpp), so no nanovg GL backend is linked
DEFS += NO_PAINTER_GL
DEBUG ?= 0
LIBS = $(SDL_DIR)/build/build/.libs/libSDL2.a  $(SDL_DIR)/build/build/.libs/libSDL2main.a
INC += wasm

include Makefile.wasm

# full-window canvas with Safari's own gestures switched off; after the include, which assigns LDFLAGS
LDFLAGS += --shell-file wasm/shell.html
# relink when the page changes; not a prerequisite of $(TGT) itself, whose recipe links all of $^
$(OBJDIR)/wasm/wasmhelper.o: wasm/shell.html

# no filesystem to load the UI font from, so resources.cpp embeds it; xxd -i names the array after the
#  file, which is why it runs in the font's own directory
wasm/Roboto-Regular.c: ../scribbleres/fonts/Roboto-Regular.ttf
	cd ../scribbleres/fonts && xxd -i Roboto-Regular.ttf > $(CURDIR)/$@
$(OBJDIR)/resources.o: wasm/Roboto-Regular.c

else

SOURCES += linux/linuxtablet.c linux/sdl3input.cpp linux/camera_v4l2.cpp ../nanovgXC/glad/glad.c
DEFS += SCRIBBLE_TEST_PATH='"$(CURDIR)/../scribbletest"'
DEBUG ?= 0
# BENCH=1: an optimized (Release flags) build with the in-app test modes compiled in, in Bench/.  A plain
#  Release build has none (basics.h defines SCRIBBLE_TEST only without NDEBUG), so `--perftest` and
#  `--benchtest` do nothing there.  This is what tools/perf-bench.sh runs by default.
BENCH ?= 0
ifneq ($(BENCH),0)
  DEFS += SCRIBBLE_TEST=1
  BUILDDIR ?= Bench
endif
USE_SYSTEM_SDL ?= 0
ifneq ($(USE_SYSTEM_SDL),0)
  # Linux - pass `USE_SYSTEM_SDL=1` to use the system SDL2 (via pkg-config Makefile.unix)
  PKGS += sdl2
else
  # Linux - uses SDL 2.0.10 (branch write-linux); see scribbleres/SDL-Makefile.unix
  INCSYS += ../SDL/Release/include
  # `pkg-config --cflags sdl2` supplies this on the system-SDL path; MuPDF's C sources (built with
  #  --std=c99) need it for POSIX declarations such as mkstemp, so supply it here too
  DEFS += _GNU_SOURCE
  #INCFILES = ../scribbleres/force_link_glibc_2.14.h  -- doesn't work anymore, build in chroot instead
  ifneq ($(DEBUG), 0)
    LIBS = ../SDL/Debug/libSDL2d.a
  else
    # use $(BUILDDIR) to support Release and LinuxRel (a BENCH=1 build links the Release SDL)
    LIBS = ../SDL/$(if $(filter-out 0,$(BENCH)),Release,$(BUILDDIR))/libSDL2.a
  endif
endif

# must use this instead of just -lpthread so the defines needed by force_glibc.h are created
CFLAGS = -pthread
# X11 and Xi needed for linuxtablet.c
LIBS += -pthread -ldl -lX11 -lXi

# distribution package
TGZ = write$(GITCOUNT).tar.gz
DISTRES = \
  ../scribbleres/fonts/Roboto-Regular.ttf \
  ../scribbleres/fonts/DroidSansFallback.ttf \
  ../scribbleres/fonts/Raleway-Bold.ttf \
  ../scribbleres/fonts/Satoshi-Medium.otf \
  ../scribbleres/Intro.svg \
  ../scribbleres/linux/Sumi.desktop \
  ../scribbleres/linux/Sumi144x144.png \
  ../scribbleres/linux/setup.sh \
  ../scribbleres/linux/INSTALL

# QT_HOST=1: the core as a static library for the Qt Quick host (sumi-qt/, docs/agent/qt-spike.md) -
#  `make QT_HOST=1 corelib` writes QtHost/libsumicore.a (QtHostDebug/ with DEBUG=1)
QT_HOST ?= 0
ifneq ($(QT_HOST),0)
  DEFS += SUMI_QT_HOST=1
  SOURCES += qthost/qthost.cpp
  # plain objects: an LTO archive needs gcc-ar and would hide main from objcopy; and the host's own link
  #  does not pull in the sanitizer runtimes
  LTO ?= 0
  SANITIZE ?= 0
  ifneq ($(DEBUG),0)
    BUILDDIR ?= QtHostDebug
  else
    BUILDDIR ?= QtHost
  endif
endif

include Makefile.unix

ifneq ($(QT_HOST),0)
.PHONY: corelib
corelib: $(BUILDDIR)/libsumicore.a

# linuxtablet.c holds the Linux main() that calls SDL_main(); the host brings its own, so rename it here
$(BUILDDIR)/libsumicore.a: $(OBJ)
	rm -f $@
	ar rcs $@ $^
	objcopy --redefine-sym main=sumi_sdl_main_unused $@

# With PDF_IMPORT=1 (the default) MuPDF's objects are part of $(OBJ), so they land in this same archive
#  and the host links them like any other core object (sumi-qt/CMakeLists.txt adds --gc-sections and
#  hides the archive's symbols).  pdfimport.o is the one object whose body depends on PDF_IMPORT
#  (SCRIBBLE_PDF), and make does not track defines: switching PDF_IMPORT in the same build dir would keep
#  the old one.  A stamp named after the setting forces it to be rebuilt.
PDF_IMPORT_STAMP := $(BUILDDIR)/pdfimport-$(PDF_IMPORT).stamp
$(OBJDIR)/pdfimport.o: $(PDF_IMPORT_STAMP)
$(PDF_IMPORT_STAMP):
	mkdir -p $(BUILDDIR)
	rm -f $(BUILDDIR)/pdfimport-*.stamp
	touch $@
endif

# chroot build enviroment for Linux releases (.symver trick is no longer viable):

# - jessie g++ doesn't support c++14, use next release (stretch) - see https://wiki.debian.org/DebianReleases
# chroot setup:
# sudo debootstrap --variant=buildd bullseye build-chroot http://deb.debian.org/debian/
# sudo chroot build-chroot/ /bin/bash
# apt-get install --no-install-recommends git mercurial libx11-dev libxcb1-dev libudev-dev libdbus-1-dev libibus-1.0-dev libxcursor-dev libxinerama-dev libxi-dev libxrandr-dev libxss-dev libxxf86vm-dev libgl1-mesa-dev libegl1-mesa-dev
# mkdir -p /home/mwhite/styluslabs
# apt-get clean
# rm -r /usr/share/locale/*
# rm -r /usr/share/doc/*

endif

# Dead code stripping.  Only a small slice of MuPDF is reachable from pdfimport.cpp (open document,
# count pages, render page), but it arrives as ~310 objects containing a whole PDF *writer*, text
# extraction, subsetting, signatures, forms and a dozen output formats.  Splitting every function
# and data object into its own section lets the linker drop what nothing references.
# This has to come *after* the platform include: Makefile.mac/.ios/.wasm/.msvc assign CFLAGS with
# `=` rather than `+=`, so anything set earlier (e.g. from mupdf.mk) would be discarded.  Appending
# here is fine because make expands recipe variables when the rule runs, not when it is read.
ifneq ($(PDF_IMPORT),0)
ifeq ($(OS),Windows_NT)
  # release already links with /OPT:REF /OPT:ICF (Makefile.msvc); /O2 implies /Gy, so only add /Gw
  CFLAGS += /Gw
else ifneq ($(BUILD_SHARED_LIBRARY),)
  # ndk-build already compiles with -ffunction-sections and links release with --gc-sections
else
  CFLAGS += -ffunction-sections -fdata-sections
  ifneq ($(MACOS)$(IOS)$(XPC_FLAGS),)
    LDFLAGS += -Wl,-dead_strip
  else
    LDFLAGS += -Wl,--gc-sections
  endif
endif

# Optimize MuPDF for size rather than speed.  It is a decoder that runs once per page at import
# time, never in the drawing or input path, so -Os costs nothing that matters here.  These are
# target-specific variables, so they apply only to MuPDF's objects - Write's own code stays -O2.
# (OBJDIR is defined by the platform fragment, hence this living after the include too.)
MUPDF_REL_SRC := $(call mupdf_rel,$(MUPDF_SRC))
ifeq ($(OS),Windows_NT)
$(patsubst %,$(OBJDIR)/%.obj,$(basename $(MUPDF_REL_SRC))): CFLAGS += /O1
else ifeq ($(BUILD_SHARED_LIBRARY),)
$(patsubst %,$(OBJDIR)/%.o,$(basename $(MUPDF_REL_SRC))): CFLAGS += -Os
# With FZ_ENABLE_JPX=0, load-jpx.c compiles a stub fz_load_jpx_info() that lacks the declared
# `defcs` parameter (upstream bug; the stub only throws and JPX is disabled).  LTO sees both
# declarations and warns -Wlto-type-mismatch, so keep this one object out of LTO instead of
# carrying a local patch in the mupdf submodule (CI clones mupdf from upstream).
$(filter %/load-jpx.o,$(patsubst %,$(OBJDIR)/%.o,$(basename $(MUPDF_REL_SRC)))): CFLAGS += -fno-lto
endif
endif

# -O3 for ulib/image.cpp only: it compiles stb_image_write, whose PNG filter loop
# (stbiw__encode_png_line, run for every PDF page image and thumbnail) GCC vectorizes only at -O3.
# Measured: that function 3.76G -> 0.97G instructions over benchtest, PDF import CPU -4.5%; output is
# byte-identical (integer code, and -O3 enables no fast-math).  Tried on nanovg.c too: no gain, so not.
# Release only - a target-specific -O3 would otherwise override a debug build's -O0.  MSVC's /O2 is
# already its maximum, and ndk-build has no per-object flags here.
ifeq ($(DEBUG),0)
ifneq ($(OS),Windows_NT)
ifeq ($(BUILD_SHARED_LIBRARY),)
$(OBJDIR)/../ulib/image.o: CFLAGS += -O3
endif
endif
endif

# MuPDF (used for PDF import) lives in a submodule that has submodules of its own, most of which -
# tesseract, leptonica, curl, zxing - we do not build.  A plain `git clone --recurse-submodules`
# would fetch all of them, so init just the ones mupdf.mk actually compiles:
.PHONY: mupdf-submodules
mupdf-submodules:
	git -C .. submodule update --init --checkout mupdf
	git -C ../mupdf submodule update --init --depth 1 \
	  thirdparty/freetype thirdparty/libjpeg thirdparty/zlib thirdparty/jbig2dec thirdparty/mujs
