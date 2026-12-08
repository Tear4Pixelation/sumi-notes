import QtQuick
import QtQuick.Window
import Sumi

// A floating toolbar button (Hiki's BarButton): no container, a flat round state layer, a round fill in the
//  selected colors when selected.  Pressing springs it pressWidening wider (corners round -> pressedCorner),
//  held at least minSpringMs so a quick tap still shows it; the toolbar grows with it.
// Shows an icon from scribbleres/icons, a color dot (swatch, quick settings), or a thickness preset as a bar
//  of lineWidth (quick settings).
Item {
    id: button

    property string icon: ""
    property color swatch: "transparent"
    property real lineWidth: 0
    readonly property bool isSwatch: icon === "" && lineWidth <= 0
    property bool selected: false
    signal clicked()

    property bool springing: false
    property real widening: springing ? Tokens.pressWidening : 0
    Behavior on widening { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }
    property real corner: springing ? Tokens.pressedCorner : Tokens.buttonSize / 2
    Behavior on corner { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }

    // the spring overshoots below zero on its way back; a button never gets narrower than its slot
    implicitWidth: Tokens.buttonSize + Math.max(0, widening)
    implicitHeight: Tokens.buttonSize

    readonly property color contentColor: selected ? Tokens.iconOnSelected : Tokens.iconOnToolbar

    Rectangle {
        anchors.fill: parent
        radius: button.corner
        color: button.selected ? Tokens.selectedContainer : "transparent"
        Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
    }

    // state layer
    Rectangle {
        anchors.fill: parent
        radius: button.corner
        color: button.contentColor
        opacity: !button.enabled ? 0 : mouse.pressed ? Tokens.pressedStateOpacity
            : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
        Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
    }

    Image {
        visible: button.icon !== ""
        anchors.centerIn: parent
        width: Tokens.iconSize
        height: Tokens.iconSize
        opacity: button.enabled ? 1 : Tokens.disabledContentOpacity
        sourceSize: Qt.size(Tokens.iconSize * Screen.devicePixelRatio, Tokens.iconSize * Screen.devicePixelRatio)
        // the color goes without its '#', which would start the URL's fragment
        source: button.icon === "" ? "" : "image://icon/" + button.icon + "?" + String(button.contentColor).substring(1)
    }

    Rectangle {
        visible: button.lineWidth > 0
        anchors.centerIn: parent
        width: Tokens.iconSize
        height: button.lineWidth
        radius: height / 2
        color: button.contentColor
        opacity: button.enabled ? 1 : Tokens.disabledContentOpacity
    }

    Rectangle {
        visible: button.isSwatch
        anchors.centerIn: parent
        width: Tokens.swatchSize
        height: Tokens.swatchSize
        radius: width / 2
        color: button.swatch
        border.width: 1
        border.color: Tokens.swatchOutline
    }

    Timer {
        id: springHold
        interval: Tokens.minSpringMs
        onTriggered: if (!mouse.pressed) button.springing = false
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: button.enabled
        onPressed: { button.springing = true; springHold.stop() }
        onReleased: springHold.restart()
        onCanceled: springHold.restart()
        onClicked: button.clicked()
    }
}
