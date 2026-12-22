import QtQuick
import Sumi

// M3 standard icon button (small, 40): no container, a round state layer; `selected` gives it a filled
//  container (M3's toggle icon button, filled), `highlighted` keeps the pressed look while its menu is open.
Item {
    id: button

    property string icon: ""
    property bool selected: false
    property bool highlighted: false
    property string tooltip: ""    // shown on hover (Tooltips.qml), with the shortcut in parentheses
    property string shortcut: ""
    property color contentColor: selected ? Tokens.textOnCurrent : Tokens.iconOnTopBar
    property color containerColor: Tokens.currentContainer
    signal clicked()
    signal pressed()
    // a right click or a long press, only where something listens (BarButton's): a long press then takes the
    //  place of the click.  The Home button's Recent Documents
    signal secondaryClicked()
    property bool hasSecondary: false

    implicitWidth: Tokens.iconButtonSize
    implicitHeight: Tokens.iconButtonSize

    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: button.selected ? button.containerColor : "transparent"
        Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
    }

    // state layer
    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: button.contentColor
        opacity: !button.enabled ? 0 : mouse.pressed || button.highlighted ? Tokens.pressedStateOpacity
            : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
        Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
    }

    Icon {
        anchors.centerIn: parent
        name: button.icon
        color: button.enabled ? button.contentColor : Tokens.disabledContent
        size: Tokens.topBarIconSize
        opacity: button.enabled ? 1 : Tokens.disabledContentOpacity
    }

    TooltipHover {
        target: button
        text: Tooltips.label(button.tooltip, button.shortcut)
        pressed: mouse.pressed
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: button.enabled
        acceptedButtons: button.hasSecondary ? Qt.LeftButton | Qt.RightButton : Qt.LeftButton
        property bool longPressed: false
        onPressed: { longPressed = false; button.pressed() }
        onPressAndHold: {
            if (button.hasSecondary) {
                longPressed = true
                Haptics.tick("long press")
                button.secondaryClicked()
            }
        }
        onClicked: mouseEvent => {
            if (mouseEvent.button === Qt.RightButton)
                button.secondaryClicked()
            else if (!longPressed)
                button.clicked()
        }
    }
}
