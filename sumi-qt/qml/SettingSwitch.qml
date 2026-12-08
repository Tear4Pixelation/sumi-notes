import QtQuick
import Sumi

// M3 switch, 52 x 32: off an outlined track with a 16 handle in the outline color, on a filled track with a
//  24 handle; pressed the handle grows to 28.  `color` is the on track (the row's tint while it is matched).
Item {
    id: control

    property bool checked: false
    property color color: Tokens.settingsControl
    signal toggled()

    implicitWidth: Tokens.switchWidth
    implicitHeight: Tokens.switchHeight

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: control.checked ? control.color : Tokens.settingsTrack
        border.width: control.checked ? 0 : 2
        border.color: Tokens.settingsTrackOutline
        Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
    }

    Rectangle {
        id: handle
        property real size: mouse.pressed ? Tokens.switchHandlePressed
            : control.checked ? Tokens.switchHandleOn : Tokens.switchHandleOff
        width: size
        height: size
        radius: size / 2
        anchors.verticalCenter: parent.verticalCenter
        // centred on the track's end circle
        x: (control.checked ? control.width - control.height / 2 : control.height / 2) - size / 2
        color: control.checked ? Tokens.textOnSettingsControl : Tokens.settingsTrackOutline
        Behavior on x { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }
        Behavior on size { NumberAnimation { duration: Tokens.effectsDuration } }
        Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        onClicked: control.toggled()
    }
}
