pragma Singleton
import QtQuick

// The Qt UI's design tokens.  Every color is a ugui/theme.cpp variable, named beside it, so the Qt UI and
//  the ugui UI share one palette while both exist; the property name is the Material 3 role it plays here.
//  No color is invented in QML: a role with no theme.cpp variable gets one added there first.
//  M3's "on-" roles are named icon*, since a QML property called on<Name> is read as a signal handler.
// Shapes, sizes and motion are Hiki's floating toolbar (Hiki: hiki/docs/ui-formatting-bar.md,
//  editor/FormattingBar.kt): M3 Expressive floating toolbars, 48 high instead of 64, joined like a split
//  button where they meet.
QtObject {
    // uiTheme 2 in the core; the dark theme (uiTheme 1) is the default
    property bool light: false

    // --- color roles (theme.cpp: svg.window / svg.window.light) ---
    readonly property color toolbarContainer: light ? "#FFFFFF" : "#2A2A2A"   // --floating-bg
    readonly property color iconOnToolbar: light ? "#303030" : "#CDCDCD"      // --icon (content and state layer)
    readonly property color selectedContainer: "#2EA3CF"                       // --checked (accent)
    readonly property color iconOnSelected: "#FFFFFF"                          // --on-checked
    readonly property color swatchOutline: light ? "#CCCCCC" : "#444444"       // --floating-outline
    readonly property color canvas: light ? "#BBBBBB" : "#333333"              // --canvas
    // elevation: the selection popup's floating shadow (.menu.sel-popup: 0 3px 8px rgba(0,0,0,0.45))
    readonly property color shadow: Qt.rgba(0, 0, 0, 0.45)
    readonly property int shadowOffsetY: 3
    readonly property int shadowBlur: 8

    // --- state layers (flat, no ripple) ---
    readonly property real hoverStateOpacity: 0.08
    readonly property real pressedStateOpacity: 0.10
    readonly property real disabledContentOpacity: 0.38

    // --- floating toolbar ---
    readonly property int toolbarHeight: 48        // M3 says 64; Hiki's deliberate 48
    readonly property int toolbarPaddingH: 8       // leading and trailing space (M3)
    readonly property int toolbarPaddingV: 4       // (toolbarHeight - buttonSize) / 2
    readonly property int toolbarMargin: 24        // from the window edge
    readonly property int buttonSpacing: 4         // between items in one toolbar (M3)
    readonly property int segmentGap: 2            // where two toolbars meet, side by side or stacked
    readonly property int innerCorner: 8           // corners facing the neighbouring toolbar
    readonly property int innerCornerHovered: 12   // ... while the toolbar is hovered

    // --- toolbar buttons: no container, a round fill when selected ---
    readonly property int buttonSize: 40
    readonly property int iconSize: 20
    readonly property int pressWidening: 12        // a pressed button springs this much wider
    readonly property int pressedCorner: 14        // ... its corners from round (20) to 14
    readonly property int minSpringMs: 120         // a quick tap still shows the spring
    readonly property int swatchSize: 24           // a color dot in its 40 button

    // --- motion (M3 Expressive fast spatial spring; effects as short tweens) ---
    readonly property real spatialSpring: 5.0      // SpringAnimation.spring
    readonly property real spatialDamping: 0.32    // below critical: the slight overshoot of the expressive scheme
    readonly property int effectsDuration: 150     // color, opacity
}
