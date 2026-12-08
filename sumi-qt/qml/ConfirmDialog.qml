import QtQuick
import QtQuick.Templates as T
import Sumi

// An M3 basic dialog asking to confirm something that cannot be undone (deleting a document): title,
//  supporting text, Cancel and the confirming action, in the error colour when it destroys.
T.Popup {
    id: dialog

    property string title: ""
    property string message: ""
    property string acceptText: qsTr("OK")
    property bool destructive: false
    property var onAccept: null

    function ask(titleText, messageText, acceptLabel, isDestructive, callback) {
        title = titleText
        message = messageText
        acceptText = acceptLabel
        destructive = isDestructive
        onAccept = callback
        open()
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    width: Tokens.dialogWidth
    padding: Tokens.dialogPadding
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible
        onActivated: dialog.close()
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: Column {
        spacing: Tokens.dialogPadding

        Text {
            width: parent.width
            text: dialog.title
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
            wrapMode: Text.Wrap
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: dialog.message
            color: Tokens.homeSubtle
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodyMediumSize
            wrapMode: Text.Wrap
        }
        Row {
            anchors.right: parent.right
            spacing: Tokens.buttonSpacing
            DialogButton { text: qsTr("Cancel"); onClicked: dialog.close() }
            DialogButton {
                text: dialog.acceptText
                tint: dialog.destructive ? Tokens.menuDanger : Tokens.dialogAction
                onClicked: {
                    dialog.close()
                    if (dialog.onAccept)
                        dialog.onAccept()
                }
            }
        }
    }

    // M3 text button
    component DialogButton: Item {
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
            color: button.tint
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: button.clicked()
        }
    }
}
