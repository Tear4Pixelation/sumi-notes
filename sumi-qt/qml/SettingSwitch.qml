import QtQuick
import Sumi

// M3 switch, 52 x 32: off an outlined track with a 16 handle in the outline color, on a filled track with a
//  24 handle; pressed the handle grows to 28.  `color` is the on track, `handleColor` the handle on it and
//  `handleActiveColor` that handle hovered or pressed (a matched row gives its own).  Colors: SwitchTokens.
Item {
    id: control

    property bool checked: false
    property color color: Tokens.settingsControl
    property color handleColor: Tokens.textOnSettingsControl
    property color handleActiveColor: Tokens.settingsHandleActive
    readonly property bool active: mouse.pressed || mouse.containsMouse
    signal toggled()

    implicitWidth: Tokens.switchWidth
    implicitHeight: Tokens.switchHeight

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: control.enabled ? (control.checked ? control.color : Tokens.settingsTrack)
            : Qt.alpha(control.checked ? Tokens.disabledContent : Tokens.settingsTrack, Tokens.disabledTrackOpacity)
        border.width: control.checked ? 0 : 2
        border.color: control.enabled ? Tokens.settingsTrackOutline
            : Qt.alpha(Tokens.disabledContent, Tokens.disabledTrackOpacity)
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
        color: !control.enabled
            ? (control.checked ? Tokens.settingsHandleDisabledOn : Qt.alpha(Tokens.disabledContent, Tokens.disabledContentOpacity))
            : control.checked ? (control.active ? control.handleActiveColor : control.handleColor)
            : control.active ? Tokens.settingsHandleOffActive : Tokens.settingsTrackOutline
        Behavior on x { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }
        Behavior on size { NumberAnimation { duration: Tokens.effectsDuration } }
        Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
    }

    MouseArea {
        id: mouse
        hoverEnabled: true
        enabled: control.enabled
        anchors.fill: parent
        onClicked: control.toggled()
    }
}
