# iOS part of sumi-qt/CMakeLists.txt (docs/agent/qt-spike.md, "iOS build").  Configured with Qt's iOS toolchain
#  and the Xcode generator by .github/workflows/ios-qt.yml:
#    qt-cmake -S sumi-qt -B build-ios -G Xcode -DSUMI_VERSION=3.1.N -DSUMI_BUILD_NUMBER=N
#    cmake --build build-ios --config Release -- -sdk iphoneos CODE_SIGNING_ALLOWED=NO
#  Signing is done afterwards on the .app (as syncscribble/Makefile.ios does), not by Xcode.
#
# Same app as the ugui iOS build (syncscribble/ios/Info.plist): bundle id de.gipflig.sumi, so it shares that
#  app's data container - its config (Library/write.xml) and its library (Documents/Sumi/).

set(SUMI_IOS_BUNDLE_ID "de.gipflig.sumi" CACHE STRING "iOS bundle id - the ugui app's, so the data container is shared")
set(SUMI_VERSION "3.1.0" CACHE STRING "CFBundleShortVersionString")
set(SUMI_BUILD_NUMBER "0" CACHE STRING "CFBundleVersion (git rev-list --count HEAD)")

set(SUMI_IOS_RESOURCES
  "${SUMI_ROOT}/scribbleres/Assets.xcassets"
  "${SUMI_ROOT}/syncscribble/ios/LaunchView.xib"
)
target_sources(SumiQt PRIVATE ${SUMI_IOS_RESOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/ios/iosplatform.mm")

set_target_properties(SumiQt PROPERTIES
  OUTPUT_NAME Sumi
  MACOSX_BUNDLE TRUE
  MACOSX_BUNDLE_GUI_IDENTIFIER "${SUMI_IOS_BUNDLE_ID}"
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist"
  RESOURCE "${SUMI_IOS_RESOURCES}"
  XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${SUMI_IOS_BUNDLE_ID}"
  XCODE_ATTRIBUTE_MARKETING_VERSION "${SUMI_VERSION}"
  XCODE_ATTRIBUTE_CURRENT_PROJECT_VERSION "${SUMI_BUILD_NUMBER}"
  XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
  XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon"
  XCODE_ATTRIBUTE_PRODUCT_NAME "Sumi"
  XCODE_ATTRIBUTE_EXECUTABLE_NAME "Sumi"
  XCODE_ATTRIBUTE_DEAD_CODE_STRIPPING "YES"
  # debug symbols for crash logs (docs/agent/ios-build.md, "Crash logs and symbols")
  XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "dwarf-with-dsym"
  XCODE_ATTRIBUTE_GCC_GENERATE_DEBUGGING_SYMBOLS "YES"
  XCODE_ATTRIBUTE_ENABLE_BITCODE "NO"
)

# sumiResourcePath() (iconprovider.cpp) reads from the bundle
target_compile_definitions(SumiQt PRIVATE SUMI_BUNDLED_RESOURCES=1)

# No Qt image format plugins: every image the UI shows comes decoded from the core (image providers), and Qt's
#  bundled libjpeg would meet MuPDF's libjpeg 9 (same jpeg_* names, other ABI) in one static link
qt_import_plugins(SumiQt EXCLUDE_BY_TYPE imageformats)

target_link_libraries(SumiQt PRIVATE
  Qt6::Gui Qt6::Quick Qt6::Svg
  materialcolor
  "${SUMI_CORE_LIB}"
  "${SUMI_SDL_LIB}"
  # the ugui iOS build's FRAMEWORKS (syncscribble/Makefile): SDL's UIKit backend and ioshelper.m need them
  "-framework AVFoundation" "-framework GameController" "-framework CoreMotion" "-framework Foundation"
  "-framework UIKit" "-framework CoreGraphics" "-framework OpenGLES" "-framework QuartzCore"
  "-framework CoreAudio" "-framework AudioToolbox" "-framework Metal" "-framework StoreKit"
  "-framework UniformTypeIdentifiers"
)

# What the core loads from appDir (SDL_GetBasePath(): the bundle's top) - the same files the ugui app's
#  IOSRES copies - plus the Qt UI's icons and fonts.  Copied after the link, before the workflow signs the app.
set(SUMI_CORE_BUNDLE_FILES
  "${SUMI_ROOT}/scribbleres/fonts/SanFranciscoDisplay-Regular.otf"
  "${SUMI_ROOT}/scribbleres/fonts/DroidSansFallback.ttf"
  "${SUMI_ROOT}/scribbleres/fonts/Raleway-Bold.ttf"
  "${SUMI_ROOT}/scribbleres/fonts/Satoshi-Medium.otf"
  "${SUMI_ROOT}/scribbleres/Intro.svg"
)
add_custom_command(TARGET SumiQt POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy ${SUMI_CORE_BUNDLE_FILES} "$<TARGET_BUNDLE_DIR:SumiQt>/"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${SUMI_ROOT}/scribbleres/icons" "$<TARGET_BUNDLE_DIR:SumiQt>/icons"
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:SumiQt>/qtfonts"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/fonts/MaterialSymbolsSumi.ttf"
      "${CMAKE_CURRENT_SOURCE_DIR}/fonts/Satoshi-Variable.ttf" "$<TARGET_BUNDLE_DIR:SumiQt>/qtfonts/"
  # no VERBATIM: with Xcode the bundle path holds ${EFFECTIVE_PLATFORM_NAME}, which the script's shell must expand
)
