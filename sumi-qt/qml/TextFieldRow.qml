import QtQuick
import QtQuick.Templates as T
import Sumi

// A FormRow whose control is a text field (the whiteboard dialogs' ID, server, user and password): the label
//  at the start, the field at the end, `placeholder` shown while it is empty.  `accepted` is Enter.
FormRow {
    id: textRow

    property alias text: input.text
    property alias echoMode: input.echoMode
    property alias readOnly: input.readOnly
    property string placeholder: ""
    property int inputHints: Qt.ImhNone
    signal accepted()

    function focusField() {
        input.forceActiveFocus()
        input.selectAll()
    }

    T.TextField {
        id: input
        anchors.verticalCenter: parent.verticalCenter
        width: Tokens.formTextFieldWidth
        height: Tokens.numberButtonSize
        leftPadding: Tokens.formCaptionGap
        rightPadding: Tokens.formCaptionGap
        verticalAlignment: TextInput.AlignVCenter
        color: Tokens.textOnFormRow
        selectionColor: Tokens.textSelection
        selectedTextColor: color
        cursorDelegate: TextCaret {}
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.bodyMediumSize
        selectByMouse: true
        inputMethodHints: textRow.inputHints | Qt.ImhNoAutoUppercase
        onAccepted: textRow.accepted()
        background: Rectangle {
            radius: Tokens.fieldCorner
            color: "transparent"
            border.width: input.activeFocus ? 2 : 1
            border.color: input.activeFocus ? Tokens.fieldOutlineFocused : Tokens.fieldOutline
        }
        Text {
            x: input.leftPadding
            width: input.width - input.leftPadding - input.rightPadding
            anchors.verticalCenter: parent.verticalCenter
            visible: input.text === "" && !input.preeditText
            text: textRow.placeholder
            elide: Text.ElideRight
            color: Tokens.formSubtle
            font: input.font
        }
    }
}
