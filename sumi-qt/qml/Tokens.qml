pragma Singleton
import QtQuick
import Sumi

// The Qt UI's design tokens.  Colors are Material 3 roles only, generated from a seed by MaterialColors
//  (material-color-utilities, 2021 color spec); a component token here names the role it takes, never a
//  hex value.  Moving to the 2025 spec changes the generated values, not these names.
// Shapes, sizes and motion are Hiki's floating toolbar (Hiki: hiki/docs/ui-formatting-bar.md,
//  editor/FormattingBar.kt): M3 Expressive floating toolbars, 48 high instead of 64, joined like
//  segmented buttons where they meet.
QtObject {
    // Hiki's two color styles for toolbars and menus: vibrant (default) and standard
    property bool vibrant: true

    // --- color roles: toolbar and its menus share one style (Hiki, user decision 2026-11-14) ---
    readonly property color toolbarContainer: vibrant ? MaterialColors.tertiaryContainer : MaterialColors.surfaceContainerLow
    readonly property color iconOnToolbar: vibrant ? MaterialColors.onTertiaryContainer : MaterialColors.onSurface  // content and state layer
    readonly property color selectedContainer: vibrant ? MaterialColors.tertiary : MaterialColors.tertiaryContainer
    readonly property color iconOnSelected: vibrant ? MaterialColors.onTertiary : MaterialColors.onTertiaryContainer
    readonly property color swatchOutline: MaterialColors.outlineVariant
    readonly property color canvas: MaterialColors.surfaceDim  // behind the pages, where the core does not draw
    // elevation level 3 (Hiki: shadow 6 dp): the shadow role, at the selection popup's softness
    readonly property color shadow: Qt.alpha(MaterialColors.shadow, 0.45)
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
