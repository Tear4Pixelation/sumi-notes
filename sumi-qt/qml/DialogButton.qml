import QtQuick
import Sumi

// M3 text button, a dialog's actions (TextDialog, ConfirmDialog, CreateNotebookDialog)
Item {
    id: button
    property string text: ""
    property color tint: Tokens.dialogAction
    signal clicked()
    width: label.implicitWidth + 2 * Tokens.textButtonPaddingH
    height: Tokens.textButtonHeight

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: button.tint
        opacity: mouse.pressed ? Tokens.pressedStateOpacity : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
    }
    Text {
        id: label
        anchors.centerIn: parent
        text: button.text
        color: button.enabled ? button.tint : Tokens.disabledButtonLabel
        opacity: button.enabled ? 1 : Tokens.disabledContentOpacity
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.labelLargeSize
        font.weight: Tokens.labelLargeWeight
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: button.enabled
        onClicked: button.clicked()
    }
}
