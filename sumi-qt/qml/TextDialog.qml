import QtQuick
import QtQuick.Templates as T
import Sumi

// An M3 basic dialog asking for one name (the ugui TagNameDialog's place): title, an outlined text field,
//  Cancel and the confirming action.  ask() opens it; `accepted(text)` fires only for a non-empty name,
//  since an empty one would mean delete, which is the menu's Delete.
T.Popup {
    id: dialog

    property string title: ""
    property string acceptText: qsTr("OK")
    property var onAccept: null

    function ask(titleText, initialText, acceptLabel, callback) {
        title = titleText
        field.text = initialText || ""
        acceptText = acceptLabel || qsTr("OK")
        onAccept = callback
        open()
        field.forceActiveFocus()
        field.selectAll()
    }
    function accept() {
        const text = field.text.trim()
        if (text === "")
            return
        close()
        if (onAccept)
            onAccept(text)
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    width: Tokens.dialogWidth
    padding: Tokens.dialogPadding
    // the template sizes nothing itself: as tall as the content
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

        T.TextField {
            id: field
            width: parent.width
            height: Tokens.fieldHeight
            leftPadding: Tokens.fieldPaddingH
            rightPadding: Tokens.fieldPaddingH
            verticalAlignment: TextInput.AlignVCenter
            color: Tokens.dialogTitle
            selectionColor: Qt.alpha(Tokens.fieldOutlineFocused, 0.4)
            selectedTextColor: Tokens.dialogTitle
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodyMediumSize + 2
            background: Rectangle {
                radius: Tokens.fieldCorner
                color: "transparent"
                border.width: field.activeFocus ? 2 : 1
                border.color: field.activeFocus ? Tokens.fieldOutlineFocused : Tokens.fieldOutline
            }
            onAccepted: dialog.accept()
        }

        Row {
            anchors.right: parent.right
            spacing: Tokens.buttonSpacing
            DialogButton { text: qsTr("Cancel"); onClicked: dialog.close() }
            DialogButton {
                text: dialog.acceptText
                enabled: field.text.trim() !== ""
                onClicked: dialog.accept()
            }
        }
    }

    // M3 text button
    component DialogButton: Item {
        id: button
        property string text: ""
        signal clicked()
        width: label.implicitWidth + 2 * Tokens.textButtonPaddingH
        height: Tokens.textButtonHeight
        opacity: enabled ? 1 : Tokens.disabledContentOpacity

        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: Tokens.dialogAction
            opacity: mouse.pressed ? Tokens.pressedStateOpacity : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Text {
            id: label
            anchors.centerIn: parent
            text: button.text
            color: Tokens.dialogAction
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
}
