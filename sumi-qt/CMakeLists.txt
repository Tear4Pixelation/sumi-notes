# Sumi on Qt Quick - the spike (docs/agent/qt-spike.md).
# The C++ core is built by syncscribble's Makefile as a static library first:
#   cd syncscribble && make QT_HOST=1 DEBUG=1 USE_SYSTEM_SDL=1 PDF_IMPORT=0 corelib
# then this project links it:
#   cmake -S sumi-qt -B sumi-qt/build && cmake --build sumi-qt/build
# (agents run both through Hashiru's run_job)
cmake_minimum_required(VERSION 3.21)
project(SumiQt LANGUAGES C CXX)
# iOS: ios/iosplatform.mm (UIKit safe area, window controls, status bar appearance)
if(IOS)
  enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.7 REQUIRED COMPONENTS Gui Quick Svg)
if(NOT IOS)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL2 REQUIRED sdl2)
endif()
qt_standard_project_setup(REQUIRES 6.7)

set(SUMI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
if(IOS)
  # iOS (docs/agent/qt-spike.md, "iOS build"): the core from `make IOS=1 QT_HOST=1 DEBUG=0 corelib`, SDL from
  #  `make -f ../scribbleres/SDL-Makefile.ios` on SDL's write-mac branch
  set(SUMI_CORE_LIB "${SUMI_ROOT}/syncscribble/QtHostRelease/libsumicore.a" CACHE FILEPATH
      "The core library (make IOS=1 QT_HOST=1 corelib)")
  set(SUMI_SDL_LIB "${SUMI_ROOT}/SDL/Release/libSDL2.a" CACHE FILEPATH "SDL for iOS (SDL-Makefile.ios)")
else()
  set(SUMI_CORE_LIB "${SUMI_ROOT}/syncscribble/QtHostDebug/libsumicore.a" CACHE FILEPATH
      "The core library (make QT_HOST=1 corelib)")
endif()

# Material color roles: Google's material-color-utilities (submodule), C++ port - the scheme code and what
#  it needs (temperature, and the quantizer's lab.cc for LabFromInt).  Its includes are "cpp/...", so the
#  include root is the submodule.  utils.cc includes abseil for one function (HexFromArgb); absl-shim/
#  provides just that, so no platform needs abseil.
set(MCU_DIR "${SUMI_ROOT}/material-color-utilities")
file(GLOB MCU_SOURCES
  "${MCU_DIR}/cpp/cam/*.cc" "${MCU_DIR}/cpp/contrast/*.cc" "${MCU_DIR}/cpp/dislike/*.cc"
  "${MCU_DIR}/cpp/dynamiccolor/*.cc" "${MCU_DIR}/cpp/palettes/*.cc" "${MCU_DIR}/cpp/scheme/*.cc"
  "${MCU_DIR}/cpp/temperature/*.cc" "${MCU_DIR}/cpp/quantize/lab.cc"
  "${MCU_DIR}/cpp/utils/*.cc")
list(FILTER MCU_SOURCES EXCLUDE REGEX "_test\\.cc$")
# plus Sumi's Qt-free layer on it: the role list, and the 2025 color spec the C++ port lacks
#  (docs/agent/material-colors.md)
add_library(materialcolor STATIC ${MCU_SOURCES} materialroles.cpp colorspec2025.cpp)
target_include_directories(materialcolor PUBLIC "${MCU_DIR}")
target_include_directories(materialcolor PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/absl-shim")
# temperature_cache.h uses std::optional without including <optional> (upstream; it compiles there by
#  luck of include order), so it is force-included rather than patching the submodule
target_compile_options(materialcolor PRIVATE -include optional)

qt_add_executable(SumiQt
  main.cpp
  sumicanvas.h sumicanvas.cpp
  sumipane.h sumipane.cpp
  coreaction.h coreaction.cpp
  iconprovider.h iconprovider.cpp
  thumbnailprovider.h thumbnailprovider.cpp
  paperprovider.h paperprovider.cpp
  cropprovider.h cropprovider.cpp
  scanprovider.h scanprovider.cpp
  pageprovider.h pageprovider.cpp
  materialcolors.h materialcolors.cpp
  touchtest.h touchtest.cpp
  haptics.h haptics.cpp
)
# synthetic touch input for the agent display (touchtest.h), left out of a Release build
#  (GuiPrivate: QWindowSystemInterface::registerInputDevice for its stylus device; skipped without it)
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT IOS)
  find_package(Qt6 QUIET COMPONENTS GuiPrivate)
  if(TARGET Qt6::GuiPrivate)
    target_compile_definitions(SumiQt PRIVATE SUMI_TOUCHTEST=1)
    target_link_libraries(SumiQt PRIVATE Qt6::GuiPrivate)
  endif()
endif()

set_source_files_properties(qml/Tokens.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(qml/Tooltips.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(SumiQt
  URI Sumi
  VERSION 1.0
  QML_FILES
    qml/Main.qml
    qml/Tokens.qml
    qml/FloatingToolbar.qml
    qml/ToolbarSegment.qml
    qml/BarButton.qml
    qml/Icon.qml
    qml/IconButton.qml
    qml/TopBar.qml
    qml/Sidebar.qml
    qml/SidebarRow.qml
    qml/TextDialog.qml
    qml/PaneCorners.qml
    qml/SplitPanes.qml
    qml/DocumentWindow.qml
    qml/ScrollerOverlay.qml
    qml/SettingsDialog.qml
    qml/SettingsCatalog.js
    qml/SettingRow.qml
    qml/SettingSwitch.qml
    qml/HomeScreen.qml
    qml/ConfirmDialog.qml
    qml/MessageDialog.qml
    qml/ProgressDialog.qml
    qml/PageNumberDialog.qml
    qml/DialogButton.qml
    qml/FabMenu.qml
    qml/FabMenuItems.qml
    qml/SplitFab.qml
    qml/MotionSpring.qml
    qml/DocumentCard.qml
    qml/TabChip.qml
    qml/MenuPopup.qml
    qml/MenuGroup.qml
    qml/MenuSurface.qml
    qml/MenuItemDelegate.qml
    qml/OptionsRow.qml
    qml/QuickSettingsMenu.qml
    qml/SelectionBar.qml
    qml/ShapeBar.qml
    qml/RegionPanel.qml
    qml/RegionLineMarks.qml
    qml/HistoryPanel.qml
    qml/HistoryButton.qml
    qml/ModalDrawer.qml
    qml/Snackbar.qml
    qml/FitHint.qml
    qml/Tooltips.qml
    qml/TooltipHover.qml
    qml/PlainTooltip.qml
    qml/RichTooltip.qml
    qml/HelpPopup.qml
    qml/HighlighterOpacityControl.qml
    qml/InputDiagnostics.qml
    qml/NavigationBar.qml
    qml/EditorMenus.qml
    qml/PaperChooser.qml
    qml/PaperTile.qml
    qml/FormRow.qml
    qml/SwitchRow.qml
    qml/NumberField.qml
    qml/HostDialogs.qml
    qml/ConvertSubpageDialog.qml
    qml/ImportMenu.qml
    qml/PageSetupDialog.qml
    qml/MarginDialog.qml
    qml/ThemeDialog.qml
    qml/CreateNotebookDialog.qml
    qml/PickerPopup.qml
    qml/CoverPicker.qml
    qml/MenuSearchField.qml
    qml/MenuCheckRow.qml
    qml/TagMenu.qml
    qml/PageTagMenu.qml
    qml/CropDialog.qml
    qml/ScanDialog.qml
    qml/CameraDialog.qml
    qml/LinkDialog.qml
    qml/TextFieldRow.qml
    qml/TextCaret.qml
    qml/WhiteboardDialog.qml
    qml/WhiteboardInfoDialog.qml
    qml/WaitDialog.qml
    qml/CoreFilePicker.qml
    qml/FileNameHint.qml
    qml/ToolbarSlider.qml
    qml/PagesView.qml
    qml/TabsView.qml
    qml/PageThumbnail.qml
    qml/PageSelectBar.qml
    qml/PagesController.qml
    qml/MenuPanel.qml
    qml/MenuSegment.qml
    qml/MenuFieldSegment.qml
    qml/StepperField.qml
    qml/ColorSlider.qml
    qml/ColorMenu.qml
    qml/PenWidthMenu.qml
    qml/PenOptionsMenu.qml
    qml/ToolSettingsMenu.qml
    qml/MenuChoiceButton.qml
    qml/Symbols.js
)

target_include_directories(SumiQt PRIVATE "${SUMI_ROOT}/syncscribble/qthost")

if(IOS)
  # bundle, Info.plist, resources, frameworks: docs/agent/qt-spike.md, "iOS build"
  include("${CMAKE_CURRENT_SOURCE_DIR}/ios/ios.cmake")
else()

# icons are read from the source tree for now (a real build embeds them); sumiResourcePath() in iconprovider.cpp
target_compile_definitions(SumiQt PRIVATE SUMI_ICON_DIR="${SUMI_ROOT}/scribbleres/icons"
    SUMI_FONT_DIR="${SUMI_ROOT}/scribbleres/fonts"
    SUMI_QT_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fonts")
# the help document beside the executable, where ScribbleApp::openHelp looks for it (appDir, SDL's base
#  path); the ugui build's Makefile copies it the same way
configure_file("${SUMI_ROOT}/scribbleres/Intro.svg" "${CMAKE_CURRENT_BINARY_DIR}/Intro.svg" COPYONLY)

target_link_libraries(SumiQt PRIVATE
  Qt6::Gui Qt6::Quick Qt6::Svg
  materialcolor
  "${SUMI_CORE_LIB}"
  ${SDL2_LIBRARIES}
  X11 Xi dl pthread
)
# A core built with PDF_IMPORT=1 (the default) has MuPDF in the same archive, and with it static copies of
#  FreeType, libjpeg and zlib.  Qt loads the shared ones (fonts, the JPEG plugin, compression), and an
#  executable exports any symbol a shared library on the link line refers to - so FT_*, jpeg_* (libjpeg 9,
#  not Qt's libjpeg-turbo ABI) and zlib's would interpose Qt's.  --exclude-libs keeps every symbol of the
#  core archive out of the dynamic table.  --gc-sections drops the parts of MuPDF nothing reaches (the core
#  is compiled with -ffunction-sections -fdata-sections; docs/agent/pdf-import.md).
target_link_options(SumiQt PRIVATE "LINKER:--exclude-libs,libsumicore.a" "LINKER:--gc-sections")

endif()
