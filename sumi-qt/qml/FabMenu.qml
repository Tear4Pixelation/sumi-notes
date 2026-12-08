import QtQuick
import QtQuick.Effects
import Sumi

// M3 Expressive FAB menu (Material 3 Expressive, May 2025), after androidx compose material3
//  FloatingActionButtonMenu.kt + ToggleFloatingActionButton and FabMenuBaselineTokens:
//  - The button is a toggle FAB.  One "checked" progress (fastSpatial spring) carries it from the FAB
//    (56, corners 16, primary container, a 24 "+") to the close button (56 circle, primary, a 20 "x");
//    the glyph swaps at half way.  Elevation 3 throughout.
//  - The items stand above it, 8 apart from it and 4 from each other, aligned to its end edge: pills 56
//    tall (at least 56 wide), primary container, NO elevation, 24 padding at each end, a 24 icon,
//    8 gap, titleMedium label.
//  - Opening, a count of revealed items springs up (slowEffects), so they appear one by one from the
//    button upwards; closing, it springs back down.  Each item, revealed, grows in width from the end
//    edge (fastSpatial, so it overshoots a little) with its content pinned to that edge, and fades in
//    (fastEffects).
// An item closes the menu and runs.  A press anywhere else in `parent`, or Escape, closes it.
// items: [{text, icon, onTriggered, enabled}], top first.
Item {
    id: fabMenu

    property var items: []
    property bool open: false

    anchors.fill: parent

    function lerp(from, to, fraction) { return from + (to - from) * fraction }
    // Compose's lerp(Color) clamps the fraction, so an overshooting spring does not overshoot the color
    function lerpColor(from, to, fraction) {
        const clamped = Math.max(0, Math.min(1, fraction))
        return Qt.rgba(lerp(from.r, to.r, clamped), lerp(from.g, to.g, clamped), lerp(from.b, to.b, clamped),
                       lerp(from.a, to.a, clamped))
    }

    MotionSpring {
        id: checked
        target: fabMenu.open ? 1 : 0
        stiffness: Tokens.fastSpatialStiffness
        dampingRatio: Tokens.fastSpatialDamping
    }

    // a press outside closes; only while open
    MouseArea {
        anchors.fill: parent
        enabled: fabMenu.open
        onPressed: fabMenu.open = false
    }

    FabMenuItems {
        anchors.right: button.right
        anchors.bottom: button.top
        anchors.bottomMargin: Tokens.fabMenuToButton
        items: fabMenu.items
        open: fabMenu.open
        onCloseRequested: fabMenu.open = false
    }

    // the toggle FAB
    Item {
        id: button
        readonly property real progress: checked.value
        readonly property real side: fabMenu.lerp(Tokens.fabSize, Tokens.fabMenuCloseSize, progress)
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Tokens.fabMargin
        width: side
        height: side

        Rectangle {
            id: buttonShape
            anchors.fill: parent
            radius: Math.min(height / 2, fabMenu.lerp(Tokens.fabCorner, Tokens.fabMenuCloseSize / 2, button.progress))
            color: fabMenu.lerpColor(Tokens.fab, Tokens.fabClose, button.progress)
            layer.enabled: true
            layer.effect: MultiEffect {
                shadowEnabled: true
                shadowColor: Tokens.shadow
                shadowVerticalOffset: Tokens.shadowOffsetY
                shadowBlur: 1.0
                blurMax: Tokens.shadowBlur
            }
        }
        Rectangle {
            anchors.fill: parent
            radius: buttonShape.radius
            color: fabMenu.lerpColor(Tokens.textOnFab, Tokens.textOnFabClose, button.progress)
            opacity: buttonMouse.pressed ? Tokens.pressedStateOpacity : buttonMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        // "+" until half way, then "x" (the Compose sample's derivedStateOf on checkedProgress > 0.5)
        Icon {
            anchors.centerIn: parent
            name: button.progress > 0.5 ? "ic_menu_cancel" : "ic_menu_plus"
            size: Math.round(fabMenu.lerp(Tokens.fabIconSize, Tokens.fabMenuCloseIconSize, button.progress))
            color: fabMenu.lerpColor(Tokens.textOnFab, Tokens.textOnFabClose, button.progress)
        }
        MouseArea {
            id: buttonMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: fabMenu.open = !fabMenu.open
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: fabMenu.open
        onActivated: fabMenu.open = false
    }
}
